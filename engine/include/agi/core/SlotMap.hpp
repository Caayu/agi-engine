#pragma once

#include "agi/core/Types.hpp"
#include <cassert>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace agi {

// Generational runtime handle (ADR 0003).
//
// Binary layout: 64 bits = {u32 index, u32 generation}. A handle is valid only
// while slot[index].generation == generation. Live generations are odd, free
// or retired generations are even, and 0 means "never valid", so:
//   - the default handle {kInvalidIndex, 0} never resolves;
//   - a handle whose slot was freed (generation bumped to even) never resolves;
//   - a handle whose slot was reused (generation bumped again) never resolves.
// Handles are runtime identities. They are not stable across processes or
// save/load and must not be persisted; persistent ids are a separate concern.
template <typename Tag>
struct Handle {
    static constexpr u32 kInvalidIndex = 0xFFFFFFFFu;

    u32 index{kInvalidIndex};
    u32 generation{0};

    [[nodiscard]] constexpr bool isNull() const noexcept { return generation == 0u; }
    [[nodiscard]] constexpr explicit operator bool() const noexcept { return !isNull(); }
    [[nodiscard]] constexpr u64 bits() const noexcept {
        return (static_cast<u64>(generation) << 32u) | static_cast<u64>(index);
    }
    [[nodiscard]] static constexpr Handle fromBits(u64 bits) noexcept {
        return Handle{static_cast<u32>(bits & 0xFFFFFFFFull), static_cast<u32>(bits >> 32u)};
    }
    friend constexpr bool operator==(const Handle&, const Handle&) noexcept = default;
};

// Dense storage + sparse generational slot table ("sparse set" with an
// intrusive LIFO free list). Single-thread container; no internal locking.
//
// Invariants (checked by validateInvariants()):
//   I1 dense.size() == denseToSlot.size() == live count.
//   I2 for every dense i: slots[denseToSlot[i]].dense == i and that slot's
//      generation is odd (alive).
//   I3 every slot reachable from freeHead has an even generation < kMaxGeneration
//      and appears exactly once; retired slots are never on the free list.
//   I4 slots.size() == live + free + retired.
//
// Complexity: insert/erase/get O(1) (insert amortized), iteration over dense
// storage is contiguous. Erase is swap-and-pop: it moves the last element into
// the hole, so dense order is NOT stable and every T* / T& into the container
// expires on any insert (growth) or erase (move). Keep handles, reacquire.
//
// Memory: dense capacity * (sizeof(T) + 4) + slot capacity * 8 bytes. The
// slot table grows only when no free slot exists, so it is bounded by the
// peak live count plus retired slots; monotonic identities cannot inflate it.
//
// Generation policy: a slot is reused LIFO; each insert/erase pair advances its
// generation by 2. A slot whose live generation reaches kMaxGeneration is
// retired on erase instead of wrapping (no silent ABA). With the default u32
// limit a slot serves 2^31 lifetimes before retirement; tests use a small limit.
template <typename T, typename Tag, u32 kMaxGeneration = 0xFFFFFFFFu>
class SlotMap {
    static_assert((kMaxGeneration & 1u) == 1u, "kMaxGeneration must be an odd (live) generation");
    static_assert(std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T>,
                  "swap-and-pop requires nothrow moves to keep the container consistent");

public:
    using HandleType = Handle<Tag>;
    static constexpr u32 kMaxSlots = HandleType::kInvalidIndex; // index 0xFFFFFFFF is reserved

    SlotMap() = default;

    template <typename... Args>
    HandleType emplace(Args&&... args) {
        // Reserve everything that can throw before mutating any invariant.
        growIfFull(m_dense);
        growIfFull(m_denseToSlot);
        if (m_freeHead == kNoSlot) {
            if (m_slots.size() >= kMaxSlots) {
                throw std::length_error("SlotMap: slot index space exhausted");
            }
            growIfFull(m_slots);
        }
        m_dense.emplace_back(std::forward<Args>(args)...); // may throw: nothing else changed yet

        u32 slotIndex = 0;
        if (m_freeHead != kNoSlot) {
            slotIndex  = m_freeHead;
            m_freeHead = m_slots[slotIndex].dense;
            --m_freeCount;
        } else {
            slotIndex = static_cast<u32>(m_slots.size());
            m_slots.push_back(Slot{kNoSlot, 0u}); // capacity reserved above
        }
        Slot& slot      = m_slots[slotIndex];
        slot.generation = slot.generation + 1u; // even -> odd (alive)
        slot.dense      = static_cast<u32>(m_dense.size() - 1u);
        m_denseToSlot.push_back(slotIndex);     // capacity reserved above
        return HandleType{slotIndex, slot.generation};
    }

    HandleType insert(T value) { return emplace(std::move(value)); }

    // Returns false (and changes nothing) for null, stale or out-of-range handles.
    bool erase(HandleType handle) noexcept {
        if (!contains(handle)) {
            return false;
        }
        Slot& slot      = m_slots[handle.index];
        const u32 hole  = slot.dense;
        const u32 last  = static_cast<u32>(m_dense.size() - 1u);
        if (hole != last) {
            m_dense[hole]       = std::move(m_dense[last]);
            m_denseToSlot[hole] = m_denseToSlot[last];
            m_slots[m_denseToSlot[hole]].dense = hole;
        }
        m_dense.pop_back();
        m_denseToSlot.pop_back();
        releaseSlot(handle.index);
        return true;
    }

    // Invalidates every live handle and keeps capacity.
    void clear() noexcept {
        for (const u32 slotIndex : m_denseToSlot) {
            releaseSlot(slotIndex);
        }
        m_dense.clear();
        m_denseToSlot.clear();
    }

    [[nodiscard]] bool contains(HandleType handle) const noexcept {
        // Odd check rejects forged even generations, including generation 0
        // matching a retired slot, so a handle can never index stale dense data.
        return handle.index < m_slots.size() &&
               (handle.generation & 1u) != 0u &&
               m_slots[handle.index].generation == handle.generation;
    }

    [[nodiscard]] T* get(HandleType handle) noexcept {
        return contains(handle) ? &m_dense[m_slots[handle.index].dense] : nullptr;
    }
    [[nodiscard]] const T* get(HandleType handle) const noexcept {
        return contains(handle) ? &m_dense[m_slots[handle.index].dense] : nullptr;
    }

    // Dense index of a live handle, or kNoSlot.
    [[nodiscard]] u32 denseIndexOf(HandleType handle) const noexcept {
        return contains(handle) ? m_slots[handle.index].dense : kNoSlot;
    }

    // Dense index of the live slot `slotIndex` (unchecked: the caller knows
    // the slot is alive, e.g. it holds its current generation).
    [[nodiscard]] u32 denseIndexOfSlot(u32 slotIndex) const noexcept {
        assert(slotIndex < m_slots.size() && (m_slots[slotIndex].generation & 1u) != 0u);
        return m_slots[slotIndex].dense;
    }

    [[nodiscard]] HandleType handleAt(usize denseIndex) const noexcept {
        assert(denseIndex < m_denseToSlot.size());
        const u32 slotIndex = m_denseToSlot[denseIndex];
        return HandleType{slotIndex, m_slots[slotIndex].generation};
    }

    [[nodiscard]] u32 slotIndexAt(usize denseIndex) const noexcept {
        assert(denseIndex < m_denseToSlot.size());
        return m_denseToSlot[denseIndex];
    }

    [[nodiscard]] std::span<T> dense() noexcept { return {m_dense.data(), m_dense.size()}; }
    [[nodiscard]] std::span<const T> dense() const noexcept { return {m_dense.data(), m_dense.size()}; }
    [[nodiscard]] T& atDense(usize i) noexcept { assert(i < m_dense.size()); return m_dense[i]; }
    [[nodiscard]] const T& atDense(usize i) const noexcept { assert(i < m_dense.size()); return m_dense[i]; }

    [[nodiscard]] usize size() const noexcept { return m_dense.size(); }
    [[nodiscard]] bool empty() const noexcept { return m_dense.empty(); }
    [[nodiscard]] usize slotCount() const noexcept { return m_slots.size(); }
    [[nodiscard]] usize freeSlotCount() const noexcept { return m_freeCount; }
    [[nodiscard]] usize retiredSlotCount() const noexcept { return m_retiredCount; }

    void reserve(usize count) {
        m_dense.reserve(count);
        m_denseToSlot.reserve(count);
        m_slots.reserve(count);
    }

    // Bytes owned by the container's arrays (capacity, not size). Excludes
    // heap memory owned by T itself (e.g. std::string payloads).
    [[nodiscard]] usize capacityBytes() const noexcept {
        return m_dense.capacity() * sizeof(T) + m_denseToSlot.capacity() * sizeof(u32) +
               m_slots.capacity() * sizeof(Slot);
    }

    [[nodiscard]] bool validateInvariants() const {
        if (m_dense.size() != m_denseToSlot.size()) return false;                         // I1
        for (usize i = 0; i < m_dense.size(); ++i) {                                      // I2
            const u32 s = m_denseToSlot[i];
            if (s >= m_slots.size() || m_slots[s].dense != i || (m_slots[s].generation & 1u) == 0u) return false;
        }
        std::vector<u8> seen(m_slots.size(), 0u);
        usize freeWalk = 0;
        for (u32 s = m_freeHead; s != kNoSlot; s = m_slots[s].dense) {                    // I3
            if (s >= m_slots.size() || seen[s] || (m_slots[s].generation & 1u) != 0u) return false;
            seen[s] = 1u;
            if (++freeWalk > m_slots.size()) return false;
        }
        usize retired = 0;
        for (usize s = 0; s < m_slots.size(); ++s) {
            if ((m_slots[s].generation & 1u) == 0u && !seen[s]) ++retired;
        }
        return freeWalk == m_freeCount && retired == m_retiredCount &&
               m_slots.size() == m_dense.size() + m_freeCount + m_retiredCount;         // I4
    }

    static constexpr u32 kNoSlot = 0xFFFFFFFFu;

private:
    struct Slot {
        u32 dense;      // live: dense index; free: next free slot (LIFO link)
        u32 generation; // odd = live, even = free/retired, 0 = never issued or wrapped
    };

    template <typename V>
    static void growIfFull(V& v) {
        if (v.size() == v.capacity()) {
            v.reserve(v.empty() ? 16u : v.capacity() * 2u); // geometric, documented growth
        }
    }

    void releaseSlot(u32 slotIndex) noexcept {
        Slot& slot = m_slots[slotIndex];
        const bool exhausted = slot.generation == kMaxGeneration;
        slot.generation = slot.generation + 1u; // odd -> even; kMaxGeneration 0xFFFFFFFF wraps to 0 (still even)
        if (exhausted) {
            slot.dense = kNoSlot;
            ++m_retiredCount;
            return;
        }
        slot.dense = m_freeHead;
        m_freeHead = slotIndex;
        ++m_freeCount;
    }

    std::vector<T>    m_dense;
    std::vector<u32>  m_denseToSlot;
    std::vector<Slot> m_slots;
    u32               m_freeHead{kNoSlot};
    usize             m_freeCount{0};
    usize             m_retiredCount{0};
};

} // namespace agi
