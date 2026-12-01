#include "agi/renderer/SkinnedMesh.hpp"
#include "D3D12Internal.hpp"

namespace agi {

namespace {

[[nodiscard]] GpuResourceFootprint bufferFootprint(ID3D12Device* device, const D3D12_RESOURCE_DESC& desc) {
    return GpuResourceFootprint{
        .kind         = GpuResourceKind::Buffer,
        .logicalBytes = desc.Width,
        .placedBytes  = device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes};
}

// Default-heap buffer filled through a temporary upload buffer recorded on
// the device's upload list (the caller executes it once for all buffers).
[[nodiscard]] bool recordStaticBuffer(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const void* data,
                                      usize bytes, D3D12_RESOURCE_STATES finalState,
                                      ComPtr<ID3D12Resource>& outBuffer, ComPtr<ID3D12Resource>& outUpload) {
    const D3D12_HEAP_PROPERTIES defaultHeap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const D3D12_HEAP_PROPERTIES uploadHeap  = makeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC desc          = makeBufferDesc(bytes);
    if (FAILED(device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                               nullptr, IID_PPV_ARGS(outBuffer.ReleaseAndGetAddressOf()))) ||
        FAILED(device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ,
                                               nullptr, IID_PPV_ARGS(outUpload.ReleaseAndGetAddressOf())))) {
        return false;
    }
    const D3D12_RANGE noRead{0, 0};
    void* mapped = nullptr;
    if (FAILED(outUpload->Map(0, &noRead, &mapped))) return false;
    std::memcpy(mapped, data, bytes);
    outUpload->Unmap(0, nullptr);
    const D3D12_RESOURCE_BARRIER toCopy = makeTransitionBarrier(outBuffer.Get(), D3D12_RESOURCE_STATE_COMMON,
                                                                D3D12_RESOURCE_STATE_COPY_DEST);
    cmd->ResourceBarrier(1, &toCopy);
    cmd->CopyBufferRegion(outBuffer.Get(), 0, outUpload.Get(), 0, bytes);
    const D3D12_RESOURCE_BARRIER toFinal = makeTransitionBarrier(outBuffer.Get(), D3D12_RESOURCE_STATE_COPY_DEST, finalState);
    cmd->ResourceBarrier(1, &toFinal);
    return true;
}

} // namespace

SkinnedMesh::SkinnedMesh() : m_impl(std::make_unique<Impl>()) {}
SkinnedMesh::~SkinnedMesh() = default;

u64 SkinnedMesh::gpuBytes() const noexcept {
    return m_impl->bindFootprint.placedBytes + m_impl->influenceFootprint.placedBytes + m_impl->indexFootprint.placedBytes;
}

bool SkinnedMesh::upload(GraphicsDevice& device, std::span<const Vertex> bindVertices,
                         std::span<const motion::SkinInfluence> influences, std::span<const u32> indices,
                         std::span<const SkinnedMeshRange> submeshes, u32 jointCount) {
    if (bindVertices.empty() || indices.empty() || submeshes.empty() || jointCount == 0 ||
        influences.size() != bindVertices.size() || bindVertices.size() > 0xFFFFFFFFull / sizeof(Vertex) ||
        indices.size() > 0xFFFFFFFFull / sizeof(u32)) {
        AGI_LOG_ERROR("SkinnedMesh::upload: empty or inconsistent data.");
        return false;
    }
    for (const SkinnedMeshRange& r : submeshes)
        if (r.indexCount == 0 || r.firstIndex > indices.size() || r.indexCount > indices.size() - r.firstIndex) {
            AGI_LOG_ERROR("SkinnedMesh::upload: submesh range outside the index buffer.");
            return false;
        }
    for (const u32 i : indices)
        if (i >= bindVertices.size()) {
            AGI_LOG_ERROR("SkinnedMesh::upload: index out of range.");
            return false;
        }
    for (const motion::SkinInfluence& in : influences)
        for (const u16 j : in.joint)
            if (j >= jointCount) {
                AGI_LOG_ERROR("SkinnedMesh::upload: influence references a joint outside the palette.");
                return false;
            }
    GraphicsDevice::Impl* dev = device.impl();
    if (!dev || !dev->ready()) return false;
    m_impl->release();
    m_impl->ownerDevice     = device.sharedImpl();
    m_impl->ownerGeneration = dev->generation;
    ID3D12Device* d3d = dev->device.Get();

    ComPtr<ID3D12Resource> bind, infl, index, bindUp, inflUp, indexUp;
    bool ok = true;
    const bool executed = dev->executeUpload([&](ID3D12GraphicsCommandList* cmd) {
        ok = recordStaticBuffer(d3d, cmd, bindVertices.data(), bindVertices.size_bytes(),
                                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, bind, bindUp) &&
             recordStaticBuffer(d3d, cmd, influences.data(), influences.size_bytes(),
                                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, infl, inflUp) &&
             recordStaticBuffer(d3d, cmd, indices.data(), indices.size_bytes(), D3D12_RESOURCE_STATE_INDEX_BUFFER,
                                index, indexUp);
    });
    // The upload buffers are only read by the (completed) upload list; they
    // still go through the retirement queue, like Mesh::upload's.
    for (ComPtr<ID3D12Resource>* staging : {std::addressof(bindUp), std::addressof(inflUp), std::addressof(indexUp)}) {
        ComPtr<IUnknown> unk;
        if (*staging) staging->As(&unk);
        dev->deferObject(std::move(unk));
    }
    if (!executed || !ok) {
        for (ComPtr<ID3D12Resource>* r : {std::addressof(bind), std::addressof(infl), std::addressof(index)}) {
            ComPtr<IUnknown> unk;
            if (*r) r->As(&unk);
            dev->deferObject(std::move(unk));
        }
        AGI_LOG_ERROR("SkinnedMesh::upload failed.");
        return false;
    }
    m_impl->bindVertices       = std::move(bind);
    m_impl->influences         = std::move(infl);
    m_impl->indexBuffer        = std::move(index);
    m_impl->bindFootprint      = bufferFootprint(d3d, makeBufferDesc(bindVertices.size_bytes()));
    m_impl->influenceFootprint = bufferFootprint(d3d, makeBufferDesc(influences.size_bytes()));
    m_impl->indexFootprint     = bufferFootprint(d3d, makeBufferDesc(indices.size_bytes()));
    dev->registerResource(m_impl->bindFootprint);
    dev->registerResource(m_impl->influenceFootprint);
    dev->registerResource(m_impl->indexFootprint);
    m_impl->ibView.BufferLocation = m_impl->indexBuffer->GetGPUVirtualAddress();
    m_impl->ibView.Format         = DXGI_FORMAT_R32_UINT;
    m_impl->ibView.SizeInBytes    = static_cast<UINT>(indices.size_bytes());
    m_vertexCount = static_cast<u32>(bindVertices.size());
    m_indexCount  = static_cast<u32>(indices.size());
    m_jointCount  = jointCount;
    m_submeshes.assign(submeshes.begin(), submeshes.end());
    return true;
}

SkinnedMeshInstance::SkinnedMeshInstance() : m_impl(std::make_unique<Impl>()) {}
SkinnedMeshInstance::~SkinnedMeshInstance() = default;

bool SkinnedMeshInstance::valid() const noexcept { return m_impl->output != nullptr; }
u64 SkinnedMeshInstance::gpuBytes() const noexcept { return m_impl->footprint.placedBytes; }

bool SkinnedMeshInstance::create(GraphicsDevice& device, const SkinnedMesh& mesh) {
    GraphicsDevice::Impl* dev = device.impl();
    if (!dev || !dev->ready() || mesh.vertexCount() == 0 || !mesh.impl()->bindVertices) return false;
    m_impl->release();
    m_impl->ownerDevice     = device.sharedImpl();
    m_impl->ownerGeneration = dev->generation;
    const usize bytes = static_cast<usize>(mesh.vertexCount()) * sizeof(Vertex);
    D3D12_RESOURCE_DESC desc = makeBufferDesc(bytes);
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const D3D12_HEAP_PROPERTIES heap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    if (FAILED(dev->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON,
                                                    nullptr, IID_PPV_ARGS(m_impl->output.ReleaseAndGetAddressOf())))) {
        AGI_LOG_ERROR("SkinnedMeshInstance::create: output buffer allocation failed.");
        return false;
    }
    m_impl->footprint = bufferFootprint(dev->device.Get(), desc);
    dev->registerResource(m_impl->footprint);
    m_impl->state       = D3D12_RESOURCE_STATE_COMMON;
    m_impl->vertexCount = mesh.vertexCount();
    m_impl->createdFor  = mesh.impl();
    m_impl->vbView.BufferLocation = m_impl->output->GetGPUVirtualAddress();
    m_impl->vbView.StrideInBytes  = sizeof(Vertex);
    m_impl->vbView.SizeInBytes    = static_cast<UINT>(bytes);
    return true;
}

bool SkinnedMeshInstance::readBackForDiagnostics(GraphicsDevice& device, std::vector<Vertex>& out) const {
    GraphicsDevice::Impl* dev = device.impl();
    Impl& self = *m_impl;
    if (!dev || !dev->ready() || dev->isFrameOpen || !self.output || self.ownerGeneration != dev->generation) return false;
    const usize bytes = static_cast<usize>(self.vertexCount) * sizeof(Vertex);
    const D3D12_HEAP_PROPERTIES heap = makeHeapProps(D3D12_HEAP_TYPE_READBACK);
    const D3D12_RESOURCE_DESC desc = makeBufferDesc(bytes);
    ComPtr<ID3D12Resource> readback;
    if (FAILED(dev->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                                    nullptr, IID_PPV_ARGS(readback.GetAddressOf())))) {
        return false;
    }
    const D3D12_RESOURCE_STATES before = self.state;
    const bool executed = dev->executeUpload([&](ID3D12GraphicsCommandList* cmd) {
        const D3D12_RESOURCE_BARRIER toCopy = makeTransitionBarrier(self.output.Get(), before, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->ResourceBarrier(1, &toCopy);
        cmd->CopyBufferRegion(readback.Get(), 0, self.output.Get(), 0, bytes);
        const D3D12_RESOURCE_BARRIER back = makeTransitionBarrier(self.output.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, before);
        cmd->ResourceBarrier(1, &back);
    });
    bool ok = false;
    if (executed) {
        void* mapped = nullptr;
        const D3D12_RANGE range{0, bytes};
        if (SUCCEEDED(readback->Map(0, &range, &mapped))) {
            out.resize(self.vertexCount);
            std::memcpy(out.data(), mapped, bytes);
            const D3D12_RANGE noWrite{0, 0};
            readback->Unmap(0, &noWrite);
            ok = true;
        }
    }
    ComPtr<IUnknown> unk;
    readback.As(&unk);
    dev->deferObject(std::move(unk));
    return ok;
}

} // namespace agi
