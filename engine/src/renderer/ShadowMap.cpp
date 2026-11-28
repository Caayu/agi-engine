#include "agi/renderer/ShadowMap.hpp"
#include "D3D12Internal.hpp"

namespace agi {

ShadowMap::ShadowMap()
    : m_impl(std::make_unique<Impl>()) {}

ShadowMap::~ShadowMap() = default;

bool ShadowMap::create(GraphicsDevice& device, u32 resolution) {
    GraphicsDevice::Impl* devImpl = device.impl();
    if (resolution == 0 || devImpl == nullptr || !devImpl->ready()) {
        return false;
    }
    ID3D12Device* d3dDevice = devImpl->device.Get();

    m_impl->releaseToDevice();
    m_impl->ownerDevice = device.sharedImpl();
    m_impl->ownerGeneration = devImpl->generation;
    m_resolution        = resolution;

    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width            = resolution;
    texDesc.Height           = resolution;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels        = 1;
    texDesc.Format           = DXGI_FORMAT_R32_TYPELESS;
    texDesc.SampleDesc.Count = 1;
    texDesc.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    texDesc.Flags            = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    D3D12_CLEAR_VALUE optClear{};
    optClear.Format               = DXGI_FORMAT_D32_FLOAT;
    optClear.DepthStencil.Depth   = 1.0f;
    optClear.DepthStencil.Stencil = 0;

    const D3D12_HEAP_PROPERTIES defaultHeap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);
    const HRESULT hr = d3dDevice->CreateCommittedResource(
        &defaultHeap,
        D3D12_HEAP_FLAG_NONE,
        &texDesc,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        &optClear,
        IID_PPV_ARGS(m_impl->depthTex.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        AGI_LOG_ERROR("D3D12 ShadowMap::create CreateCommittedResource failed (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    m_impl->dsvHandle = devImpl->allocateDsv();
    m_impl->srvHandle = devImpl->allocateSrv();
    if (!m_impl->dsvHandle.isValid() || !m_impl->srvHandle.isValid()) {
        return false;
    }

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format             = DXGI_FORMAT_D32_FLOAT;
    dsvDesc.ViewDimension      = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvDesc.Flags              = D3D12_DSV_FLAG_NONE;
    dsvDesc.Texture2D.MipSlice = 0;
    d3dDevice->CreateDepthStencilView(m_impl->depthTex.Get(), &dsvDesc, m_impl->dsvHandle.cpu);

    D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvDesc.Format                  = DXGI_FORMAT_R32_FLOAT;
    srvDesc.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels     = 1;
    d3dDevice->CreateShaderResourceView(m_impl->depthTex.Get(), &srvDesc, m_impl->srvHandle.cpu);

    m_impl->footprint = GpuResourceFootprint{
        .kind         = GpuResourceKind::Texture,
        .logicalBytes = static_cast<u64>(resolution) * resolution * sizeof(f32),
        .placedBytes  = d3dDevice->GetResourceAllocationInfo(0, 1, &texDesc).SizeInBytes
    };
    devImpl->registerResource(m_impl->footprint);

    m_impl->viewport.TopLeftX = 0.0f;
    m_impl->viewport.TopLeftY = 0.0f;
    m_impl->viewport.Width    = static_cast<FLOAT>(resolution);
    m_impl->viewport.Height   = static_cast<FLOAT>(resolution);
    m_impl->viewport.MinDepth = 0.0f;
    m_impl->viewport.MaxDepth = 1.0f;

    m_impl->scissorRect.left   = 0;
    m_impl->scissorRect.top    = 0;
    m_impl->scissorRect.right  = static_cast<LONG>(resolution);
    m_impl->scissorRect.bottom = static_cast<LONG>(resolution);

    return true;
}

void ShadowMap::beginPass(GraphicsDevice& device) {
    if (!device.impl()->ready() || !device.impl()->isFrameOpen ||
        m_impl->ownerGeneration != device.impl()->generation || !m_impl->depthTex) return;
    ID3D12GraphicsCommandList* cmdList = device.impl()->commandList.Get();

    const D3D12_RESOURCE_BARRIER toDepthWrite = makeTransitionBarrier(
        m_impl->depthTex.Get(),
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
        D3D12_RESOURCE_STATE_DEPTH_WRITE
    );
    cmdList->ResourceBarrier(1, &toDepthWrite);

    cmdList->RSSetViewports(1, &m_impl->viewport);
    cmdList->RSSetScissorRects(1, &m_impl->scissorRect);
    cmdList->OMSetRenderTargets(0, nullptr, FALSE, &m_impl->dsvHandle.cpu);
    cmdList->ClearDepthStencilView(
        m_impl->dsvHandle.cpu, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void ShadowMap::endPass(GraphicsDevice& device) {
    if (!device.impl()->ready() || !device.impl()->isFrameOpen ||
        m_impl->ownerGeneration != device.impl()->generation || !m_impl->depthTex) return;
    ID3D12GraphicsCommandList* cmdList = device.impl()->commandList.Get();

    const D3D12_RESOURCE_BARRIER toShaderResource = makeTransitionBarrier(
        m_impl->depthTex.Get(),
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
    );
    cmdList->ResourceBarrier(1, &toShaderResource);

    device.impl()->bindMainRenderTargets();
}

} // namespace agi
