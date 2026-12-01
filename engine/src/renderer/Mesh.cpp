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

} // namespace

struct Mesh::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    ComPtr<ID3D12Resource>              vertexBuffer;
    ComPtr<ID3D12Resource>              indexBuffer;
    GpuResourceFootprint                vbFootprint{};
    GpuResourceFootprint                ibFootprint{};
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

    AABB bounds{vertices[0].position, vertices[0].position};
    for (const Vertex& v : vertices) {
        bounds.min.x = std::min(bounds.min.x, v.position.x);
        bounds.min.y = std::min(bounds.min.y, v.position.y);
        bounds.min.z = std::min(bounds.min.z, v.position.z);
        bounds.max.x = std::max(bounds.max.x, v.position.x);
        bounds.max.y = std::max(bounds.max.y, v.position.y);
        bounds.max.z = std::max(bounds.max.z, v.position.z);
    }
    m_localBounds = bounds;
    return true;
}

void Mesh::draw(GraphicsDevice& device) const {
    if (m_indexCount == 0 || !m_impl->vertexBuffer || !m_impl->indexBuffer) {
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

