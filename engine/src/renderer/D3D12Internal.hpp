#pragma once

#include "agi/core/Log.hpp"
#include "agi/core/Profiler.hpp"
#include "agi/core/Types.hpp"
#include "agi/renderer/GraphicsDevice.hpp"
#include "agi/renderer/Shader.hpp"
#include "agi/renderer/ShadowMap.hpp"
#include "agi/renderer/SkinnedMesh.hpp"
#include "agi/renderer/Texture2D.hpp"

#include <Windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

namespace agi {

using Microsoft::WRL::ComPtr;

inline constexpr u32   kFrameCount             = 2;
inline constexpr u32   kMaxRtvDescriptors      = 8;
inline constexpr u32   kMaxDsvDescriptors      = 8;
inline constexpr u32   kMaxSrvDescriptors      = 1024; // v0.7: textured NPCs and props (was 256)
inline constexpr usize kDefaultFrameArenaBytes = 512u * 1024u; // 512 KB initial page per frame-in-flight
inline constexpr u64   kPendingOpenFrameFence  = std::numeric_limits<u64>::max();
inline constexpr u32   kQueriesPerGpuPass      = 2u;
inline constexpr u32   kQueriesPerFrameSlot    = static_cast<u32>(kGpuPassCount) * kQueriesPerGpuPass;
inline constexpr u32   kTotalTimestampQueries  = kFrameCount * kQueriesPerFrameSlot;

[[nodiscard]] constexpr bool isPowerOfTwo(usize value) noexcept {
    return value != 0 && (value & (value - 1u)) == 0;
}

[[nodiscard]] constexpr usize alignUp(usize value, usize alignment) noexcept {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

[[nodiscard]] constexpr usize alignDown(usize value, usize alignment) noexcept {
    return value & ~(alignment - 1u);
}

[[nodiscard]] constexpr bool alignUpChecked(usize value, usize alignment, usize& outAligned) noexcept {
    if (!isPowerOfTwo(alignment)) {
        return false;
    }
    const usize mask = alignment - 1u;
    if (value > std::numeric_limits<usize>::max() - mask) {
        return false;
    }
    outAligned = (value + mask) & ~mask;
    return true;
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

    [[nodiscard]] constexpr bool isValid() const noexcept { return index != UINT32_MAX; }
};

struct FrameUploadArena {
    struct Page {
        ComPtr<ID3D12Resource>    buffer;
        u8*                       mappedPtr{nullptr};
        D3D12_GPU_VIRTUAL_ADDRESS gpuBase{0};
        usize                     capacity{0};
        usize                     offset{0};
    };

    ID3D12Device*     ownerDevice{nullptr};
    std::vector<Page> pages;
    usize             activePageIndex{0};
    usize             basePageCapacity{kDefaultFrameArenaBytes};
    usize             maxTotalCapacity{64u * 1024u * 1024u};
    usize             totalCapacityBytes{0};
    usize             frameUsedBytes{0};
    usize             peakUsedBytes{0};
    u32               frameAllocationCount{0};
    u32               frameOverflowCount{0};
    u64               totalOverflowCount{0};
    bool              allowGrowth{true};
    bool              loggedOverflowThisFrame{false};

    [[nodiscard]] bool appendPage(usize requestedBytes) {
        if (ownerDevice == nullptr || requestedBytes == 0) {
            return false;
        }
        usize pageCap = 0;
        if (!alignUpChecked(requestedBytes, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, pageCap)) {
            return false;
        }

        Page page{};
        page.capacity = pageCap;
        page.offset   = 0;

        const D3D12_HEAP_PROPERTIES heapProps = makeHeapProps(D3D12_HEAP_TYPE_UPLOAD);
        const D3D12_RESOURCE_DESC bufDesc     = makeBufferDesc(page.capacity);

        HRESULT hr = ownerDevice->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &bufDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ,
            nullptr,
            IID_PPV_ARGS(page.buffer.ReleaseAndGetAddressOf())
        );
        if (FAILED(hr)) {
            return false;
        }

        const D3D12_RANGE readRange{0, 0}; // CPU never reads from upload buffer
        void* rawPtr = nullptr;
        hr = page.buffer->Map(0, &readRange, &rawPtr);
        if (FAILED(hr) || rawPtr == nullptr) {
            return false;
        }

        page.mappedPtr = static_cast<u8*>(rawPtr);
        page.gpuBase   = page.buffer->GetGPUVirtualAddress();

        totalCapacityBytes += page.capacity;
        pages.push_back(std::move(page));
        return true;
    }

    [[nodiscard]] bool create(
        ID3D12Device* device,
        usize initialSizeBytes = kDefaultFrameArenaBytes,
        usize maxSizeBytes = 64u * 1024u * 1024u,
        bool canGrow = true) {

        destroy();
        if (device == nullptr) {
            return false;
        }

        ownerDevice = device;
        allowGrowth = canGrow;

        const usize clampedInitial = std::max<usize>(
            initialSizeBytes, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        if (!alignUpChecked(clampedInitial, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, basePageCapacity)) {
            return false;
        }

        if (canGrow) {
            usize alignedMax = basePageCapacity;
            if (!alignUpChecked(std::max(maxSizeBytes, basePageCapacity),
                                D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT,
                                alignedMax)) {
                alignedMax = basePageCapacity;
            }
            maxTotalCapacity = std::max(alignedMax, basePageCapacity);
        } else {
            maxTotalCapacity = basePageCapacity;
        }

        return appendPage(basePageCapacity);
    }

    void destroy() {
        for (Page& page : pages) {
            if (page.buffer && page.mappedPtr != nullptr) {
                page.buffer->Unmap(0, nullptr);
                page.mappedPtr = nullptr;
            }
            page.buffer.Reset();
            page.gpuBase  = 0;
            page.capacity = 0;
            page.offset   = 0;
        }
        pages.clear();
        ownerDevice             = nullptr;
        activePageIndex         = 0;
        totalCapacityBytes      = 0;
        frameUsedBytes          = 0;
        peakUsedBytes           = 0;
        frameAllocationCount    = 0;
        frameOverflowCount      = 0;
        totalOverflowCount      = 0;
        loggedOverflowThisFrame = false;
    }

    void reset() noexcept {
        for (Page& page : pages) {
            page.offset = 0;
        }
        activePageIndex         = 0;
        frameUsedBytes          = 0;
        frameAllocationCount    = 0;
        frameOverflowCount      = 0;
        loggedOverflowThisFrame = false;
    }

    [[nodiscard]] FrameUploadAllocation allocate(
        usize sizeBytes,
        usize alignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT) noexcept {

        if (sizeBytes == 0 || pages.empty() || !isPowerOfTwo(alignment)) {
            return {};
        }

        usize paddedSize = 0;
        if (!alignUpChecked(sizeBytes, alignment, paddedSize)) {
            return recordOverflow(sizeBytes);
        }

        // 1. Fast path: suballocate from active page
        {
            Page& current = pages[activePageIndex];
            usize alignedOffset = 0;
            if (alignUpChecked(current.offset, alignment, alignedOffset) &&
                alignedOffset <= current.capacity &&
                paddedSize <= (current.capacity - alignedOffset)) {
                const usize newOffset = alignedOffset + paddedSize;
                frameUsedBytes += (newOffset - current.offset);
                current.offset  = newOffset;
                peakUsedBytes   = std::max(peakUsedBytes, frameUsedBytes);
                ++frameAllocationCount;
                return FrameUploadAllocation{
                    .cpuPtr       = current.mappedPtr + alignedOffset,
                    .gpuAddress   = current.gpuBase + static_cast<u64>(alignedOffset),
                    .sizeBytes    = sizeBytes,
                    .alignedBytes = paddedSize
                };
            }
        }

        // 2. Reuse any subsequent pre-existing page allocated in an earlier heavy frame
        for (usize nextIdx = activePageIndex + 1u; nextIdx < pages.size(); ++nextIdx) {
            Page& candidate = pages[nextIdx];
            usize alignedOffset = 0;
            if (alignUpChecked(candidate.offset, alignment, alignedOffset) &&
                alignedOffset <= candidate.capacity &&
                paddedSize <= (candidate.capacity - alignedOffset)) {
                activePageIndex = nextIdx;
                const usize newOffset = alignedOffset + paddedSize;
                frameUsedBytes  += (newOffset - candidate.offset);
                candidate.offset = newOffset;
                peakUsedBytes    = std::max(peakUsedBytes, frameUsedBytes);
                ++frameAllocationCount;
                return FrameUploadAllocation{
                    .cpuPtr       = candidate.mappedPtr + alignedOffset,
                    .gpuAddress   = candidate.gpuBase + static_cast<u64>(alignedOffset),
                    .sizeBytes    = sizeBytes,
                    .alignedBytes = paddedSize
                };
            }
        }

        // 3. Grow by chaining a new upload page if permitted and within budget.
        // Existing pages stay untouched and mapped so all GPU virtual addresses already
        // bound in the open command list remain 100% valid until fence completion.
        if (allowGrowth && ownerDevice != nullptr && totalCapacityBytes < maxTotalCapacity) {
            const usize remainingBudget = alignDown(
                maxTotalCapacity - totalCapacityBytes,
                D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT
            );
            usize minPageBytes = 0;
            if (alignUpChecked(paddedSize, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, minPageBytes) &&
                minPageBytes <= remainingBudget) {
                usize growthTarget = std::max({basePageCapacity, minPageBytes, totalCapacityBytes});
                usize alignedGrowth = minPageBytes;
                if (alignUpChecked(growthTarget, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, alignedGrowth)) {
                    growthTarget = std::min(alignedGrowth, remainingBudget);
                } else {
                    growthTarget = remainingBudget;
                }
                growthTarget = std::max(growthTarget, minPageBytes);

                if (appendPage(growthTarget)) {
                    activePageIndex = pages.size() - 1u;
                    Page& fresh     = pages[activePageIndex];
                    fresh.offset    = paddedSize;
                    frameUsedBytes += paddedSize;
                    peakUsedBytes   = std::max(peakUsedBytes, frameUsedBytes);
                    ++frameAllocationCount;
                    return FrameUploadAllocation{
                        .cpuPtr       = fresh.mappedPtr,
                        .gpuAddress   = fresh.gpuBase,
                        .sizeBytes    = sizeBytes,
                        .alignedBytes = paddedSize
                    };
                }
            }
        }

        return recordOverflow(paddedSize);
    }

    template <typename T>
    [[nodiscard]] FrameUploadAllocation allocateConstant(const T& data) noexcept {
        static_assert(sizeof(T) % 16 == 0, "HLSL cbuffer struct must be 16-byte aligned.");
        FrameUploadAllocation alloc = allocate(
            sizeof(T), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
        if (alloc.isValid()) {
            std::memcpy(alloc.cpuPtr, &data, sizeof(T));
        }
        return alloc;
    }

    [[nodiscard]] UploadArenaStats stats() const noexcept {
        return UploadArenaStats{
            .capacityBytes      = totalCapacityBytes,
            .usedBytes          = frameUsedBytes,
            .peakUsedBytes      = peakUsedBytes,
            .pageCount          = static_cast<u32>(pages.size()),
            .allocationCount    = frameAllocationCount,
            .overflowCount      = frameOverflowCount,
            .totalOverflowCount = totalOverflowCount
        };
    }

private:
    [[nodiscard]] FrameUploadAllocation recordOverflow(usize attemptedBytes) noexcept {
        ++frameOverflowCount;
        ++totalOverflowCount;
        if (!loggedOverflowThisFrame) {
            loggedOverflowThisFrame = true;
            AGI_LOG_ERROR(
                "FrameUploadArena overflow: failed to allocate {} bytes (used {} / {} bytes, max {} bytes).",
                attemptedBytes,
                frameUsedBytes,
                totalCapacityBytes,
                maxTotalCapacity
            );
        }
        return {};
    }
};

enum class GpuResourceKind : u8 {
    None    = 0,
    Buffer  = 1,
    Texture = 2
};

struct GpuResourceFootprint {
    GpuResourceKind kind{GpuResourceKind::None};
    u64             logicalBytes{0};
    u64             placedBytes{0};
};

struct DeferredGpuResource {
    u64                  retireFenceValue{0};
    ComPtr<IUnknown>     gpuObject;
    DescriptorHandle     srvHandle{};
    DescriptorHandle     dsvHandle{};
    GpuResourceFootprint footprint{};
};

struct GpuQuerySlotState {
    bool                             submitted{false};
    u64                              frameNumber{0};
    u32                              allocatedQueries{0};
    std::array<u32, kGpuPassCount>   passQueryOffsets{};
    std::array<u64, kGpuPassCount>   cpuStartTicks{};
    std::array<u64, kGpuPassCount>   cpuElapsedTicks{};

    void resetForRecording(u64 newFrameNumber) noexcept {
        submitted        = false;
        frameNumber      = newFrameNumber;
        allocatedQueries = 0;
        passQueryOffsets.fill(UINT32_MAX);
        cpuStartTicks.fill(0);
        cpuElapsedTicks.fill(0);
    }
};

struct GraphicsDevice::Impl {
    // Unique per Impl instance (never reused): wrappers compare it on hot paths instead
    // of weak_ptr::lock(), which costs two atomic RMW per draw. Equal generation means
    // this exact Impl, which the GraphicsDevice keeps alive.
    static u64 nextGeneration() noexcept {
        static std::atomic<u64> counter{0};
        return counter.fetch_add(1, std::memory_order_relaxed) + 1;
    }
    const u64 generation{nextGeneration()};
    mutable GraphicsBackendState state{GraphicsBackendState::Uninitialized};
    mutable GraphicsFailure failure{};
    mutable GraphicsFault injectedFault{GraphicsFault::None};
    bool faultInjectionEnabled{false};
    bool debugLayerActive{false};
    bool gpuValidationActive{false};
    // Terminal quarantine only if teardown cannot establish completion/removal.
    std::shared_ptr<Impl> quarantine;
    ComPtr<ID3D12InfoQueue> infoQueue;
    static constexpr usize kCompletedProfileCapacity = 256;
    mutable std::array<GpuFrameProfile, kCompletedProfileCapacity> completedProfiles{};
    mutable usize completedProfileCount{0};
    mutable u64 droppedProfiles{0};

    bool ready() const noexcept { return state == GraphicsBackendState::Ready; }
    bool fail(GraphicsFault op, HRESULT hr) const {
        if (state != GraphicsBackendState::Failed) {
            failure = {op, static_cast<i32>(hr)};
            state = GraphicsBackendState::Failed;
            AGI_LOG_ERROR("D3D12 backend stopped: operation={} HRESULT=0x{:08X}",
                          static_cast<u32>(op), static_cast<u32>(hr));
        }
        return false;
    }
    bool inject(GraphicsFault op) const noexcept {
        if (faultInjectionEnabled && injectedFault == op) {
            injectedFault = GraphicsFault::None;
            return true;
        }
        return false;
    }
    template<class Fn> bool checked(GraphicsFault op, Fn&& fn) const {
        const HRESULT hr = inject(op) ? E_FAIL : fn();
        return SUCCEEDED(hr) || fail(op, hr);
    }
    bool completedValue(u64& value) const {
        if (!ready() || !fence) return false;
        value = inject(GraphicsFault::CompletedValue) ? UINT64_MAX : fence->GetCompletedValue();
        if (value == UINT64_MAX) return fail(GraphicsFault::CompletedValue, DXGI_ERROR_DEVICE_REMOVED);
        return true;
    }
    bool signal(u64& value) {
        if (!ready() || nextFenceValue == UINT64_MAX) return fail(GraphicsFault::Signal, E_FAIL);
        value = nextFenceValue;
        if (!checked(GraphicsFault::Signal, [&] { return commandQueue->Signal(fence.Get(), value); })) return false;
        ++nextFenceValue;
        lastSignaledFenceValue = value;
        return true;
    }
    bool waitForFence(u64 target) {
        u64 completed = 0;
        if (!completedValue(completed)) return false;
        const bool forceWait = injectedFault == GraphicsFault::SetEvent || injectedFault == GraphicsFault::Wait;
        if (completed < target || forceWait) {
            if (!checked(GraphicsFault::SetEvent, [&] { return fence->SetEventOnCompletion(target, fenceEvent); })) return false;
            const DWORD result = inject(GraphicsFault::Wait) ? WAIT_FAILED : WaitForSingleObject(fenceEvent, 5000);
            if (result != WAIT_OBJECT_0) return fail(GraphicsFault::Wait,
                result == WAIT_TIMEOUT ? HRESULT_FROM_WIN32(ERROR_TIMEOUT) : E_FAIL);
            if (!completedValue(completed)) return false;
            if (completed < target) return fail(GraphicsFault::Wait, E_FAIL);
        }
        return true;
    }
    // Terminal cleanup only; never restores Ready or acknowledges normal reuse.
    bool drainForTeardown() {
        if (inject(GraphicsFault::TeardownWait)) return false;
        if (!device || FAILED(device->GetDeviceRemovedReason())) return true;
        if (!commandQueue || !fence || !fenceEvent) return lastSignaledFenceValue == 0;
        if (nextFenceValue == UINT64_MAX) return false;
        const u64 target = nextFenceValue++;
        if (FAILED(commandQueue->Signal(fence.Get(), target))) return FAILED(device->GetDeviceRemovedReason());
        u64 completed = fence->GetCompletedValue();
        if (completed == UINT64_MAX) return true; // removal: teardown, never normal recycling
        if (completed < target) {
            if (FAILED(fence->SetEventOnCompletion(target, fenceEvent))) return FAILED(device->GetDeviceRemovedReason());
            if (WaitForSingleObject(fenceEvent, 5000) != WAIT_OBJECT_0) return FAILED(device->GetDeviceRemovedReason());
            completed = fence->GetCompletedValue();
        }
        return completed == UINT64_MAX || completed >= target;
    }
    ~Impl() {
        for (auto& arena : uploadArenas) arena.destroy();
        if (fenceEvent) CloseHandle(fenceEvent);
    }

    ComPtr<IDXGIFactory4>                     dxgiFactory;
    ComPtr<IDXGIAdapter1>                     adapter;
    ComPtr<ID3D12Device>                      device;
    ComPtr<ID3D12CommandQueue>                commandQueue;
    ComPtr<IDXGISwapChain3>                   swapChain;

    // Frame command recording & synchronization
    std::array<ComPtr<ID3D12CommandAllocator>, kFrameCount> commandAllocators{};
    std::array<FrameUploadArena, kFrameCount>               uploadArenas{};
    std::array<u64, kFrameCount>                            frameFenceValues{};
    ComPtr<ID3D12GraphicsCommandList>                       commandList;

    // Asynchronous D3D12 GPU timestamp query ring (zero global waits)
    ComPtr<ID3D12QueryHeap>                    timestampQueryHeap;
    ComPtr<ID3D12Resource>                     timestampReadbackBuffer;
    u64                                        gpuTimestampFrequencyHz{0};
    u64                                        timestampReadbackPlacedBytes{0};
    bool                                       gpuProfilingActive{false};
    u64                                        submittedFrameCounter{0};
    mutable std::array<GpuQuerySlotState, kFrameCount> gpuQuerySlots{};
    mutable GpuFrameProfile                    lastCompletedGpuProfile{};

    // Dedicated synchronous upload command list for asset initialization/readback
    ComPtr<ID3D12CommandAllocator>            uploadAllocator;
    ComPtr<ID3D12GraphicsCommandList>         uploadCommandList;

    ComPtr<ID3D12Fence>                       fence;
    HANDLE                                    fenceEvent{nullptr};
    u64                                       nextFenceValue{1};
    u64                                       lastSignaledFenceValue{0};
    u32                                       frameIndex{0};
    u32                                       lastRenderedFrameIndex{0};
    bool                                      isFrameOpen{false};

    // Input-assembler state already recorded on the open frame command list.
    // ID3D12GraphicsCommandList::Reset() clears all bindings, so beginFrame()
    // clears this too; a zero buffer address never equals a live view. Every
    // IASet* call on the frame command list must go through
    // bindTriangleGeometry() or this mirror goes stale.
    struct FrameGeometryBindings {
        D3D12_VERTEX_BUFFER_VIEW vertexBuffer{};
        D3D12_INDEX_BUFFER_VIEW  indexBuffer{};
        bool                     triangleList{false};
        u32                      geometryBinds{0}; // vertex+index buffer bindings actually sent this frame
    };
    FrameGeometryBindings                     frameGeometry{};
    bool                                      allowTearing{false};
    UINT                                      swapChainFlags{0};

    // Fence-guarded deferred retirement queue (prevents freeing GPU resources/descriptors in flight)
    std::vector<DeferredGpuResource>          deferredDeletions;

    // Descriptor heaps
    ComPtr<ID3D12DescriptorHeap>              rtvHeap;
    ComPtr<ID3D12DescriptorHeap>              dsvHeap;
    ComPtr<ID3D12DescriptorHeap>              srvHeap;
    u32                                       rtvDescriptorSize{0};
    u32                                       dsvDescriptorSize{0};
    u32                                       srvDescriptorSize{0};

    u32                                       nextSrvSlot{0};
    std::vector<u32>                          freeSrvSlots;
    u32                                       srvPeakUsed{0};
    u32                                       nextDsvSlot{1}; // Slot 0 reserved for main depth buffer
    std::vector<u32>                          freeDsvSlots;
    u32                                       dsvPeakUsed{1};

    // Adapter static memory properties & live resource tracking
    u64                                       dedicatedVideoMemoryBytes{0};
    u64                                       sharedSystemMemoryBytes{0};
    u64                                       internalRenderTargetLogicalBytes{0};
    u64                                       internalRenderTargetPlacedBytes{0};
    u64                                       internalDepthLogicalBytes{0};
    u64                                       internalDepthPlacedBytes{0};
    u32                                       userBufferCount{0};
    u64                                       userBufferLogicalBytes{0};
    u64                                       userBufferPlacedBytes{0};
    u32                                       userTextureCount{0};
    u64                                       userTextureLogicalBytes{0};
    u64                                       userTexturePlacedBytes{0};
    u64                                       pendingDeferredPlacedBytes{0};

    // Render targets & depth buffer
    std::array<ComPtr<ID3D12Resource>, kFrameCount>      renderTargets{};
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, kFrameCount> rtvHandles{};
    u32                                                  bufferCount{kFrameCount};

    ComPtr<ID3D12Resource>                    depthStencilBuffer;
    D3D12_CPU_DESCRIPTOR_HANDLE               mainDsvHandle{};

    D3D12_VIEWPORT                            mainViewport{};
    D3D12_RECT                                mainScissorRect{};
    HWND                                      hwnd{nullptr};

    [[nodiscard]] DescriptorHandle allocateSrv() {
        if (!ready()) return {};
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

        const u32 currentSrvUsed = nextSrvSlot - static_cast<u32>(freeSrvSlots.size());
        srvPeakUsed = std::max(srvPeakUsed, currentSrvUsed);

        DescriptorHandle handle{};
        handle.index   = slot;
        handle.cpu     = srvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.cpu.ptr += static_cast<SIZE_T>(slot) * srvDescriptorSize;
        handle.gpu     = srvHeap->GetGPUDescriptorHandleForHeapStart();
        handle.gpu.ptr += static_cast<UINT64>(slot) * srvDescriptorSize;
        return handle;
    }

    void freeSrvImmediate(DescriptorHandle& handle) noexcept {
        if (handle.isValid()) {
            freeSrvSlots.push_back(handle.index);
            handle = DescriptorHandle{};
        }
    }

    [[nodiscard]] DescriptorHandle allocateDsv() {
        if (!ready()) return {};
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

        const u32 currentDsvUsed = nextDsvSlot - static_cast<u32>(freeDsvSlots.size());
        dsvPeakUsed = std::max(dsvPeakUsed, currentDsvUsed);

        DescriptorHandle handle{};
        handle.index   = slot;
        handle.cpu     = dsvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.cpu.ptr += static_cast<SIZE_T>(slot) * dsvDescriptorSize;
        return handle;
    }

    void freeDsvImmediate(DescriptorHandle& handle) noexcept {
        if (handle.isValid()) {
            freeDsvSlots.push_back(handle.index);
            handle = DescriptorHandle{};
        }
    }

    void registerResource(const GpuResourceFootprint& fp) noexcept {
        if (fp.kind == GpuResourceKind::Buffer) {
            ++userBufferCount;
            userBufferLogicalBytes += fp.logicalBytes;
            userBufferPlacedBytes  += fp.placedBytes;
        } else if (fp.kind == GpuResourceKind::Texture) {
            ++userTextureCount;
            userTextureLogicalBytes += fp.logicalBytes;
            userTexturePlacedBytes  += fp.placedBytes;
        }
    }

    void unregisterResource(const GpuResourceFootprint& fp) noexcept {
        if (fp.kind == GpuResourceKind::Buffer) {
            if (userBufferCount > 0) --userBufferCount;
            userBufferLogicalBytes = (userBufferLogicalBytes >= fp.logicalBytes)
                ? (userBufferLogicalBytes - fp.logicalBytes) : 0u;
            userBufferPlacedBytes = (userBufferPlacedBytes >= fp.placedBytes)
                ? (userBufferPlacedBytes - fp.placedBytes) : 0u;
        } else if (fp.kind == GpuResourceKind::Texture) {
            if (userTextureCount > 0) --userTextureCount;
            userTextureLogicalBytes = (userTextureLogicalBytes >= fp.logicalBytes)
                ? (userTextureLogicalBytes - fp.logicalBytes) : 0u;
            userTexturePlacedBytes = (userTexturePlacedBytes >= fp.placedBytes)
                ? (userTexturePlacedBytes - fp.placedBytes) : 0u;
        }
    }

    void deferRelease(
        ComPtr<IUnknown> gpuObject,
        DescriptorHandle& srvHandle,
        DescriptorHandle& dsvHandle,
        GpuResourceFootprint footprint = {}) {

        unregisterResource(footprint);

        if (!gpuObject && !srvHandle.isValid() && !dsvHandle.isValid()) {
            return;
        }

        // If device has already shut down (after waiting GPU idle), drop immediately
        if (!device || state == GraphicsBackendState::Stopped) {
            srvHandle = DescriptorHandle{};
            dsvHandle = DescriptorHandle{};
            gpuObject.Reset();
            return;
        }

        u64 completed = 0;
        if (completedValue(completed) && !isFrameOpen && lastSignaledFenceValue <= completed) {
            freeSrvImmediate(srvHandle);
            freeDsvImmediate(dsvHandle);
            gpuObject.Reset();
            return;
        }

        DeferredGpuResource entry{};
        entry.retireFenceValue = (!ready() || isFrameOpen) ? kPendingOpenFrameFence : lastSignaledFenceValue;
        entry.gpuObject        = std::move(gpuObject);
        entry.srvHandle        = srvHandle;
        entry.dsvHandle        = dsvHandle;
        entry.footprint        = footprint;

        pendingDeferredPlacedBytes += footprint.placedBytes;
        srvHandle = DescriptorHandle{};
        dsvHandle = DescriptorHandle{};
        deferredDeletions.push_back(std::move(entry));
    }

    void deferObject(ComPtr<IUnknown> gpuObject, GpuResourceFootprint footprint = {}) {
        if (!gpuObject) {
            unregisterResource(footprint);
            return;
        }
        DescriptorHandle noSrv{};
        DescriptorHandle noDsv{};
        deferRelease(std::move(gpuObject), noSrv, noDsv, footprint);
    }

    void finalizeOpenFrameRetirements(u64 submittedFenceValue) noexcept {
        for (DeferredGpuResource& entry : deferredDeletions) {
            if (entry.retireFenceValue == kPendingOpenFrameFence) {
                entry.retireFenceValue = submittedFenceValue;
            }
        }
    }

    void reclaimCompletedResources(bool forceAll = false) {
        if (deferredDeletions.empty()) {
            return;
        }

        u64 completed = 0;
        if (!forceAll && !completedValue(completed)) return;
        usize writeIdx = 0;
        for (usize readIdx = 0; readIdx < deferredDeletions.size(); ++readIdx) {
            DeferredGpuResource& entry = deferredDeletions[readIdx];
            const bool ready = forceAll ||
                (entry.retireFenceValue != kPendingOpenFrameFence && entry.retireFenceValue <= completed);
            if (ready) {
                pendingDeferredPlacedBytes = (pendingDeferredPlacedBytes >= entry.footprint.placedBytes)
                    ? (pendingDeferredPlacedBytes - entry.footprint.placedBytes) : 0u;
                if (device) {
                    freeSrvImmediate(entry.srvHandle);
                    freeDsvImmediate(entry.dsvHandle);
                } else {
                    entry.srvHandle = DescriptorHandle{};
                    entry.dsvHandle = DescriptorHandle{};
                }
                entry.gpuObject.Reset();
            } else {
                if (writeIdx != readIdx) {
                    deferredDeletions[writeIdx] = std::move(entry);
                }
                ++writeIdx;
            }
        }
        deferredDeletions.resize(writeIdx);
    }

    // Binds topology and buffers for an indexed triangle-list draw, skipping
    // whatever the open command list already has. Views are compared by value
    // (address, size, stride/format), not by owner pointer, so a mesh that is
    // re-uploaded or replaced at the same heap address can never alias.
    void bindTriangleGeometry(const D3D12_VERTEX_BUFFER_VIEW& vb, const D3D12_INDEX_BUFFER_VIEW& ib) noexcept {
        FrameGeometryBindings& bound = frameGeometry;
        if (!bound.triangleList) {
            commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            bound.triangleList = true;
        }
        const bool sameVb = bound.vertexBuffer.BufferLocation == vb.BufferLocation &&
                            bound.vertexBuffer.SizeInBytes == vb.SizeInBytes &&
                            bound.vertexBuffer.StrideInBytes == vb.StrideInBytes;
        const bool sameIb = bound.indexBuffer.BufferLocation == ib.BufferLocation &&
                            bound.indexBuffer.SizeInBytes == ib.SizeInBytes &&
                            bound.indexBuffer.Format == ib.Format;
        if (sameVb && sameIb) {
            return;
        }
        if (!sameVb) {
            commandList->IASetVertexBuffers(0, 1, &vb);
            bound.vertexBuffer = vb;
        }
        if (!sameIb) {
            commandList->IASetIndexBuffer(&ib);
            bound.indexBuffer = ib;
        }
        ++bound.geometryBinds;
    }

    void bindMainRenderTargets() const {
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHandles[frameIndex];
        commandList->OMSetRenderTargets(1, &rtv, FALSE, &mainDsvHandle);
        commandList->RSSetViewports(1, &mainViewport);
        commandList->RSSetScissorRects(1, &mainScissorRect);
    }

    void beginGpuPass(GpuPassId pass) noexcept {
#if AGI_ENABLE_PROFILING
        if (!gpuProfilingActive || !isFrameOpen || !timestampQueryHeap) {
            return;
        }
        const auto pIdx = static_cast<usize>(pass);
        if (pIdx >= kGpuPassCount) {
            return;
        }
        GpuQuerySlotState& slot = gpuQuerySlots[frameIndex];
        if (slot.passQueryOffsets[pIdx] != UINT32_MAX ||
            slot.allocatedQueries + 2u > kQueriesPerFrameSlot) {
            return;
        }

        const u32 localOffset       = slot.allocatedQueries;
        slot.allocatedQueries      += 2u;
        slot.passQueryOffsets[pIdx] = localOffset;
        slot.cpuStartTicks[pIdx]    = CpuProfiler::readTicks();

        const UINT heapQueryIdx = frameIndex * kQueriesPerFrameSlot + localOffset;
        commandList->EndQuery(timestampQueryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, heapQueryIdx);
#else
        (void)pass;
#endif
    }

    void endGpuPass(GpuPassId pass) noexcept {
#if AGI_ENABLE_PROFILING
        if (!gpuProfilingActive || !isFrameOpen || !timestampQueryHeap) {
            return;
        }
        const auto pIdx = static_cast<usize>(pass);
        if (pIdx >= kGpuPassCount) {
            return;
        }
        GpuQuerySlotState& slot = gpuQuerySlots[frameIndex];
        const u32 localOffset   = slot.passQueryOffsets[pIdx];
        if (localOffset == UINT32_MAX) {
            return;
        }

        const u64 nowTicks          = CpuProfiler::readTicks();
        slot.cpuElapsedTicks[pIdx]  = (nowTicks >= slot.cpuStartTicks[pIdx])
            ? (nowTicks - slot.cpuStartTicks[pIdx]) : 0u;

        const UINT heapQueryIdx = frameIndex * kQueriesPerFrameSlot + localOffset + 1u;
        commandList->EndQuery(timestampQueryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, heapQueryIdx);
#else
        (void)pass;
#endif
    }

    void resolveActiveFrameGpuQueries() noexcept {
#if AGI_ENABLE_PROFILING
        if (!gpuProfilingActive || !isFrameOpen || !timestampQueryHeap || !timestampReadbackBuffer) {
            return;
        }
        const GpuQuerySlotState& slot = gpuQuerySlots[frameIndex];
        if (slot.allocatedQueries == 0u) {
            return;
        }
        const UINT slotBaseQuery    = frameIndex * kQueriesPerFrameSlot;
        const UINT64 dstByteOffset  = static_cast<UINT64>(slotBaseQuery) * sizeof(u64);
        commandList->ResolveQueryData(
            timestampQueryHeap.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP,
            slotBaseQuery,
            slot.allocatedQueries,
            timestampReadbackBuffer.Get(),
            dstByteOffset
        );
#endif
    }

    void harvestCompletedGpuSlot(u32 slotIdx) const noexcept {
#if AGI_ENABLE_PROFILING
        if (!gpuProfilingActive || !timestampReadbackBuffer || gpuTimestampFrequencyHz == 0u) {
            return;
        }
        GpuQuerySlotState& slot = gpuQuerySlots[slotIdx];
        if (!slot.submitted || slot.allocatedQueries == 0u) {
            slot.submitted = false;
            return;
        }

        const usize slotBaseQuery = static_cast<usize>(slotIdx) * kQueriesPerFrameSlot;
        const SIZE_T byteOffset   = slotBaseQuery * sizeof(u64);
        const SIZE_T byteLength   = static_cast<SIZE_T>(slot.allocatedQueries) * sizeof(u64);
        const D3D12_RANGE readRange{byteOffset, byteOffset + byteLength};

        void* mappedPtr = nullptr;
        if (FAILED(timestampReadbackBuffer->Map(0, &readRange, &mappedPtr)) || mappedPtr == nullptr) {
            slot.submitted = false;
            return;
        }

        const auto* slotTimestamps = reinterpret_cast<const u64*>(
            static_cast<const u8*>(mappedPtr) + byteOffset);

        GpuFrameProfile profile{};
        profile.valid                 = true;
        profile.completedFrameNumber  = slot.frameNumber;
        profile.timestampFrequencyHz  = gpuTimestampFrequencyHz;
        profile.readbackLatencyFrames = (submittedFrameCounter >= slot.frameNumber)
            ? static_cast<u32>(submittedFrameCounter - slot.frameNumber)
            : 0u;

        const f64 invFreqToUs = 1000000.0 / static_cast<f64>(gpuTimestampFrequencyHz);
        for (usize p = 0; p < kGpuPassCount; ++p) {
            GpuPassTiming& dst = profile.passes[p];
            dst.pass           = static_cast<GpuPassId>(p);

            const u32 localOffset = slot.passQueryOffsets[p];
            if (localOffset != UINT32_MAX && (localOffset + 1u) < slot.allocatedQueries) {
                const u64 t0 = slotTimestamps[localOffset];
                const u64 t1 = slotTimestamps[localOffset + 1u];
                dst.active        = true;
                dst.gpuDurationUs = (t1 >= t0) ? (static_cast<f64>(t1 - t0) * invFreqToUs) : 0.0;
                dst.cpuRecordUs   = CpuProfiler::ticksToMicroseconds(slot.cpuElapsedTicks[p]);
            }
        }

        const D3D12_RANGE emptyWriteRange{0, 0};
        timestampReadbackBuffer->Unmap(0, &emptyWriteRange);

        slot.submitted = false;
        if (completedProfileCount < kCompletedProfileCapacity) completedProfiles[completedProfileCount++] = profile;
        else ++droppedProfiles;
        if (!lastCompletedGpuProfile.valid ||
            profile.completedFrameNumber >= lastCompletedGpuProfile.completedFrameNumber) {
            lastCompletedGpuProfile = profile;
        }
#else
        (void)slotIdx;
#endif
    }

    // Non-blocking harvest of any frame slot whose fence has ALREADY completed on the GPU.
    // Never calls SetEventOnCompletion or WaitForSingleObject.
    void pollReadyGpuQueriesNonBlocking() const noexcept {
#if AGI_ENABLE_PROFILING
        if (!gpuProfilingActive || !fence) {
            return;
        }
        u64 completedFence = 0;
        if (!completedValue(completedFence)) return;

        // Harvest older frame numbers first so lastCompletedGpuProfile ends at the newest completed frame
        std::array<u32, kFrameCount> order{};
        for (u32 i = 0; i < kFrameCount; ++i) {
            order[i] = i;
        }
        std::sort(order.begin(), order.end(), [&](u32 a, u32 b) {
            return gpuQuerySlots[a].frameNumber < gpuQuerySlots[b].frameNumber;
        });

        for (u32 s : order) {
            if (gpuQuerySlots[s].submitted &&
                frameFenceValues[s] > 0u &&
                frameFenceValues[s] <= completedFence) {
                harvestCompletedGpuSlot(s);
            }
        }
#endif
    }

    bool waitForGpuIdle() {
        AGI_PROFILE_SCOPE(ProfileZoneId::FenceWait);
        u64 target = 0;
        if (!ready() || !signal(target) || !waitForFence(target)) return false;
        pollReadyGpuQueriesNonBlocking();
        if (!isFrameOpen) reclaimCompletedResources(false);
        return ready();
    }
    [[nodiscard]] bool executeUpload(const std::function<void(ID3D12GraphicsCommandList*)>& recordFn) {
        if (!ready()) return false;
        if (!checked(GraphicsFault::UploadAllocatorReset, [&] { return uploadAllocator->Reset(); }) ||
            !checked(GraphicsFault::UploadListReset, [&] { return uploadCommandList->Reset(uploadAllocator.Get(), nullptr); })) return false;
        recordFn(uploadCommandList.Get());
        if (!checked(GraphicsFault::UploadListClose, [&] { return uploadCommandList->Close(); })) return false;
        ID3D12CommandList* lists[] = {uploadCommandList.Get()};
        commandQueue->ExecuteCommandLists(1, lists);
        return waitForGpuIdle();
    }

};

struct Texture2D::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    ComPtr<ID3D12Resource>              resource;
    DescriptorHandle                    srvHandle{};
    GpuResourceFootprint                footprint{};

    void releaseToDevice() {
        if (auto dev = ownerDevice.lock()) {
            DescriptorHandle noDsv{};
            ComPtr<IUnknown> unknownRes;
            if (resource) {
                resource.As(&unknownRes);
                resource.Reset();
            }
            dev->deferRelease(std::move(unknownRes), srvHandle, noDsv, footprint);
        } else {
            srvHandle = DescriptorHandle{};
            resource.Reset();
        }
        footprint = {};
    }

    ~Impl() {
        releaseToDevice();
    }
};

struct Shader::Impl {
    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    ComPtr<ID3DBlob> csBlob;
};

struct ShadowMap::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    ComPtr<ID3D12Resource>              depthTex;
    DescriptorHandle                    dsvHandle{};
    DescriptorHandle                    srvHandle{};
    GpuResourceFootprint                footprint{};
    D3D12_VIEWPORT                      viewport{};
    D3D12_RECT                          scissorRect{};

    void releaseToDevice() {
        if (auto dev = ownerDevice.lock()) {
            ComPtr<IUnknown> unknownRes;
            if (depthTex) {
                depthTex.As(&unknownRes);
                depthTex.Reset();
            }
            dev->deferRelease(std::move(unknownRes), srvHandle, dsvHandle, footprint);
        } else {
            dsvHandle = DescriptorHandle{};
            srvHandle = DescriptorHandle{};
            depthTex.Reset();
        }
        footprint = {};
    }

    ~Impl() {
        releaseToDevice();
    }
};

// AGI Motion: GPU data of a skinned model (shared) and of one character.
// Buffers retire through the fence-guarded queue like every other resource.
struct GpuBufferRetirer {
    static void retire(const std::weak_ptr<GraphicsDevice::Impl>& owner, ComPtr<ID3D12Resource>& buffer,
                       GpuResourceFootprint& footprint) {
        if (auto dev = owner.lock()) {
            ComPtr<IUnknown> unk;
            if (buffer) buffer.As(&unk);
            buffer.Reset();
            dev->deferObject(std::move(unk), footprint);
        } else {
            buffer.Reset();
        }
        footprint = {};
    }
};

struct SkinnedMesh::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    ComPtr<ID3D12Resource>              bindVertices; // NON_PIXEL_SHADER_RESOURCE, raw
    ComPtr<ID3D12Resource>              influences;   // NON_PIXEL_SHADER_RESOURCE, raw
    ComPtr<ID3D12Resource>              indexBuffer;  // INDEX_BUFFER
    GpuResourceFootprint                bindFootprint{}, influenceFootprint{}, indexFootprint{};
    D3D12_INDEX_BUFFER_VIEW             ibView{};
    void release() {
        GpuBufferRetirer::retire(ownerDevice, bindVertices, bindFootprint);
        GpuBufferRetirer::retire(ownerDevice, influences, influenceFootprint);
        GpuBufferRetirer::retire(ownerDevice, indexBuffer, indexFootprint);
        ibView = {};
    }
    ~Impl() { release(); }
};

struct SkinnedMeshInstance::Impl {
    std::weak_ptr<GraphicsDevice::Impl> ownerDevice;
    u64                                 ownerGeneration{0};
    ComPtr<ID3D12Resource>              output;       // UAV-capable, read as vertex buffer
    GpuResourceFootprint                footprint{};
    D3D12_RESOURCE_STATES               state{D3D12_RESOURCE_STATE_COMMON};
    D3D12_VERTEX_BUFFER_VIEW            vbView{};
    u32                                 vertexCount{0};
    const SkinnedMesh::Impl*            createdFor{nullptr};
    void release() {
        GpuBufferRetirer::retire(ownerDevice, output, footprint);
        vbView = {};
        state = D3D12_RESOURCE_STATE_COMMON;
        createdFor = nullptr;
        vertexCount = 0;
    }
    ~Impl() { release(); }
};

} // namespace agi
