#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Collider.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <emmintrin.h> // SSE2: baseline of every x64 target
#include <vector>

namespace agi {

// Incremental bounding volume hierarchy over AABBs (v0.4, ADR 0007).
//
// Leaves hold one proxy each (a caller-chosen u32, PhysicsWorld uses the body
// slot index); internal nodes hold the union of their two children. Insertion
// descends by a surface-area cost (the cheapest sibling), removal splices the
// sibling into the grandparent, and every node on the modified path is
// re-balanced by height rotations, so the height stays logarithmic for any
// insertion order. A proxy id is the index of its leaf and stays valid across
// moveProxy() until destroyProxy().
//
// Memory: one 48-byte node per leaf plus one per internal node (2N - 1 for N
// proxies), in one vector; freed nodes go to an intrusive free list. Only
// createProxy() may grow the vector: destroy and move never allocate, and a
// move re-uses the parent node released by its own removal.
//
// Robustness: bounds may contain +/-inf (the unions stay correct supersets);
// NaN bounds must not be inserted (a NaN union would hide valid leaves) and
// the caller is expected to park such proxies. Queries use a fixed stack and
// fall back to recursion if it ever fills, so no leaf is skipped.
// Single-thread container; queries are const and do not mutate state.
class DynamicAabbTree {
public:
    static constexpr u32 kNullNode      = 0xFFFFFFFFu;
    static constexpr u32 kStackCapacity = 128u; // height + 1 entries suffice; AVL height < 64 for 2^32 leaves

    struct Node {
        AABB aabb{};
        u32  parent{kNullNode}; // next free node while on the free list
        u32  child1{kNullNode}; // kNullNode for leaves
        u32  child2{kNullNode};
        u32  userData{0};       // leaves only
        i32  height{-1};        // leaf 0, free -1
        u32  pad{0};

        [[nodiscard]] bool isLeaf() const noexcept { return child1 == kNullNode; }
    };
    static_assert(sizeof(Node) == 48u, "node layout is part of the memory budget");

    DynamicAabbTree() = default;

    // Inserts a leaf with the given (fat) bounds. May allocate.
    u32 createProxy(const AABB& aabb, u32 userData);
    void destroyProxy(u32 proxyId) noexcept;
    // Re-inserts an existing leaf with new bounds. Never allocates.
    void moveProxy(u32 proxyId, const AABB& aabb) noexcept;
    // Removes every proxy and keeps capacity.
    void clear() noexcept;
    // Rebuilds the hierarchy top-down with a binned surface-area heuristic,
    // keeping every proxy id and its bounds. Incremental insertion with height
    // rotations keeps the tree shallow but not spatially tight after bulk
    // loads (sibling subtrees covering most of the world); a rebuild restores
    // query quality. O(N log N); allocates only a reused scratch list.
    void rebuild();
    void reserve(u32 proxyCount);

    [[nodiscard]] const AABB& fatAabb(u32 proxyId) const noexcept { return m_nodes[proxyId].aabb; }
    [[nodiscard]] u32 userData(u32 proxyId) const noexcept { return m_nodes[proxyId].userData; }
    [[nodiscard]] u32 root() const noexcept { return m_root; }
    [[nodiscard]] const Node& node(u32 id) const noexcept { return m_nodes[id]; }
    [[nodiscard]] u32 proxyCount() const noexcept { return m_proxyCount; }
    [[nodiscard]] u32 nodeCount() const noexcept { return m_nodeCount; }
    [[nodiscard]] usize capacityBytes() const noexcept { return m_nodes.capacity() * sizeof(Node); }
    [[nodiscard]] i32 height() const noexcept { return m_root == kNullNode ? 0 : m_nodes[m_root].height; }
    // Sum of node surface areas over the root's (quality metric; lower is better).
    [[nodiscard]] f32 areaRatio() const noexcept;
    // Full structural check: links, heights, unions, free list, balance.
    // O(nodes); for tests and debugging.
    [[nodiscard]] bool validate() const;
    // Largest |height(child1) - height(child2)| over internal nodes.
    [[nodiscard]] i32 maxBalance() const noexcept;

    [[nodiscard]] static bool contains(const AABB& outer, const AABB& inner) noexcept {
        return outer.min.x <= inner.min.x && outer.min.y <= inner.min.y && outer.min.z <= inner.min.z &&
               inner.max.x <= outer.max.x && inner.max.y <= outer.max.y && inner.max.z <= outer.max.z;
    }
    [[nodiscard]] static AABB merge(const AABB& a, const AABB& b) noexcept {
        return {{std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)},
                {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)}};
    }
    // Half surface area (dx*dy + dy*dz + dz*dx): the SAH cost unit.
    [[nodiscard]] static f32 halfArea(const AABB& b) noexcept {
        const f32 dx = b.max.x - b.min.x;
        const f32 dy = b.max.y - b.min.y;
        const f32 dz = b.max.z - b.min.z;
        return dx * dy + dy * dz + dz * dx;
    }

    // Calls fn(userData) for every leaf whose bounds overlap `box` (closed
    // intervals, the AABB::overlaps predicate). fn returns false to stop.
    template <typename Fn>
    void query(const AABB& box, Fn&& fn) const noexcept {
        if (m_root != kNullNode) {
            queryFrom(m_root, box, fn);
        }
    }

    // Segment traversal: visits leaves whose bounds, inflated by `inflate` on
    // every side, are entered by origin + t * dir for t in [0, maxT]. Nearer
    // children are visited first. fn(userData, maxT) returns the new maxT
    // (<= the argument; a hit shortens the segment), or a negative value to stop.
    template <typename Fn>
    void raycast(const math::Vec3& origin, const math::Vec3& dir, f32 maxT,
                 const math::Vec3& inflate, Fn&& fn) const noexcept {
        if (m_root == kNullNode || !(maxT >= 0.0f)) {
            return;
        }
        const RaySetup ray = makeRay(origin, dir, inflate);
        f32 t = 0.0f;
        if (!segmentEnters(m_nodes[m_root].aabb, ray, maxT, t)) {
            return;
        }
        raycastFrom(m_root, ray, maxT, fn);
    }

    // Every pair of distinct leaves of this tree whose bounds overlap, each
    // unordered pair once: fn(userDataA, userDataB). Simultaneous descent of
    // the tree against itself: cost grows with the overlapping node pairs,
    // not with one root-to-leaf query per leaf.
    template <typename Fn>
    void queryPairs(Fn&& fn) const noexcept {
        if (m_root != kNullNode) {
            pairsFrom(*this, m_root, m_root, fn);
        }
    }
    // Every (leaf of this tree, leaf of `other`) pair whose bounds overlap:
    // fn(userDataThis, userDataOther).
    template <typename Fn>
    void queryPairs(const DynamicAabbTree& other, Fn&& fn) const noexcept {
        if (m_root != kNullNode && other.m_root != kNullNode) {
            pairsFrom(other, m_root, other.m_root, fn);
        }
    }

    // Visits every live node: fn(const AABB&, u32 depth, bool leaf, u32 userData).
    template <typename Fn>
    void forEachNode(Fn&& fn) const {
        if (m_root == kNullNode) {
            return;
        }
        struct Item { u32 node; u32 depth; };
        std::vector<Item> stack;
        stack.push_back({m_root, 0u});
        while (!stack.empty()) {
            const Item it = stack.back();
            stack.pop_back();
            const Node& n = m_nodes[it.node];
            fn(n.aabb, it.depth, n.isLeaf(), n.userData);
            if (!n.isLeaf()) {
                stack.push_back({n.child2, it.depth + 1u});
                stack.push_back({n.child1, it.depth + 1u});
            }
        }
    }

private:
    struct RaySetup {
        math::Vec3 origin;
        math::Vec3 dir;
        math::Vec3 invDir;
        math::Vec3 inflate;
        bool       parallel[3];
    };

    [[nodiscard]] static RaySetup makeRay(const math::Vec3& o, const math::Vec3& d, const math::Vec3& e) noexcept {
        RaySetup r{};
        r.origin  = o;
        r.dir     = d;
        r.inflate = e;
        const f32 comps[3] = {d.x, d.y, d.z};
        f32 inv[3]{};
        for (int i = 0; i < 3; ++i) {
            r.parallel[i] = std::fabs(comps[i]) < 1.0e-12f;
            inv[i]        = r.parallel[i] ? 0.0f : 1.0f / comps[i];
        }
        r.invDir = {inv[0], inv[1], inv[2]};
        return r;
    }

    // Slab test of the segment [0, maxT] against the inflated box. outEntry is
    // the entry parameter (0 when the origin is inside).
    [[nodiscard]] static bool segmentEnters(const AABB& b, const RaySetup& r, f32 maxT, f32& outEntry) noexcept {
        const f32 lo[3] = {b.min.x - r.inflate.x, b.min.y - r.inflate.y, b.min.z - r.inflate.z};
        const f32 hi[3] = {b.max.x + r.inflate.x, b.max.y + r.inflate.y, b.max.z + r.inflate.z};
        const f32 o[3]  = {r.origin.x, r.origin.y, r.origin.z};
        const f32 iv[3] = {r.invDir.x, r.invDir.y, r.invDir.z};
        f32 tMin = 0.0f;
        f32 tMax = maxT;
        for (int i = 0; i < 3; ++i) {
            if (r.parallel[i]) {
                if (o[i] < lo[i] || o[i] > hi[i]) {
                    return false;
                }
                continue;
            }
            f32 t1 = (lo[i] - o[i]) * iv[i];
            f32 t2 = (hi[i] - o[i]) * iv[i];
            if (t1 > t2) {
                std::swap(t1, t2);
            }
            // NaN (inf - inf on unbounded boxes) keeps the interval unchanged:
            // a conservative choice, the exact test decides at the leaf.
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax) {
                return false;
            }
        }
        outEntry = tMin;
        return true;
    }

    // AABB::overlaps as two packed compares over the node's 24-byte box
    // (the v0.3 broadphase trick, ADR 0006): one data-dependent branch per
    // node instead of a chain of six. NaN compares false in both forms.
    //   bytes 0..15 = (min.x, min.y, min.z, max.x), bytes 8..23 = (min.z, max.x, max.y, max.z)
    struct PackedQuery {
        __m128 max; // (q.max.x, q.max.y, q.max.z, _)  lanes 0..2
        __m128 min; // (_, q.min.x, q.min.y, q.min.z)  lanes 1..3
    };
    [[nodiscard]] static PackedQuery packQuery(const AABB& q) noexcept {
        return {_mm_setr_ps(q.max.x, q.max.y, q.max.z, 0.0f), _mm_setr_ps(0.0f, q.min.x, q.min.y, q.min.z)};
    }
    [[nodiscard]] static bool overlapsPacked(const Node& n, const PackedQuery& q) noexcept {
        static_assert(offsetof(Node, aabb) == 0u && sizeof(AABB) == 24u, "packed loads read the box as six floats");
        const char* bytes = reinterpret_cast<const char*>(&n);
        __m128 lo, hi;
        std::memcpy(&lo, bytes, sizeof(lo));
        std::memcpy(&hi, bytes + 8u, sizeof(hi));
        const int minLeMax = _mm_movemask_ps(_mm_cmple_ps(lo, q.max)); // bits 0..2: node.min <= q.max
        const int maxGeMin = _mm_movemask_ps(_mm_cmple_ps(q.min, hi)); // bits 1..3: q.min <= node.max
        return (minLeMax & (maxGeMin >> 1) & 7) == 7;
    }

    template <typename Fn>
    bool queryFrom(u32 start, const AABB& box, Fn& fn) const noexcept {
        const PackedQuery q = packQuery(box);
        if (!overlapsPacked(m_nodes[start], q)) {
            return true;
        }
        // Children are tested before being pushed; pushes are branch-free
        // (always store, advance by the test result).
        u32 stack[kStackCapacity];
        u32 size = 0;
        stack[size++] = start;
        while (size > 0) {
            const u32 id  = stack[--size];
            const Node& n = m_nodes[id];
            if (n.isLeaf()) {
                if (!fn(n.userData)) {
                    return false;
                }
                continue;
            }
            const u32 o1 = overlapsPacked(m_nodes[n.child1], q) ? 1u : 0u;
            const u32 o2 = overlapsPacked(m_nodes[n.child2], q) ? 1u : 0u;
            if (size + 2u > kStackCapacity) {
                // Unreachable for a balanced tree; recurse rather than skip.
                if ((o1 && !queryFrom(n.child1, box, fn)) || (o2 && !queryFrom(n.child2, box, fn))) {
                    return false;
                }
                continue;
            }
            stack[size] = n.child2;
            size += o2;
            stack[size] = n.child1;
            size += o1;
        }
        return true;
    }

    // Pair traversal. `b` indexes `other` (== *this for self pairs, where an
    // entry with a == b means "all pairs inside subtree a"). Each step adds
    // at most two entries, so the stack needs ~2 * (heightA + heightB);
    // a full stack recurses instead of dropping work.
    template <typename Fn>
    void pairsFrom(const DynamicAabbTree& other, u32 startA, u32 startB, Fn& fn) const noexcept {
        const bool self = (&other == this);
        struct Entry { u32 a; u32 b; };
        constexpr u32 kPairStack = 2u * kStackCapacity;
        Entry stack[kPairStack];
        u32 size = 0;
        stack[size++] = {startA, startB};
        while (size > 0) {
            const Entry e = stack[--size];
            const Node& na = m_nodes[e.a];
            const Node& nb = other.m_nodes[e.b];
            if (size + 3u > kPairStack) {
                pairsFrom(other, e.a, e.b, fn); // unreachable for balanced trees
                continue;
            }
            if (self && e.a == e.b) {
                if (!na.isLeaf()) {
                    stack[size++] = {na.child1, na.child1};
                    stack[size++] = {na.child2, na.child2};
                    stack[size++] = {na.child1, na.child2};
                }
                continue;
            }
            if (!overlapsPacked(na, packQuery(nb.aabb))) {
                continue;
            }
            const bool leafA = na.isLeaf();
            const bool leafB = nb.isLeaf();
            if (leafA && leafB) {
                fn(na.userData, nb.userData);
            } else if (leafB || (!leafA && na.height >= nb.height)) {
                stack[size++] = {na.child1, e.b};
                stack[size++] = {na.child2, e.b};
            } else {
                stack[size++] = {e.a, nb.child1};
                stack[size++] = {e.a, nb.child2};
            }
        }
    }

    // Returns false when fn asked to stop. maxT shrinks as fn reports hits.
    template <typename Fn>
    bool raycastFrom(u32 start, const RaySetup& ray, f32& maxT, Fn& fn) const noexcept {
        struct Entry { u32 node; f32 t; };
        Entry stack[kStackCapacity];
        u32 size = 0;
        stack[size++] = {start, 0.0f};
        while (size > 0) {
            const Entry e = stack[--size];
            if (e.t > maxT) {
                continue; // a closer hit was found after this entry was pushed
            }
            const Node& n = m_nodes[e.node];
            if (n.isLeaf()) {
                const f32 next = fn(n.userData, maxT);
                if (next < 0.0f) {
                    return false;
                }
                maxT = std::min(maxT, next);
                continue;
            }
            f32 t1 = 0.0f;
            f32 t2 = 0.0f;
            const bool hit1 = segmentEnters(m_nodes[n.child1].aabb, ray, maxT, t1);
            const bool hit2 = segmentEnters(m_nodes[n.child2].aabb, ray, maxT, t2);
            if (size + 2u > kStackCapacity) {
                if (hit1 && !raycastFrom(n.child1, ray, maxT, fn)) return false;
                if (hit2 && !raycastFrom(n.child2, ray, maxT, fn)) return false;
                continue;
            }
            // Push the farther child first so the nearer one is popped next.
            if (hit1 && hit2) {
                if (t1 <= t2) {
                    stack[size++] = {n.child2, t2};
                    stack[size++] = {n.child1, t1};
                } else {
                    stack[size++] = {n.child1, t1};
                    stack[size++] = {n.child2, t2};
                }
            } else if (hit1) {
                stack[size++] = {n.child1, t1};
            } else if (hit2) {
                stack[size++] = {n.child2, t2};
            }
        }
        return true;
    }

    void growTo(usize newSize);
    u32 allocateNode();
    void freeNode(u32 id) noexcept;
    void insertLeaf(u32 leaf) noexcept;
    void removeLeaf(u32 leaf) noexcept;
    u32 balance(u32 a) noexcept;
    void refitFrom(u32 id) noexcept;
    struct BuildItem {
        AABB box;
        f32  c[3];
        u32  id;
    };
    u32 buildRange(BuildItem* items, u32 count, u32 depth) noexcept;

    std::vector<Node> m_nodes;
    std::vector<BuildItem> m_buildScratch; // rebuild(): leaves with centroids
    u32 m_root{kNullNode};
    u32 m_freeList{kNullNode};
    u32 m_nodeCount{0};  // live nodes
    u32 m_proxyCount{0};
};

} // namespace agi
