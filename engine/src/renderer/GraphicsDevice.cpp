#include "agi/renderer/GraphicsDevice.hpp"
#include "D3D12Internal.hpp"

namespace agi {

namespace {

std::string wideToUtf8(const wchar_t* wideStr) {
    if (wideStr == nullptr || wideStr[0] == L'\0') {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wideStr, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) {
        return {};
    }
    std::string utf8(static_cast<usize>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wideStr, -1, utf8.data(), needed - 1, nullptr, nullptr);
    return utf8;
}

bool createRenderTargetsAndDepth(GraphicsDevice::Impl& impl, u32 width, u32 height) {
    for (auto& rt : impl.renderTargets) {
        rt.Reset();
    }
    impl.depthStencilBuffer.Reset();

    const D3D12_CPU_DESCRIPTOR_HANDLE rtvStart = impl.rtvHeap->GetCPUDescriptorHandleForHeapStart();

    const u64 rtLogicalPerBuffer = static_cast<u64>(width) * height * 4u;
    impl.internalRenderTargetLogicalBytes = rtLogicalPerBuffer * kFrameCount;

    if (impl.swapChain) {
        impl.bufferCount = kFrameCount;
        for (u32 i = 0; i < kFrameCount; ++i) {
            const HRESULT hr = impl.swapChain->GetBuffer(
                i, IID_PPV_ARGS(impl.renderTargets[i].ReleaseAndGetAddressOf()));
            if (FAILED(hr)) {
                AGI_LOG_ERROR("IDXGISwapChain3::GetBuffer({}) failed (0x{:08X}).", i, static_cast<u32>(hr));
                return false;
            }

            D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvStart;
            handle.ptr += static_cast<SIZE_T>(i) * impl.rtvDescriptorSize;
            impl.rtvHandles[i] = handle;

            impl.device->CreateRenderTargetView(impl.renderTargets[i].Get(), nullptr, handle);
        }
        const D3D12_RESOURCE_DESC rtDesc = impl.renderTargets[0]->GetDesc();
        impl.internalRenderTargetPlacedBytes =
            impl.device->GetResourceAllocationInfo(0, 1, &rtDesc).SizeInBytes * kFrameCount;
        impl.frameIndex             = impl.swapChain->GetCurrentBackBufferIndex();
        impl.lastRenderedFrameIndex = impl.frameIndex;
    } else {
        // Headless/offscreen double-buffered render targets (created in PRESENT/COMMON state)
        impl.bufferCount = kFrameCount;
        const D3D12_HEAP_PROPERTIES heapProps = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);

        D3D12_RESOURCE_DESC colorDesc{};
        colorDesc.Dimension          = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        colorDesc.Width              = width;
        colorDesc.Height             = height;
        colorDesc.DepthOrArraySize   = 1;
        colorDesc.MipLevels          = 1;
        colorDesc.Format             = DXGI_FORMAT_R8G8B8A8_UNORM;
        colorDesc.SampleDesc.Count   = 1;
        colorDesc.Layout             = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        colorDesc.Flags              = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        impl.internalRenderTargetPlacedBytes =
            impl.device->GetResourceAllocationInfo(0, 1, &colorDesc).SizeInBytes * kFrameCount;

        for (u32 i = 0; i < kFrameCount; ++i) {
            const HRESULT hr = impl.device->CreateCommittedResource(
                &heapProps,
                D3D12_HEAP_FLAG_NONE,
                &colorDesc,
                D3D12_RESOURCE_STATE_PRESENT,
                nullptr,
                IID_PPV_ARGS(impl.renderTargets[i].ReleaseAndGetAddressOf())
            );
            if (FAILED(hr)) {
                AGI_LOG_ERROR("Failed to create D3D12 offscreen render target (0x{:08X}).", static_cast<u32>(hr));
                return false;
            }

            D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvStart;
            handle.ptr += static_cast<SIZE_T>(i) * impl.rtvDescriptorSize;
            impl.rtvHandles[i] = handle;

            impl.device->CreateRenderTargetView(impl.renderTargets[i].Get(), nullptr, handle);
        }
        impl.frameIndex             = 0;
        impl.lastRenderedFrameIndex = 0;
    }

    // Create 32-bit float Depth Buffer
    const D3D12_HEAP_PROPERTIES depthHeap = makeHeapProps(D3D12_HEAP_TYPE_DEFAULT);

    D3D12_RESOURCE_DESC depthDesc{};
    depthDesc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depthDesc.Width            = width;
    depthDesc.Height           = height;
    depthDesc.DepthOrArraySize = 1;
    depthDesc.MipLevels        = 1;
    depthDesc.Format           = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Layout           = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    depthDesc.Flags            = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

    impl.internalDepthLogicalBytes = static_cast<u64>(width) * height * sizeof(f32);
    impl.internalDepthPlacedBytes  = impl.device->GetResourceAllocationInfo(0, 1, &depthDesc).SizeInBytes;

    D3D12_CLEAR_VALUE depthClear{};
    depthClear.Format               = DXGI_FORMAT_D32_FLOAT;
    depthClear.DepthStencil.Depth   = 1.0f;
    depthClear.DepthStencil.Stencil = 0;

    const HRESULT hr = impl.device->CreateCommittedResource(
        &depthHeap,
        D3D12_HEAP_FLAG_NONE,
        &depthDesc,
        D3D12_RESOURCE_STATE_DEPTH_WRITE,
        &depthClear,
        IID_PPV_ARGS(impl.depthStencilBuffer.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        AGI_LOG_ERROR("Failed to create D3D12 main depth buffer (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    impl.mainDsvHandle = impl.dsvHeap->GetCPUDescriptorHandleForHeapStart();

    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format        = DXGI_FORMAT_D32_FLOAT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dsvDesc.Flags         = D3D12_DSV_FLAG_NONE;
    impl.device->CreateDepthStencilView(impl.depthStencilBuffer.Get(), &dsvDesc, impl.mainDsvHandle);

    impl.mainViewport.TopLeftX = 0.0f;
    impl.mainViewport.TopLeftY = 0.0f;
    impl.mainViewport.Width    = static_cast<FLOAT>(width);
    impl.mainViewport.Height   = static_cast<FLOAT>(height);
    impl.mainViewport.MinDepth = 0.0f;
    impl.mainViewport.MaxDepth = 1.0f;

    impl.mainScissorRect.left   = 0;
    impl.mainScissorRect.top    = 0;
    impl.mainScissorRect.right  = static_cast<LONG>(width);
    impl.mainScissorRect.bottom = static_cast<LONG>(height);

    return true;
}

} // namespace

GraphicsDevice::GraphicsDevice()
    : m_impl(std::make_shared<Impl>()) {}

GraphicsDevice::~GraphicsDevice() {
    shutdown();
}

bool GraphicsDevice::initialize(const GraphicsDeviceDesc& desc) {
    if (m_impl && !shutdown()) return false;
    m_impl = std::make_shared<Impl>(); // new descriptor/fence generation
    m_impl->faultInjectionEnabled = desc.enableFaultInjection;
    struct InitGuard {
        Impl& impl;
        ~InitGuard() { if (impl.state == GraphicsBackendState::Uninitialized) impl.fail(GraphicsFault::None, E_FAIL); }
    } initGuard{*m_impl};

    m_width      = (desc.width > 0) ? desc.width : 1280;
    m_height     = (desc.height > 0) ? desc.height : 720;
    m_vsync      = desc.vsync;
    m_impl->hwnd = static_cast<HWND>(desc.nativeWindowHandle);

    UINT dxgiFactoryFlags = 0;
    ComPtr<ID3D12Debug> debugController;
    if (desc.enableDebugLayer || desc.enableGpuValidation) {
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debugController.GetAddressOf())))) {
        debugController->EnableDebugLayer();
        m_impl->debugLayerActive = true;
        if (desc.enableGpuValidation) {
            ComPtr<ID3D12Debug1> debug1;
            if (SUCCEEDED(debugController.As(&debug1))) {
                debug1->SetEnableGPUBasedValidation(TRUE);
                m_impl->gpuValidationActive = true;
            }
        }
        dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
    }
    }

    HRESULT hr = CreateDXGIFactory2(
        dxgiFactoryFlags, IID_PPV_ARGS(m_impl->dxgiFactory.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) {
        AGI_LOG_ERROR("CreateDXGIFactory2 failed (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    // Query DXGI 1.5 variable refresh / uncapped tearing support
    m_impl->allowTearing   = false;
    m_impl->swapChainFlags = 0;
    {
        ComPtr<IDXGIFactory5> factory5;
        if (SUCCEEDED(m_impl->dxgiFactory.As(&factory5))) {
            BOOL tearingSupported = FALSE;
            if (SUCCEEDED(factory5->CheckFeatureSupport(
                    DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                    &tearingSupported,
                    sizeof(tearingSupported))) &&
                tearingSupported == TRUE) {
                m_impl->allowTearing   = true;
                m_impl->swapChainFlags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
            }
        }
    }

    // 1. Select High-Performance Hardware Adapter (with automatic WARP12 fallback)
    ComPtr<IDXGIAdapter1> selectedAdapter;
    m_isWarp = false;

    if (!desc.preferWarp) {
        ComPtr<IDXGIFactory6> factory6;
        if (SUCCEEDED(m_impl->dxgiFactory.As(&factory6))) {
            for (UINT idx = 0;
                 SUCCEEDED(factory6->EnumAdapterByGpuPreference(
                     idx,
                     DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                     IID_PPV_ARGS(selectedAdapter.ReleaseAndGetAddressOf())));
                 ++idx) {
                DXGI_ADAPTER_DESC1 adapterDesc{};
                selectedAdapter->GetDesc1(&adapterDesc);
                if ((adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
                    continue;
                }
                if (SUCCEEDED(D3D12CreateDevice(
                        selectedAdapter.Get(),
                        D3D_FEATURE_LEVEL_11_0,
                        IID_PPV_ARGS(m_impl->device.ReleaseAndGetAddressOf())))) {
                    m_impl->adapter                   = selectedAdapter;
                    m_impl->dedicatedVideoMemoryBytes = adapterDesc.DedicatedVideoMemory;
                    m_impl->sharedSystemMemoryBytes   = adapterDesc.SharedSystemMemory;
                    m_adapterName                     = wideToUtf8(adapterDesc.Description);
                    break;
                }
            }
        }
    }

    if (!m_impl->device) {
        ComPtr<IDXGIAdapter> warpAdapter;
        hr = m_impl->dxgiFactory->EnumWarpAdapter(IID_PPV_ARGS(warpAdapter.GetAddressOf()));
        if (FAILED(hr)) {
            AGI_LOG_ERROR("EnumWarpAdapter failed (0x{:08X}).", static_cast<u32>(hr));
            return false;
        }
        hr = D3D12CreateDevice(
            warpAdapter.Get(),
            D3D_FEATURE_LEVEL_11_0,
            IID_PPV_ARGS(m_impl->device.ReleaseAndGetAddressOf())
        );
        if (FAILED(hr)) {
            AGI_LOG_ERROR("D3D12CreateDevice (WARP) failed (0x{:08X}).", static_cast<u32>(hr));
            return false;
        }
        warpAdapter.As(&m_impl->adapter);
        m_isWarp = true;
        DXGI_ADAPTER_DESC warpDesc{};
        if (SUCCEEDED(warpAdapter->GetDesc(&warpDesc))) {
            m_impl->dedicatedVideoMemoryBytes = warpDesc.DedicatedVideoMemory;
            m_impl->sharedSystemMemoryBytes   = warpDesc.SharedSystemMemory;
            m_adapterName                     = wideToUtf8(warpDesc.Description);
        } else {
            m_adapterName = "Microsoft Basic Render Driver (WARP12)";
        }
    }

    // 2. Create Direct Command Queue
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type     = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    queueDesc.Flags    = D3D12_COMMAND_QUEUE_FLAG_NONE;

    hr = m_impl->device->CreateCommandQueue(
        &queueDesc, IID_PPV_ARGS(m_impl->commandQueue.ReleaseAndGetAddressOf()));
    if (FAILED(hr)) {
        AGI_LOG_ERROR("CreateCommandQueue failed (0x{:08X}).", static_cast<u32>(hr));
        return false;
    }

    // 3. Create Flip-Model SwapChain (if windowed)
    if (m_impl->hwnd != nullptr) {
        DXGI_SWAP_CHAIN_DESC1 scDesc{};
        scDesc.BufferCount      = kFrameCount;
        scDesc.Width            = m_width;
        scDesc.Height           = m_height;
        scDesc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
        scDesc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scDesc.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        scDesc.SampleDesc.Count = 1;
        scDesc.Flags            = m_impl->swapChainFlags;

        ComPtr<IDXGISwapChain1> swapChain1;
        hr = m_impl->dxgiFactory->CreateSwapChainForHwnd(
            m_impl->commandQueue.Get(),
            m_impl->hwnd,
            &scDesc,
            nullptr,
            nullptr,
            swapChain1.GetAddressOf()
        );
        if (FAILED(hr)) {
            AGI_LOG_ERROR("CreateSwapChainForHwnd failed (0x{:08X}).", static_cast<u32>(hr));
            return false;
        }

        m_impl->dxgiFactory->MakeWindowAssociation(m_impl->hwnd, DXGI_MWA_NO_ALT_ENTER);
        if (FAILED(swapChain1.As(&m_impl->swapChain))) {
            return false;
        }
    }

    // 4. Create Descriptor Heaps (RTV, DSV, Shader-Visible CBV_SRV_UAV)
    m_impl->nextSrvSlot = 0;
    m_impl->freeSrvSlots.clear();
    m_impl->srvPeakUsed = 0;
    m_impl->nextDsvSlot = 1;
    m_impl->freeDsvSlots.clear();
    m_impl->dsvPeakUsed = 1;
    m_impl->userBufferCount          = 0;
    m_impl->userBufferLogicalBytes   = 0;
    m_impl->userBufferPlacedBytes    = 0;
    m_impl->userTextureCount         = 0;
    m_impl->userTextureLogicalBytes  = 0;
    m_impl->userTexturePlacedBytes   = 0;
    m_impl->pendingDeferredPlacedBytes = 0;
    {
        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
        rtvHeapDesc.NumDescriptors = kMaxRtvDescriptors;
        rtvHeapDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvHeapDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if (FAILED(m_impl->device->CreateDescriptorHeap(
                &rtvHeapDesc, IID_PPV_ARGS(m_impl->rtvHeap.ReleaseAndGetAddressOf())))) {
            return false;
        }
        m_impl->rtvDescriptorSize = m_impl->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
        dsvHeapDesc.NumDescriptors = kMaxDsvDescriptors;
        dsvHeapDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsvHeapDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if (FAILED(m_impl->device->CreateDescriptorHeap(
                &dsvHeapDesc, IID_PPV_ARGS(m_impl->dsvHeap.ReleaseAndGetAddressOf())))) {
            return false;
        }
        m_impl->dsvDescriptorSize = m_impl->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);

        D3D12_DESCRIPTOR_HEAP_DESC srvHeapDesc{};
        srvHeapDesc.NumDescriptors = kMaxSrvDescriptors;
        srvHeapDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvHeapDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(m_impl->device->CreateDescriptorHeap(
                &srvHeapDesc, IID_PPV_ARGS(m_impl->srvHeap.ReleaseAndGetAddressOf())))) {
            return false;
        }
        m_impl->srvDescriptorSize = m_impl->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    // 5. Create Per-Frame Command Allocators, Persistently Mapped Upload Arenas & Command Lists
    for (u32 i = 0; i < kFrameCount; ++i) {
        if (FAILED(m_impl->device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(m_impl->commandAllocators[i].ReleaseAndGetAddressOf())))) {
            return false;
        }
        if (!m_impl->uploadArenas[i].create(
                m_impl->device.Get(),
                desc.frameUploadArenaBytes,
                desc.maxFrameUploadArenaBytes,
                desc.allowUploadArenaGrowth)) {
            return false;
        }
        m_impl->frameFenceValues[i] = 0;
    }

    if (FAILED(m_impl->device->CreateCommandList(
            0,
            D3D12_COMMAND_LIST_TYPE_DIRECT,
            m_impl->commandAllocators[0].Get(),
            nullptr,
            IID_PPV_ARGS(m_impl->commandList.ReleaseAndGetAddressOf())))) {
        return false;
    }
    if (!m_impl->checked(GraphicsFault::ListClose, [&] { return m_impl->commandList->Close(); })) return false;
    m_impl->isFrameOpen            = false;
    m_impl->nextFenceValue         = 1;
    m_impl->lastSignaledFenceValue = 0;

    if (FAILED(m_impl->device->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_PPV_ARGS(m_impl->uploadAllocator.ReleaseAndGetAddressOf())))) {
        return false;
    }
    if (FAILED(m_impl->device->CreateCommandList(
            0,
            D3D12_COMMAND_LIST_TYPE_DIRECT,
            m_impl->uploadAllocator.Get(),
            nullptr,
            IID_PPV_ARGS(m_impl->uploadCommandList.ReleaseAndGetAddressOf())))) {
        return false;
    }
    if (!m_impl->checked(GraphicsFault::UploadListClose, [&] { return m_impl->uploadCommandList->Close(); })) return false;

    // 6. Create Fence & OS Synchronization Event
    if (FAILED(m_impl->device->CreateFence(
            0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(m_impl->fence.ReleaseAndGetAddressOf())))) {
        return false;
    }
    m_impl->fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (m_impl->fenceEvent == nullptr) {
        return false;
    }

    // 7. Create Asynchronous D3D12 GPU Timestamp Query Heap & Readback Ring (when profiling enabled)
    m_impl->gpuProfilingActive            = false;
    m_impl->gpuTimestampFrequencyHz       = 0;
    m_impl->timestampReadbackPlacedBytes  = 0;
    m_impl->submittedFrameCounter         = 0;
    m_impl->lastCompletedGpuProfile       = GpuFrameProfile{};
    for (GpuQuerySlotState& slot : m_impl->gpuQuerySlots) {
        slot.resetForRecording(0);
    }

#if AGI_ENABLE_PROFILING
    if (desc.enableGpuProfiling) {
        UINT64 tsFreq = 0;
        if (SUCCEEDED(m_impl->commandQueue->GetTimestampFrequency(&tsFreq)) && tsFreq > 0u) {
            D3D12_QUERY_HEAP_DESC qhDesc{};
            qhDesc.Type     = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
            qhDesc.Count    = kTotalTimestampQueries;
            qhDesc.NodeMask = 0;

            const D3D12_HEAP_PROPERTIES rbHeap = makeHeapProps(D3D12_HEAP_TYPE_READBACK);
            const D3D12_RESOURCE_DESC rbDesc   = makeBufferDesc(
                static_cast<u64>(kTotalTimestampQueries) * sizeof(u64));

            if (SUCCEEDED(m_impl->device->CreateQueryHeap(
                    &qhDesc, IID_PPV_ARGS(m_impl->timestampQueryHeap.ReleaseAndGetAddressOf()))) &&
                SUCCEEDED(m_impl->device->CreateCommittedResource(
                    &rbHeap,
                    D3D12_HEAP_FLAG_NONE,
                    &rbDesc,
                    D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr,
                    IID_PPV_ARGS(m_impl->timestampReadbackBuffer.ReleaseAndGetAddressOf())))) {
                m_impl->gpuTimestampFrequencyHz      = static_cast<u64>(tsFreq);
                m_impl->timestampReadbackPlacedBytes =
                    m_impl->device->GetResourceAllocationInfo(0, 1, &rbDesc).SizeInBytes;
                m_impl->gpuProfilingActive = true;
            } else {
                m_impl->timestampQueryHeap.Reset();
                m_impl->timestampReadbackBuffer.Reset();
            }
        }
    }
#endif

    if (!createRenderTargetsAndDepth(*m_impl, m_width, m_height)) return m_impl->fail(GraphicsFault::None, E_FAIL);
    m_impl->device.As(&m_impl->infoQueue);
    m_impl->state = GraphicsBackendState::Ready;
    return true;
}

bool GraphicsDevice::shutdown() {
    if (!m_impl || m_impl->state == GraphicsBackendState::Stopped) return true;
    if (m_impl->isFrameOpen && m_impl->commandList) {
        m_impl->checked(GraphicsFault::ListClose, [&] { return m_impl->commandList->Close(); });
        m_impl->isFrameOpen = false; // unsubmitted recording is abandoned
    }
    if (!m_impl->drainForTeardown()) {
        m_impl->fail(GraphicsFault::Wait, E_FAIL);
        m_impl->quarantine = m_impl; // retain possibly in-flight objects until process exit
        return false;
    }
    m_impl->quarantine.reset();
    m_impl->reclaimCompletedResources(true);
    for (auto& arena : m_impl->uploadArenas) arena.destroy();
    m_impl->state = GraphicsBackendState::Stopped;
    m_impl->gpuProfilingActive = false;
    return true;
}

bool GraphicsDevice::resize(u32 width, u32 height) {
    if (width == 0 || height == 0 || !m_impl || !m_impl->ready() || m_impl->isFrameOpen) {
        return false;
    }

    if (!m_impl->waitForGpuIdle()) return false;
    m_impl->reclaimCompletedResources(false);

    for (auto& rt : m_impl->renderTargets) {
        rt.Reset();
    }
    m_impl->depthStencilBuffer.Reset();

    m_width  = width;
    m_height = height;

    if (m_impl->swapChain) {
        const HRESULT hr = m_impl->swapChain->ResizeBuffers(
            kFrameCount, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, m_impl->swapChainFlags);
        if (FAILED(hr)) {
            return m_impl->fail(GraphicsFault::None, hr);
        }
    }

    m_impl->frameFenceValues.fill(0);
    if (!createRenderTargetsAndDepth(*m_impl, width, height)) return m_impl->fail(GraphicsFault::None, E_FAIL);
    return true;
}

bool GraphicsDevice::beginFrame(const math::Vec4& clearColor) {
    if (!m_impl || !m_impl->ready() || m_impl->isFrameOpen) return false;
    const u32 idx           = m_impl->frameIndex;
    const u64 requiredFence = m_impl->frameFenceValues[idx];

    {
        AGI_PROFILE_SCOPE(ProfileZoneId::FenceWait);
        if (!m_impl->waitForFence(requiredFence)) return false;
        m_impl->reclaimCompletedResources(false);
        if (!m_impl->ready()) return false;
    }

    AGI_PROFILE_SCOPE(ProfileZoneId::RenderPrep);

    // Harvest previous frame's resolved GPU timestamps for this slot (guaranteed complete, zero global wait)
    if (m_impl->gpuProfilingActive && m_impl->gpuQuerySlots[idx].submitted) {
        m_impl->harvestCompletedGpuSlot(idx);
    }
    m_impl->gpuQuerySlots[idx].resetForRecording(m_impl->submittedFrameCounter + 1u);

    m_impl->uploadArenas[idx].reset();
    if (!m_impl->checked(GraphicsFault::AllocatorReset, [&] { return m_impl->commandAllocators[idx]->Reset(); }) ||
        !m_impl->checked(GraphicsFault::ListReset, [&] { return m_impl->commandList->Reset(m_impl->commandAllocators[idx].Get(), nullptr); })) return false;
    m_impl->isFrameOpen = true;
    m_impl->frameGeometry = {}; // Reset() dropped every input-assembler binding

    m_impl->beginGpuPass(GpuPassId::TotalFrame);
    m_impl->beginGpuPass(GpuPassId::ClearAndSetup);

    // Transition current backbuffer: PRESENT -> RENDER_TARGET
    const D3D12_RESOURCE_BARRIER toRenderTarget = makeTransitionBarrier(
        m_impl->renderTargets[idx].Get(),
        D3D12_RESOURCE_STATE_PRESENT,
        D3D12_RESOURCE_STATE_RENDER_TARGET
    );
    m_impl->commandList->ResourceBarrier(1, &toRenderTarget);

    m_impl->bindMainRenderTargets();

    const FLOAT rgba[4] = {clearColor.x, clearColor.y, clearColor.z, clearColor.w};
    m_impl->commandList->ClearRenderTargetView(m_impl->rtvHandles[idx], rgba, 0, nullptr);
    m_impl->commandList->ClearDepthStencilView(
        m_impl->mainDsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    m_impl->endGpuPass(GpuPassId::ClearAndSetup);
    return true;
}

bool GraphicsDevice::endFrame() {
    if (!m_impl || !m_impl->ready() || !m_impl->isFrameOpen) return false;
    AGI_PROFILE_SCOPE(ProfileZoneId::CommandSubmission);

    const u32 idx = m_impl->frameIndex;
    m_impl->lastRenderedFrameIndex = idx;

    // Transition current backbuffer: RENDER_TARGET -> PRESENT
    const D3D12_RESOURCE_BARRIER toPresent = makeTransitionBarrier(
        m_impl->renderTargets[idx].Get(),
        D3D12_RESOURCE_STATE_RENDER_TARGET,
        D3D12_RESOURCE_STATE_PRESENT
    );
    m_impl->commandList->ResourceBarrier(1, &toPresent);

    m_impl->endGpuPass(GpuPassId::TotalFrame);
    m_impl->resolveActiveFrameGpuQueries();

    if (!m_impl->checked(GraphicsFault::ListClose, [&] { return m_impl->commandList->Close(); })) return false;
    m_impl->isFrameOpen = false;

    ID3D12CommandList* cmdLists[] = {m_impl->commandList.Get()};
    m_impl->commandQueue->ExecuteCommandLists(1, cmdLists);

    if (m_impl->inject(GraphicsFault::Present)) return m_impl->fail(GraphicsFault::Present, E_FAIL);
    if (m_impl->swapChain) {
        const UINT syncInterval = m_vsync ? 1u : 0u;
        const UINT presentFlags = (!m_vsync && m_impl->allowTearing) ? DXGI_PRESENT_ALLOW_TEARING : 0u;
        if (!m_impl->checked(GraphicsFault::Present, [&] { return m_impl->swapChain->Present(syncInterval, presentFlags); })) return false;
    }

    u64 fenceValue = 0;
    if (!m_impl->signal(fenceValue)) return false;
    m_impl->frameFenceValues[idx]  = fenceValue;
    ++m_impl->submittedFrameCounter;
    if (m_impl->gpuProfilingActive && m_impl->gpuQuerySlots[idx].allocatedQueries > 0u) {
        m_impl->gpuQuerySlots[idx].submitted = true;
    }
    m_impl->finalizeOpenFrameRetirements(fenceValue);

    if (m_impl->swapChain) {
        m_impl->frameIndex = m_impl->swapChain->GetCurrentBackBufferIndex();
    } else {
        m_impl->frameIndex = (idx + 1u) % m_impl->bufferCount;
    }
    return true;
}

bool GraphicsDevice::waitIdle() {
    return m_impl && m_impl->ready() && m_impl->waitForGpuIdle();
}

GraphicsBackendState GraphicsDevice::state() const noexcept { return m_impl->state; }
GraphicsFailure GraphicsDevice::failure() const noexcept { return m_impl->failure; }
bool GraphicsDevice::injectFailureOnce(GraphicsFault op) noexcept {
    if (!m_impl->ready() || !m_impl->faultInjectionEnabled) return false;
    m_impl->injectedFault = op;
    return true;
}
u64 GraphicsDevice::submittedFrameNumber() const noexcept { return m_impl->submittedFrameCounter; }
u64 GraphicsDevice::droppedGpuProfileCount() const noexcept { return m_impl->droppedProfiles; }
std::vector<GpuFrameProfile> GraphicsDevice::takeCompletedGpuProfiles() {
    m_impl->pollReadyGpuQueriesNonBlocking();
    std::vector<GpuFrameProfile> result(m_impl->completedProfiles.begin(),
        m_impl->completedProfiles.begin() + m_impl->completedProfileCount);
    m_impl->completedProfileCount = 0;
    return result;
}
GraphicsDiagnostics GraphicsDevice::diagnostics() const {
    GraphicsDiagnostics result{m_impl->debugLayerActive, m_impl->gpuValidationActive, !!m_impl->infoQueue, 0};
    if (m_impl->infoQueue) {
        const u64 count = m_impl->infoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
        for (u64 i = 0; i < count; ++i) {
            SIZE_T bytes = 0;
            if (FAILED(m_impl->infoQueue->GetMessage(i, nullptr, &bytes))) continue;
            std::vector<u8> storage(bytes);
            auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            if (SUCCEEDED(m_impl->infoQueue->GetMessage(i, msg, &bytes))) {
                if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) ++result.errors;
                else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING) ++result.warnings;
            }
        }
        result.discarded = m_impl->infoQueue->GetNumMessagesDiscardedByMessageCountLimit();
    }
    return result;
}

std::vector<std::string> GraphicsDevice::diagnosticMessages(bool includeWarnings) const {
    std::vector<std::string> out;
    if (!m_impl || !m_impl->infoQueue) return out;
    const u64 count = m_impl->infoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
    const D3D12_MESSAGE_SEVERITY limit = includeWarnings ? D3D12_MESSAGE_SEVERITY_WARNING : D3D12_MESSAGE_SEVERITY_ERROR;
    for (u64 i = 0; i < count; ++i) {
        SIZE_T bytes = 0;
        if (FAILED(m_impl->infoQueue->GetMessage(i, nullptr, &bytes))) continue;
        std::vector<u8> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(m_impl->infoQueue->GetMessage(i, msg, &bytes)) || msg->Severity > limit) continue;
        static constexpr const char* kNames[] = {"CORRUPTION", "ERROR", "WARNING", "INFO", "MESSAGE"};
        const usize sev = static_cast<usize>(msg->Severity);
        out.push_back(std::string(sev < 5 ? kNames[sev] : "?") + " #" + std::to_string(static_cast<int>(msg->ID)) + ": " +
                      std::string(msg->pDescription, msg->DescriptionByteLength ? msg->DescriptionByteLength - 1 : 0));
    }
    return out;
}

bool GraphicsDevice::isTearingSupported() const noexcept {
    return m_impl && m_impl->allowTearing;
}

FrameUploadAllocation GraphicsDevice::allocateFrameUpload(usize sizeBytes, usize alignment) {
    if (!m_impl || !m_impl->device) {
        return {};
    }
    if (!m_impl->ready() || !m_impl->isFrameOpen) return {};
    return m_impl->uploadArenas[m_impl->frameIndex].allocate(sizeBytes, alignment);
}

UploadArenaStats GraphicsDevice::currentUploadArenaStats() const noexcept {
    if (!m_impl || !m_impl->device) {
        return {};
    }
    const u32 activeIdx = m_impl->isFrameOpen ? m_impl->frameIndex : m_impl->lastRenderedFrameIndex;
    return m_impl->uploadArenas[activeIdx].stats();
}

GraphicsMemoryStats GraphicsDevice::queryMemoryStats() const noexcept {
    if (!m_impl || !m_impl->device) {
        return {};
    }

    GraphicsMemoryStats out{};
    const u32 activeIdx   = m_impl->isFrameOpen ? m_impl->frameIndex : m_impl->lastRenderedFrameIndex;
    out.activeUploadArena = m_impl->uploadArenas[activeIdx].stats();

    u32 uploadBufferPages   = 0;
    u64 uploadPlacedBytes   = 0;
    for (const FrameUploadArena& arena : m_impl->uploadArenas) {
        out.totalUploadCapacityBytes += arena.totalCapacityBytes;
        out.totalUploadUsedBytes     += arena.frameUsedBytes;
        out.peakUploadUsedBytes       = std::max(out.peakUploadUsedBytes, arena.peakUsedBytes);
        uploadBufferPages            += static_cast<u32>(arena.pages.size());
        for (const auto& page : arena.pages) {
            uploadPlacedBytes += alignUp(page.capacity, D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT);
        }
    }

    out.activeUploadUtilization = (out.activeUploadArena.capacityBytes > 0u)
        ? (static_cast<f32>(out.activeUploadArena.usedBytes) /
           static_cast<f32>(out.activeUploadArena.capacityBytes))
        : 0.0f;

    // Buffers = user meshes + persistent upload arena pages + optional GPU timestamp readback buffer
    const u32 readbackBufferCount   = m_impl->timestampReadbackBuffer ? 1u : 0u;
    const u64 readbackLogicalBytes  = m_impl->timestampReadbackBuffer
        ? (static_cast<u64>(kTotalTimestampQueries) * sizeof(u64)) : 0u;
    out.liveBufferCount        = m_impl->userBufferCount + uploadBufferPages + readbackBufferCount;
    out.liveBufferLogicalBytes = m_impl->userBufferLogicalBytes + out.totalUploadCapacityBytes + readbackLogicalBytes;
    out.liveBufferPlacedBytes  = m_impl->userBufferPlacedBytes + uploadPlacedBytes + m_impl->timestampReadbackPlacedBytes;

    // Textures = user textures/shadowmaps + swapchain/offscreen color buffers + main depth buffer
    out.liveTextureCount        = m_impl->userTextureCount + m_impl->bufferCount + 1u;
    out.liveTextureLogicalBytes = m_impl->userTextureLogicalBytes +
                                  m_impl->internalRenderTargetLogicalBytes +
                                  m_impl->internalDepthLogicalBytes;
    out.liveTexturePlacedBytes  = m_impl->userTexturePlacedBytes +
                                  m_impl->internalRenderTargetPlacedBytes +
                                  m_impl->internalDepthPlacedBytes;

    out.pendingDeferredCount = static_cast<u32>(m_impl->deferredDeletions.size());
    out.pendingDeferredBytes = m_impl->pendingDeferredPlacedBytes;

    // DXGI 1.4+ Video Memory Budget & Current Usage
    out.dedicatedVideoMemoryBytes = m_impl->dedicatedVideoMemoryBytes;
    out.sharedSystemMemoryBytes   = m_impl->sharedSystemMemoryBytes;
    if (m_impl->adapter) {
        ComPtr<IDXGIAdapter3> adapter3;
        if (SUCCEEDED(m_impl->adapter.As(&adapter3))) {
            DXGI_QUERY_VIDEO_MEMORY_INFO localInfo{};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(
                    0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &localInfo))) {
                out.vramUsageBytes                = localInfo.CurrentUsage;
                out.vramBudgetBytes               = localInfo.Budget;
                out.vramAvailableReservationBytes = localInfo.AvailableForReservation;
            }
            DXGI_QUERY_VIDEO_MEMORY_INFO nonLocalInfo{};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(
                    0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocalInfo))) {
                out.sharedMemoryUsageBytes  = nonLocalInfo.CurrentUsage;
                out.sharedMemoryBudgetBytes = nonLocalInfo.Budget;
            }
        }
    }

    // Descriptor Heaps
    out.rtvUsed     = m_impl->bufferCount;
    out.rtvCapacity = kMaxRtvDescriptors;
    out.dsvUsed     = (m_impl->nextDsvSlot >= m_impl->freeDsvSlots.size())
        ? (m_impl->nextDsvSlot - static_cast<u32>(m_impl->freeDsvSlots.size())) : 0u;
    out.dsvCapacity = kMaxDsvDescriptors;
    out.dsvPeakUsed = m_impl->dsvPeakUsed;
    out.srvUsed     = (m_impl->nextSrvSlot >= m_impl->freeSrvSlots.size())
        ? (m_impl->nextSrvSlot - static_cast<u32>(m_impl->freeSrvSlots.size())) : 0u;
    out.srvCapacity = kMaxSrvDescriptors;
    out.srvPeakUsed = m_impl->srvPeakUsed;

    return out;
}

GpuFrameProfile GraphicsDevice::lastCompletedGpuProfile() const noexcept {
    if (!m_impl || !m_impl->device || !m_impl->gpuProfilingActive) {
        return {};
    }
    m_impl->pollReadyGpuQueriesNonBlocking();
    return m_impl->ready() ? m_impl->lastCompletedGpuProfile : GpuFrameProfile{};
}

bool GraphicsDevice::isGpuProfilingActive() const noexcept {
    return m_impl && m_impl->gpuProfilingActive;
}

u64 GraphicsDevice::gpuTimestampFrequencyHz() const noexcept {
    return m_impl ? m_impl->gpuTimestampFrequencyHz : 0u;
}

u32 GraphicsDevice::pendingDeferredResourceCount() const noexcept {
    if (!m_impl) {
        return 0;
    }
    return static_cast<u32>(m_impl->deferredDeletions.size());
}

bool GraphicsDevice::readBackbufferRGBA8(std::vector<u32>& outPixels, u32& outWidth, u32& outHeight) {
    if (!m_impl || !m_impl->ready() || m_impl->isFrameOpen || !m_impl->waitForGpuIdle()) return false;

    ID3D12Resource* srcTex = m_impl->renderTargets[m_impl->lastRenderedFrameIndex].Get();
    if (srcTex == nullptr) {
        return false;
    }

    const D3D12_RESOURCE_DESC srcDesc = srcTex->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT numRows     = 0;
    UINT64 rowBytes  = 0;
    UINT64 totalSize = 0;

    m_impl->device->GetCopyableFootprints(
        &srcDesc, 0, 1, 0, &footprint, &numRows, &rowBytes, &totalSize);

    const D3D12_HEAP_PROPERTIES readbackHeap = makeHeapProps(D3D12_HEAP_TYPE_READBACK);
    const D3D12_RESOURCE_DESC readbackDesc   = makeBufferDesc(totalSize);

    ComPtr<ID3D12Resource> readbackBuffer;
    if (FAILED(m_impl->device->CreateCommittedResource(
            &readbackHeap,
            D3D12_HEAP_FLAG_NONE,
            &readbackDesc,
            D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr,
            IID_PPV_ARGS(readbackBuffer.GetAddressOf())))) {
        return false;
    }

    const bool copyOk = m_impl->executeUpload([&](ID3D12GraphicsCommandList* cmd) {
        const D3D12_RESOURCE_BARRIER toCopySrc = makeTransitionBarrier(
            srcTex, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->ResourceBarrier(1, &toCopySrc);

        D3D12_TEXTURE_COPY_LOCATION dstLoc{};
        dstLoc.pResource       = readbackBuffer.Get();
        dstLoc.Type            = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dstLoc.PlacedFootprint = footprint;

        D3D12_TEXTURE_COPY_LOCATION srcLoc{};
        srcLoc.pResource        = srcTex;
        srcLoc.Type             = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        srcLoc.SubresourceIndex = 0;

        cmd->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

        const D3D12_RESOURCE_BARRIER backToPresent = makeTransitionBarrier(
            srcTex, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
        cmd->ResourceBarrier(1, &backToPresent);
    });

    if (!copyOk) {
        ComPtr<IUnknown> retained;
        readbackBuffer.As(&retained);
        m_impl->deferObject(std::move(retained));
        return false;
    }

    outWidth  = static_cast<u32>(srcDesc.Width);
    outHeight = srcDesc.Height;
    outPixels.resize(static_cast<usize>(outWidth) * outHeight);

    const D3D12_RANGE readRange{0, static_cast<SIZE_T>(totalSize)};
    void* mappedData = nullptr;
    if (FAILED(readbackBuffer->Map(0, &readRange, &mappedData))) {
        return false;
    }

    const auto* srcBytes = static_cast<const u8*>(mappedData) + footprint.Offset;
    for (u32 y = 0; y < outHeight; ++y) {
        std::memcpy(
            &outPixels[static_cast<usize>(y) * outWidth],
            srcBytes + static_cast<usize>(y) * footprint.Footprint.RowPitch,
            static_cast<usize>(outWidth) * sizeof(u32)
        );
    }

    const D3D12_RANGE emptyWriteRange{0, 0};
    readbackBuffer->Unmap(0, &emptyWriteRange);
    return true;
}

} // namespace agi
