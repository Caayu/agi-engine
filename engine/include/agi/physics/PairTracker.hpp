#pragma once

#include "agi/core/Types.hpp"
#include <algorithm>
#include <vector>

namespace agi::detail {

// A pair that PairTracker follows: two slot indices packed in `key`, with
// the generations that make a reused slot a different pair.
struct TrackedPair {
    u64 key{0};
    u32 generationA{0}; // of the slot in the high half of the key
    u32 generationB{0}; // of the slot in the low half
    f32 peak{0.0f};     // highest value of a substep of this step
    f32 current{0.0f};  // value confirmed so far in the current substep
    u32 stamp{0};       // substep that last confirmed it
    u8  flags{0};
};

// The set of pairs that are "on" (a body inside a sensor, two bodies in
// contact), kept from step to step, and what changed in a step (v0.6.6).
//
// A step is several substeps. In each one the owner confirms the pairs it
// found on, then says, for every pair it did not confirm, whether that means
// "off" or "not looked at" (a sleeping body is not looked at: it stays where
// it was). At the end of the step every pair yields at most one "began" and
// one "ended", whatever happened in between: a pair that went on and off
// inside one step began and ended; one that flickered off and on again did
// neither.
//
// Pairs are kept sorted by key; a pair found for the first time waits in a
// short unsorted list until the substep ends. Nothing allocates once the
// capacities have settled.
class PairTracker {
public:
    static constexpr u8 kWas     = 1u; // on when the step began
    static constexpr u8 kTouched = 2u; // confirmed in some substep of this step
    static constexpr u8 kPresent = 4u; // on as of the last substep

    void clear() noexcept {
        m_pairs.clear();
        m_added.clear();
        m_stamp = 1u;
    }
    [[nodiscard]] bool empty() const noexcept { return m_pairs.empty() && m_added.empty(); }
    [[nodiscard]] const std::vector<TrackedPair>& pairs() const noexcept { return m_pairs; }

    void beginStep() noexcept {
        for (TrackedPair& p : m_pairs) {
            p.peak = 0.0f;
        }
    }

    void confirm(u64 key, u32 generationA, u32 generationB, f32 value = 0.0f) {
        TrackedPair* pair = find(key);
        if (pair == nullptr) {
            for (TrackedPair& p : m_added) {
                if (p.key == key) {
                    pair = &p;
                    break;
                }
            }
        }
        if (pair == nullptr) {
            TrackedPair fresh{};
            fresh.key         = key;
            fresh.generationA = generationA;
            fresh.generationB = generationB;
            m_added.push_back(fresh);
            pair = &m_added.back();
        }
        pair->current = (pair->stamp == m_stamp) ? pair->current + value : value;
        pair->stamp   = m_stamp;
        pair->flags  |= kTouched | kPresent;
    }

    // keep(pair): for a pair that was on and was not confirmed in this
    // substep, whether it stays on (nobody looked) or goes off.
    template <typename Keep>
    void endSubstep(Keep&& keep) {
        for (TrackedPair& p : m_pairs) {
            if (p.stamp == m_stamp) {
                p.peak = std::max(p.peak, p.current);
            } else if ((p.flags & kPresent) != 0u && !keep(p)) {
                p.flags &= static_cast<u8>(~kPresent);
            }
        }
        // Each new pair goes to its place. Few pairs begin in a substep, and
        // std::inplace_merge would take a temporary buffer from the heap
        // every time (measured: 26 allocations in 20 s of bouncing balls).
        for (TrackedPair& p : m_added) {
            p.peak = p.current;
            m_pairs.insert(m_pairs.begin() + static_cast<std::ptrdiff_t>(lowerBound(p.key)), p);
        }
        m_added.clear();
        ++m_stamp;
    }

    // Takes out, at once, the pairs match(pair) is true for (a body or a
    // sensor was removed) and hands each to removed(pair): the owner reports
    // them as ended. Only between steps.
    template <typename Match, typename Removed>
    void remove(Match&& match, Removed&& removed) {
        usize kept = 0;
        for (usize i = 0; i < m_pairs.size(); ++i) {
            TrackedPair& p = m_pairs[i];
            if (match(p)) {
                removed(static_cast<const TrackedPair&>(p));
            } else {
                if (kept != i) {
                    m_pairs[kept] = p;
                }
                ++kept;
            }
        }
        m_pairs.resize(kept);
    }

    // emit(pair, began, ended): once per pair that began, ended or both in
    // this step, in key order. Pairs that are off are forgotten.
    template <typename Emit>
    void endStep(Emit&& emit) {
        usize kept = 0;
        for (usize i = 0; i < m_pairs.size(); ++i) {
            TrackedPair& p     = m_pairs[i];
            const bool present = (p.flags & kPresent) != 0u;
            const bool began   = (p.flags & kWas) == 0u && (p.flags & kTouched) != 0u;
            const bool ended   = !present;
            if (began || ended) {
                emit(p, began, ended);
            }
            if (present) {
                p.flags = kPresent | kWas;
                if (kept != i) {
                    m_pairs[kept] = p;
                }
                ++kept;
            }
        }
        m_pairs.resize(kept);
    }

    // First pair whose key is >= key (pairs of one high-half slot are contiguous).
    [[nodiscard]] usize lowerBound(u64 key) const noexcept {
        return static_cast<usize>(std::lower_bound(m_pairs.begin(), m_pairs.end(), key,
                                                   [](const TrackedPair& p, u64 k) noexcept { return p.key < k; }) - m_pairs.begin());
    }
    [[nodiscard]] const TrackedPair* find(u64 key) const noexcept {
        const usize i = lowerBound(key);
        return (i < m_pairs.size() && m_pairs[i].key == key) ? &m_pairs[i] : nullptr;
    }
    [[nodiscard]] usize capacityBytes() const noexcept {
        return (m_pairs.capacity() + m_added.capacity()) * sizeof(TrackedPair);
    }

private:
    [[nodiscard]] TrackedPair* find(u64 key) noexcept {
        const usize i = lowerBound(key);
        return (i < m_pairs.size() && m_pairs[i].key == key) ? &m_pairs[i] : nullptr;
    }

    std::vector<TrackedPair> m_pairs;   // sorted by key
    std::vector<TrackedPair> m_added;   // found in the current substep
    u32                      m_stamp{1};
};

} // namespace agi::detail
