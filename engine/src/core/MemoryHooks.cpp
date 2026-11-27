#include "agi/core/MemoryStats.hpp"

#if AGI_ENABLE_PROFILING

#include <algorithm>
#include <cstdlib>
#include <malloc.h>
#include <new>

namespace {

[[nodiscard]] void* allocUnaligned(std::size_t size) noexcept {
    const std::size_t actualRequest = (size > 0u) ? size : 1u;
    void* ptr = std::malloc(actualRequest);
    if (ptr != nullptr) {
#ifdef _WIN32
        const std::size_t blockBytes = _msize(ptr);
#else
        const std::size_t blockBytes = actualRequest;
#endif
        agi::MemoryTracker::recordAllocation(blockBytes);
    }
    return ptr;
}

void freeUnaligned(void* ptr) noexcept {
    if (ptr == nullptr) {
        return;
    }
#ifdef _WIN32
    const std::size_t blockBytes = _msize(ptr);
#else
    const std::size_t blockBytes = 0u;
#endif
    agi::MemoryTracker::recordDeallocation(blockBytes);
    std::free(ptr);
}

[[nodiscard]] void* allocAligned(std::size_t size, std::align_val_t alignment) noexcept {
    const std::size_t alignBytes    = std::max<std::size_t>(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t actualRequest = (size > 0u) ? size : 1u;
#ifdef _WIN32
    void* ptr = _aligned_malloc(actualRequest, alignBytes);
    if (ptr != nullptr) {
        const std::size_t blockBytes = _aligned_msize(ptr, alignBytes, 0u);
        agi::MemoryTracker::recordAllocation(blockBytes);
    }
    return ptr;
#else
    const std::size_t roundedSize = (actualRequest + alignBytes - 1u) & ~(alignBytes - 1u);
    void* ptr = std::aligned_alloc(alignBytes, roundedSize);
    if (ptr != nullptr) {
        agi::MemoryTracker::recordAllocation(roundedSize);
    }
    return ptr;
#endif
}

void freeAligned(void* ptr, std::align_val_t alignment) noexcept {
    if (ptr == nullptr) {
        return;
    }
#ifdef _WIN32
    const std::size_t alignBytes = std::max<std::size_t>(static_cast<std::size_t>(alignment), sizeof(void*));
    const std::size_t blockBytes = _aligned_msize(ptr, alignBytes, 0u);
    agi::MemoryTracker::recordDeallocation(blockBytes);
    _aligned_free(ptr);
#else
    (void)alignment;
    agi::MemoryTracker::recordDeallocation(0u);
    std::free(ptr);
#endif
}

} // namespace

void* operator new(std::size_t size) {
    if (void* ptr = allocUnaligned(size)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new[](std::size_t size) {
    if (void* ptr = allocUnaligned(size)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    return allocUnaligned(size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    return allocUnaligned(size);
}

void operator delete(void* ptr) noexcept {
    freeUnaligned(ptr);
}

void operator delete[](void* ptr) noexcept {
    freeUnaligned(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    freeUnaligned(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
    freeUnaligned(ptr);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept {
    freeUnaligned(ptr);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept {
    freeUnaligned(ptr);
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    if (void* ptr = allocAligned(size, alignment)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new[](std::size_t size, std::align_val_t alignment) {
    if (void* ptr = allocAligned(size, alignment)) {
        return ptr;
    }
    throw std::bad_alloc{};
}

void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    return allocAligned(size, alignment);
}

void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    return allocAligned(size, alignment);
}

void operator delete(void* ptr, std::align_val_t alignment) noexcept {
    freeAligned(ptr, alignment);
}

void operator delete[](void* ptr, std::align_val_t alignment) noexcept {
    freeAligned(ptr, alignment);
}

void operator delete(void* ptr, std::size_t, std::align_val_t alignment) noexcept {
    freeAligned(ptr, alignment);
}

void operator delete[](void* ptr, std::size_t, std::align_val_t alignment) noexcept {
    freeAligned(ptr, alignment);
}

void operator delete(void* ptr, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    freeAligned(ptr, alignment);
}

void operator delete[](void* ptr, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    freeAligned(ptr, alignment);
}

#endif // AGI_ENABLE_PROFILING
