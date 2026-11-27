#pragma once

#include "agi/core/Log.hpp"
#include "agi/core/Types.hpp"
#include "agi/renderer/GraphicsDevice.hpp"
#include "agi/renderer/Shader.hpp"
#include "agi/renderer/ShadowMap.hpp"
#include "agi/renderer/Texture2D.hpp"

#include <Windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cstring>
#include <functional>
#include <vector>

namespace agi {

using Microsoft::WRL::ComPtr;

inline constexpr u32   kFrameCount        = 2;
inline constexpr u32   kMaxRtvDescriptors = 8;
inline constexpr u32   kMaxDsvDescriptors = 8;
inline constexpr u32   kMaxSrvDescriptors = 256;
inline constexpr usize kFrameArenaBytes   = 512u * 1024u; // 512 KB per frame-in-flight

[[nodiscard]] constexpr usize alignUp(usize value, usize alignment) noexcept {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

[[nodiscard]] inline D3D12_HEAP_PROPERTIES makeHeapProps(D3D12_HEAP_TYPE type) noexcept {
    D3D12_HEAP_PROPERTIES props{};
    props.Type                 = type;
    props.CPUPageProperty      = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
    props.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
    props.CreationNodeMask     = 1;
    props.VisibleNodeMask      = 1;
    return props;
}

[[nodiscard]] inline D3D12_RESOURCE_DESC makeBufferDesc(u64 byteSize) noexcept {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension          = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Alignment          = 0;
    desc.Width              = byteSize;
    desc.Height             = 1;
    desc.DepthOrArraySize   = 1;
    desc.MipLevels          = 1;
    desc.Format             = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count   = 1;
    desc.SampleDesc.Quality = 0;
    desc.Layout             = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags              = D3D12_RESOURCE_FLAG_NONE;
    return desc;
}

[[nodiscard]] inline D3D12_RESOURCE_BARRIER makeTransitionBarrier(
    ID3D12Resource* resource,
    D3D12_RESOURCE_STATES stateBefore,
    D3D12_RESOURCE_STATES stateAfter) noexcept {

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags                  = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource   = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = stateBefore;
    barrier.Transition.StateAfter  = stateAfter;
    return barrier;
}

struct DescriptorHandle {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    u32                         index{UINT32_MAX};

    [[nodiscard]] bool isValid() const noexcept { return index != UINT32_MAX; }
};

struct FrameUploadArena {
    ComPtr<ID3D12Resource>    buffer;
    u8*                       mappedPtr{nullptr};
    D3D12_GPU_VIRTUAL_ADDRESS gpuBase{0};
    usize                     capacity{kFrameArenaBytes};
    usize                     offset{0};

    [[nodiscard]] bool create(ID3D12Device* device, usize sizeBytes = kFrameArenaBytes) {
        capacity = alignUp(sizeBytes, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        offset   = 0;

        const D3D12_HEAP_PROPERTIES heapProps = makeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
        const D3D12_RESOURCE_DESC bufDesc     = makeBufferDesc(capacity);

        HRESULT hr = device->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &bufDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(buffer.ReleaseAndGetAddressOf())
        );
        if (FAILED(hr)) {
            return false;
        }

        const D3D12_RANGE readRange{0, 0}; // CPU never reads from upload buffer
        void* rawPtr = nullptr;
        hr = buffer->Map(0, &readRange, &rawPtr);
        if (FAILED(hr)) {
            return false;
        }

        mappedPtr = static_cast<u8*>(rawPtr);
        gpuBase   = buffer->GetGPUVirtualAddress();
        return true;
    }

    void destroy() {
        if (buffer && mappedPtr != nullptr) {
            buffer->Unmap(0, nullptr);
            mappedPtr = nullptr;
        }
        buffer.Reset();
        gpuBase = 0;
        offset  = 0;
    }

    void reset() noexcept { offset = 0; }

    template <typename T>
    [[nodiscard]] D3D12_GPU_VIRTUAL_ADDRESS allocateConstant(const T& data) noexcept {
        static_assert(sizeof(T) % 16 == 0, "HLSL cbuffer struct must be 16-byte aligned.");
        const usize alignedOffset = alignUp(offset, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        const usize paddedSize    = alignUp(sizeof(T), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        if (alignedOffset + paddedSize > capacity) {
            AGI_LOG_ERROR("FrameUploadArena overflow ({} / {} bytes)!", alignedOffset + paddedSize, capacity);
            return gpuBase;
        }
        std::memcpy(mappedPtr + alignedOffset, &data, sizeof(T));
        offset = alignedOffset + paddedSize;
        return gpuBase + static_cast<D3D12_GPU_VIRTUAL_ADDRESS>(alignedOffset);
    }
};

struct GraphicsDevice::Impl {
    ComPtr<IDXGIFactory4>                     dxgiFactory;
    ComPtr<ID3D12Device>                      device;
    ComPtr<ID3D12CommandQueue>                commandQueue;
    ComPtr<IDXGISwapChain3>                   swapChain;

    // Frame command recording & synchronization
    std::array<ComPtr<ID3D12CommandAllocator>, kFrameCount> commandAllocators{};
    std::array<FrameUploadArena, kFrameCount>               uploadArenas{};
    std::array<u64, kFrameCount>                            frameFenceValues{};
    ComPtr<ID3D12GraphicsCommandList>                       commandList;

    // Dedicated synchronous upload command list for asset initialization/readback
    ComPtr<ID3D12CommandAllocator>            uploadAllocator;
    ComPtr<ID3D12GraphicsCommandList>         uploadCommandList;

    ComPtr<ID3D12Fence>                       fence;
    HANDLE                                    fenceEvent{nullptr};
    u64                                       nextFenceValue{1};
    u32                                       frameIndex{0};
    u32                                       lastRenderedFrameIndex{0};

    // Descriptor heaps
    ComPtr<ID3D12DescriptorHeap>              rtvHeap;
    ComPtr<ID3D12DescriptorHeap>              dsvHeap;
    ComPtr<ID3D12DescriptorHeap>              srvHeap;
    u32                                       rtvDescriptorSize{0};
    u32                                       dsvDescriptorSize{0};
    u32                                       srvDescriptorSize{0};

    u32                                       nextSrvSlot{0};
    std::vector<u32>                          freeSrvSlots;
    u32                                       nextDsvSlot{1}; // Slot 0 reserved for main depth buffer
    std::vector<u32>                          freeDsvSlots;

    // Render targets & depth buffer
    std::array<ComPtr<ID3D12Resource>, kFrameCount> renderTargets{};
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, kFrameCount> rtvHandles{};
    u32                                       bufferCount{kFrameCount};

    ComPtr<ID3D12Resource>                    depthStencilBuffer;
    D3D12_CPU_DESCRIPTOR_HANDLE               mainDsvHandle{};

    D3D12_VIEWPORT                            mainViewport{};
    D3D12_RECT                                mainScissorRect{};
    HWND                                      hwnd{nullptr};

    [[nodiscard]] DescriptorHandle allocateSrv() {
        u32 slot = UINT32_MAX;
        if (!freeSrvSlots.empty()) {
            slot = freeSrvSlots.back();
            freeSrvSlots.pop_back();
        } else if (nextSrvSlot < kMaxSrvDescriptors) {
            slot = nextSrvSlot++;
        } else {
            AGI_LOG_ERROR("D3D12 SRV descriptor heap exhausted!");
            return {};
        }

        DescriptorHandle handle{};
        handle.index   = slot;
        handle.cpu     = srvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.cpu.ptr += static_cast<SIZE_T>(slot) * srvDescriptorSize;
        handle.gpu     = srvHeap->GetGPUDescriptorHandleForHeapStart();
        handle.gpu.ptr += static_cast<UINT64>(slot) * srvDescriptorSize;
        return handle;
    }

    void freeSrv(DescriptorHandle& handle) noexcept {
        if (handle.isValid()) {
            freeSrvSlots.push_back(handle.index);
            handle = DescriptorHandle{};
        }
    }

    [[nodiscard]] DescriptorHandle allocateDsv() {
        u32 slot = UINT32_MAX;
        if (!freeDsvSlots.empty()) {
            slot = freeDsvSlots.back();
            freeDsvSlots.pop_back();
        } else if (nextDsvSlot < kMaxDsvDescriptors) {
            slot = nextDsvSlot++;
        } else {
            AGI_LOG_ERROR("D3D12 DSV descriptor heap exhausted!");
            return {};
        }

        DescriptorHandle handle{};
        handle.index   = slot;
        handle.cpu     = dsvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.cpu.ptr += static_cast<SIZE_T>(slot) * dsvDescriptorSize;
        return handle;
    }

    void freeDsv(DescriptorHandle& handle) noexcept {
        if (handle.isValid()) {
            freeDsvSlots.push_back(handle.index);
            handle = DescriptorHandle{};
        }
    }

    void bindMainRenderTargets() const {
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHandles[frameIndex];
        commandList->OMSetRenderTargets(1, &rtv, FALSE, &mainDsvHandle);
        commandList->RSSetViewports(1, &mainViewport);
        commandList->RSSetScissorRects(1, &mainScissorRect);
    }

    void waitForGpuIdle() {
        if (!commandQueue || !fence || fenceEvent == nullptr) {
            return;
        }
        const u64 fenceToWait = nextFenceValue++;
        if (SUCCEEDED(commandQueue->Signal(fence.Get(), fenceToWait))) {
            if (fence->GetCompletedValue() < fenceToWait) {
                fence->SetEventOnCompletion(fenceToWait, fenceEvent);
                WaitForSingleObject(fenceEvent, INFINITE);
            }
        }
    }

    [[nodiscard]] bool executeUpload(const std::function<void(ID3D12GraphicsCommandList*)>& recordFn) {
        if (FAILED(uploadAllocator->Reset())) {
            return false;
        }
        if (FAILED(uploadCommandList->Reset(uploadAllocator.Get(), nullptr))) {
            return false;
        }

        recordFn(uploadCommandList.Get());

        if (FAILED(uploadCommandList->Close())) {
            return false;
        }

        ID3D12CommandList* lists[] = {uploadCommandList.Get()};
        commandQueue->ExecuteCommandLists(1, lists);
        waitForGpuIdle();
        return true;
    }
};

struct Texture2D::Impl {
    GraphicsDevice::Impl*  ownerDevice{nullptr};
    ComPtr<ID3D12Resource> resource;
    DescriptorHandle       srvHandle{};

    ~Impl() {
        if (ownerDevice != nullptr && srvHandle.isValid()) {
            ownerDevice->freeSrv(srvHandle);
        }
    }
};

struct Shader::Impl {
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
};

struct ShadowMap::Impl {
    GraphicsDevice::Impl*  ownerDevice{nullptr};
    ComPtr<ID3D12Resource> depthTex;
    DescriptorHandle       dsvHandle{};
    DescriptorHandle       srvHandle{};
    D3D12_VIEWPORT         viewport{};
    D3D12_RECT             scissorRect{};

    ~Impl() {
        if (ownerDevice != nullptr) {
            ownerDevice->freeDsv(dsvHandle);
            ownerDevice->freeSrv(srvHandle);
        }
    }
};

} // namespace agi
