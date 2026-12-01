#include "agi/renderer/Mesh.hpp"
#include "D3D12Internal.hpp"
#include "agi/core/StartupTrace.hpp"

namespace agi {

namespace {

bool createDefaultBufferWithUpload(
    ID3D12Device* device,
    ID3D12GraphicsCommandList* cmdList,
    const void* srcData,
    usize byteSize,
    D3D12_RESOURCE_STATES finalState,
    ComPtr<ID3D12Resource>& outDefaultBuffer,
    ComPtr<ID3D12Resource>& outUploadBuffer) {

    const D3D12_HEAP_PROPERTIES defaultHeap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_HEAP_PROPERTIES uploadHeap  = makeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC bufDesc       = makeBufferDesc(byteSize);

    // Note: D3D12 buffers in DEFAULT heap start in COMMON state and implicitly decay/promote,
    // or can be created in COMMON and transitioned after copy.
    HRESULT hr = device->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &bufDesc,
        D3D12_RESOURCE_STATE_COMMON,
        nullptr,
        IID_PPV_ARGS(outDefaultBuffer.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        return false;
    }

    hr = device->CreateCommittedResource(
        &uploadHeap,
        D3D12_HEAP_FLAG_NONE,
        &bufDesc,
        D3D12_RESOURCE_STATE_GENERIC_READ,
        nullptr,
        IID_PPV_ARGS(outUploadBuffer.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        return false;
    }

    const D3D12_RANGE emptyReadRange{0, 0};
    void* mapped = nullptr;
    if (FAILED(outUploadBuffer->Map(0, &emptyReadRange, &mapped))) {
        return false;
    }
    std::memcpy(mapped, srcData, byteSize);
    outUploadBuffer->Unmap(0, nullptr);

    const D3D12_RESOURCE_BARRIER toCopyDest = makeTransitionBarrier(
        outDefaultBuffer.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    cmdList->ResourceBarrier(1, &toCopyDest);

    cmdList->CopyBufferRegion(outDefaultBuffer.Get(), 0, outUploadBuffer.Get(), 0, byteSize);

    const D3D12_RESOURCE_BARRIER toFinal = makeTransitionBarrier(
        outDefaultBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
    cmdList->ResourceBarrier(1, &toFinal);

    return true;
}

AABB vertexBounds(std::span<const Vertex> vertices) noexcept {
    AABB bounds{vertices[0].position, vertices[0].position};
    for (const Vertex& v : vertices) {
        bounds.min.x = std::min(bounds.min.x, v.position.x);
        bounds.min.y = std::min(bounds.min.y, v.position.y);
        bounds.min.z = std::min(bounds.min.z, v.position.z);
        bounds.max.x = std::max(bounds.max.x, v.position.x);
        bounds.max.y = std::max(bounds.max.y, v.position.y);
        bounds.max.z = std::max(bounds.max.z, v.position.z);
    }
    return bounds;
}

constexpr u64 kBatchAlignment  = 256u;              // every vertex and index range starts here
constexpr u64 kBatchChunkBytes = 64ull * 1024 * 1024; // one shared buffer holds at most this much

} // namespace

// One GPU buffer that several meshes draw from (Mesh::uploadBatch). Registered once in the
// device's accounting; the last mesh to let it go retires it by fence.
struct SharedGeometryBuffer {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    ComPtr<ID3D12Resource>              resource;
    GpuResourceFootprint                footprint{};

    ~SharedGeometryBuffer() {
        if (auto dev = ownerDevice.lock()) {
            ComPtr<IUnknown> unk;
            if (resource) {
                resource.As(&unk);
                resource.Reset();
            }
            dev->deferObject(std::move(unk), footprint);
        } else {
            resource.Reset();
        }
    }
};

struct Mesh::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    ComPtr<ID3D12Resource>              vertexBuffer;
    ComPtr<ID3D12Resource>              indexBuffer;
    GpuResourceFootprint                vbFootprint{};
    GpuResourceFootprint                ibFootprint{};
    std::shared_ptr<SharedGeometryBuffer> shared; // uploadBatch: the buffer of the whole chunk
    D3D12_VERTEX_BUFFER_VIEW            vbView{};
    D3D12_INDEX_BUFFER_VIEW             ibView{};

    void releaseBuffers() {
        if (auto dev = ownerDevice.lock()) {
            if (vertexBuffer) {
                ComPtr<IUnknown> unk;
                vertexBuffer.As(&unk);
                vertexBuffer.Reset();
                dev->deferObject(std::move(unk), vbFootprint);
            }
            if (indexBuffer) {
                ComPtr<IUnknown> unk;
                indexBuffer.As(&unk);
                indexBuffer.Reset();
                dev->deferObject(std::move(unk), ibFootprint);
            }
        } else {
            vertexBuffer.Reset();
            indexBuffer.Reset();
        }
        shared.reset();
        vbFootprint = {};
        ibFootprint = {};
        vbView      = {};
        ibView      = {};
    }

    ~Impl() {
        releaseBuffers();
    }
};

Mesh::Mesh()
    : m_impl(std::make_unique<Impl>()) {}

Mesh::~Mesh() = default;
Mesh::Mesh(Mesh&&) noexcept = default;
Mesh& Mesh::operator=(Mesh&&) noexcept = default;

bool Mesh::upload(
    GraphicsDevice& device,
    std::span<const Vertex> vertices,
    std::span<const u32> indices) {

    if (vertices.empty() || indices.empty()) {
        AGI_LOG_ERROR("Mesh::upload called with empty vertex or index span.");
        return false;
    }

    if (!device.impl() || !device.impl()->ready()) {
        AGI_LOG_ERROR("Mesh::upload called with uninitialized GraphicsDevice.");
        return false;
    }

    StartupScope createScope{StartupPhase::GpuMeshUpload};
    createScope.setBytes(vertices.size_bytes() + indices.size_bytes());
    m_impl->releaseBuffers();
    m_impl->ownerDevice = device.sharedImpl();
    m_impl->ownerGeneration = device.impl()->generation;
    m_vertexCount       = 0;
    m_indexCount        = 0;

    ID3D12Device* d3dDevice = device.impl()->device.Get();
    ComPtr<ID3D12Resource> newVertexBuffer;
    ComPtr<ID3D12Resource> newIndexBuffer;
    ComPtr<ID3D12Resource> vbUpload;
    ComPtr<ID3D12Resource> ibUpload;
    bool ok = true;

    const bool executed = device.impl()->executeUpload([&](ID3D12GraphicsCommandList* cmdList) {
        if (!createDefaultBufferWithUpload(
                d3dDevice,
                cmdList,
                vertices.data(),
                vertices.size_bytes(),
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER,
                newVertexBuffer,
                vbUpload)) {
            ok = false;
            return;
        }

        if (!createDefaultBufferWithUpload(
                d3dDevice,
                cmdList,
                indices.data(),
                indices.size_bytes(),
                D3D12_RESOURCE_STATE_INDEX_BUFFER,
                newIndexBuffer,
                ibUpload)) {
            ok = false;
            return;
        }
    });

    if (!executed || !ok) {
        for (auto* resource : {std::addressof(newVertexBuffer), std::addressof(newIndexBuffer), std::addressof(vbUpload), std::addressof(ibUpload)}) {
            ComPtr<IUnknown> retained;
            if (*resource) (*resource).As(&retained);
            device.impl()->deferObject(std::move(retained));
        }
        AGI_LOG_ERROR("D3D12 Mesh::upload failed.");
        return false;
    }

    m_impl->vertexBuffer = std::move(newVertexBuffer);
    m_impl->indexBuffer  = std::move(newIndexBuffer);

    const D3D12_RESOURCE_DESC vbDesc = makeBufferDesc(vertices.size_bytes());
    const D3D12_RESOURCE_DESC ibDesc = makeBufferDesc(indices.size_bytes());
    m_impl->vbFootprint = GpuResourceFootprint{
        .kind         = GpuResourceKind::Buffer,
        .logicalBytes = vertices.size_bytes(),
        .placedBytes  = d3dDevice->GetResourceAllocationInfo(0, 1, &vbDesc).SizeInBytes
    };
    m_impl->ibFootprint = GpuResourceFootprint{
        .kind         = GpuResourceKind::Buffer,
        .logicalBytes = indices.size_bytes(),
        .placedBytes  = d3dDevice->GetResourceAllocationInfo(0, 1, &ibDesc).SizeInBytes
    };
    device.impl()->registerResource(m_impl->vbFootprint);
    device.impl()->registerResource(m_impl->ibFootprint);

    m_impl->vbView.BufferLocation = m_impl->vertexBuffer->GetGPUVirtualAddress();
    m_impl->vbView.StrideInBytes  = sizeof(Vertex);
    m_impl->vbView.SizeInBytes    = static_cast<UINT>(vertices.size_bytes());

    m_impl->ibView.BufferLocation = m_impl->indexBuffer->GetGPUVirtualAddress();
    m_impl->ibView.Format         = DXGI_FORMAT_R32_UINT;
    m_impl->ibView.SizeInBytes    = static_cast<UINT>(indices.size_bytes());

    m_vertexCount = static_cast<u32>(vertices.size());
    m_indexCount  = static_cast<u32>(indices.size());

    m_localBounds = vertexBounds(vertices);
    return true;
}

bool Mesh::uploadBatch(
    GraphicsDevice& device,
    std::span<Mesh* const> meshes,
    std::span<const MeshUploadSource> sources) {
    if (meshes.size() != sources.size()) {
        AGI_LOG_ERROR("Mesh::uploadBatch: {} meshes for {} sources.", meshes.size(), sources.size());
        return false;
    }
    for (usize i = 0; i < meshes.size(); ++i) {
        if (meshes[i] == nullptr || sources[i].vertices.empty() || sources[i].indices.empty()) {
            AGI_LOG_ERROR("Mesh::uploadBatch: mesh {} is null or has no vertices or indices.", i);
            return false;
        }
    }
    GraphicsDevice::Impl* devImpl = device.impl();
    if (devImpl == nullptr || !devImpl->ready()) {
        AGI_LOG_ERROR("Mesh::uploadBatch called with uninitialized GraphicsDevice.");
        return false;
    }
    ID3D12Device* d3dDevice = devImpl->device.Get();

    usize first = 0;
    while (first < meshes.size()) {
        // 1. The chunk: as many meshes as fit in kBatchChunkBytes (at least one).
        std::vector<u64> vbOffsets;
        std::vector<u64> ibOffsets;
        u64 bytes = 0;
        usize last = first;
        for (; last < meshes.size(); ++last) {
            const u64 vb  = alignUp(bytes, kBatchAlignment);
            const u64 ib  = alignUp(vb + sources[last].vertices.size_bytes(), kBatchAlignment);
            const u64 end = ib + sources[last].indices.size_bytes();
            if (last > first && end > kBatchChunkBytes) {
                break;
            }
            vbOffsets.push_back(vb);
            ibOffsets.push_back(ib);
            bytes = end;
        }

        StartupScope createScope{StartupPhase::GpuMeshUpload};
        createScope.setBytes(bytes);
        const D3D12_HEAP_PROPERTIES defaultHeap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
        const D3D12_HEAP_PROPERTIES uploadHeap  = makeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
        const D3D12_RESOURCE_DESC bufDesc       = makeBufferDesc(bytes);
        auto shared = std::make_shared<SharedGeometryBuffer>();
        ComPtr<ID3D12Resource> staging;
        if (FAILED(d3dDevice->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &bufDesc, D3D12_RESOURCE_STATE_COMMON,
                                                      nullptr, IID_PPV_ARGS(shared->resource.GetAddressOf()))) ||
            FAILED(d3dDevice->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &bufDesc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                      nullptr, IID_PPV_ARGS(staging.GetAddressOf())))) {
            AGI_LOG_ERROR("D3D12 Mesh::uploadBatch: buffer of {} bytes not created.", bytes);
            return false; // nothing registered yet: the shared buffer is simply dropped
        }
        const D3D12_RANGE emptyReadRange{0, 0};
        void* mapped = nullptr;
        if (FAILED(staging->Map(0, &emptyReadRange, &mapped))) {
            return false;
        }
        auto* base = static_cast<u8*>(mapped);
        for (usize i = first; i < last; ++i) {
            const usize k = i - first;
            std::memcpy(base + vbOffsets[k], sources[i].vertices.data(), sources[i].vertices.size_bytes());
            std::memcpy(base + ibOffsets[k], sources[i].indices.data(), sources[i].indices.size_bytes());
        }
        staging->Unmap(0, nullptr);

        // 2. One copy and one wait for the whole chunk.
        const bool executed = devImpl->executeUpload([&](ID3D12GraphicsCommandList* cmdList) {
            const D3D12_RESOURCE_BARRIER toCopyDest = makeTransitionBarrier(
                shared->resource.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
            cmdList->ResourceBarrier(1, &toCopyDest);
            cmdList->CopyBufferRegion(shared->resource.Get(), 0, staging.Get(), 0, bytes);
            const D3D12_RESOURCE_BARRIER toRead = makeTransitionBarrier(
                shared->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_INDEX_BUFFER);
            cmdList->ResourceBarrier(1, &toRead);
        });
        if (!executed) {
            // The copy may still be queued: both buffers go through the fence.
            ComPtr<ID3D12Resource>* const pending[] = {&shared->resource, &staging};
            for (ComPtr<ID3D12Resource>* resource : pending) {
                ComPtr<IUnknown> retained;
                if (*resource) (*resource).As(&retained);
                resource->Reset();
                devImpl->deferObject(std::move(retained));
            }
            AGI_LOG_ERROR("D3D12 Mesh::uploadBatch failed.");
            return false;
        }
        // executeUpload waited for the copy: the staging buffer goes now.
        staging.Reset();

        shared->ownerDevice = device.sharedImpl();
        shared->footprint   = GpuResourceFootprint{
            .kind         = GpuResourceKind::Buffer,
            .logicalBytes = bytes,
            .placedBytes  = d3dDevice->GetResourceAllocationInfo(0, 1, &bufDesc).SizeInBytes
        };
        devImpl->registerResource(shared->footprint);
        const D3D12_GPU_VIRTUAL_ADDRESS address = shared->resource->GetGPUVirtualAddress();

        // 3. Every mesh of the chunk draws from its ranges of the shared buffer.
        for (usize i = first; i < last; ++i) {
            const usize k = i - first;
            Mesh& mesh    = *meshes[i];
            mesh.m_impl->releaseBuffers();
            mesh.m_impl->ownerDevice     = device.sharedImpl();
            mesh.m_impl->ownerGeneration = devImpl->generation;
            mesh.m_impl->shared          = shared;
            mesh.m_impl->vbView.BufferLocation = address + vbOffsets[k];
            mesh.m_impl->vbView.StrideInBytes  = sizeof(Vertex);
            mesh.m_impl->vbView.SizeInBytes    = static_cast<UINT>(sources[i].vertices.size_bytes());
            mesh.m_impl->ibView.BufferLocation = address + ibOffsets[k];
            mesh.m_impl->ibView.Format         = DXGI_FORMAT_R32_UINT;
            mesh.m_impl->ibView.SizeInBytes    = static_cast<UINT>(sources[i].indices.size_bytes());
            mesh.m_vertexCount = static_cast<u32>(sources[i].vertices.size());
            mesh.m_indexCount  = static_cast<u32>(sources[i].indices.size());
            mesh.m_localBounds = vertexBounds(sources[i].vertices);
        }
        first = last;
    }
    return true;
}

void Mesh::draw(GraphicsDevice& device) const {
    if (m_indexCount == 0 || (!m_impl->shared && (!m_impl->vertexBuffer || !m_impl->indexBuffer))) {
        return;
    }

    GraphicsDevice::Impl* dev = device.impl();
    if (!dev->ready() || !dev->isFrameOpen || m_impl->ownerGeneration != dev->generation) return;
    // Topology and buffers are sent only when they differ from what this
    // command list already has (consecutive draws of the same mesh).
    dev->bindTriangleGeometry(m_impl->vbView, m_impl->ibView);
    dev->commandList->DrawIndexedInstanced(m_indexCount, 1, 0, 0, 0);
}

} // namespace agi

