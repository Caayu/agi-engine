#include "agi/physics/DynamicAabbTree.hpp"
#include <cassert>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace agi {

void DynamicAabbTree::growTo(usize newSize) {
    if (newSize <= m_nodes.size()) {
        return;
    }
    if (newSize >= static_cast<usize>(kNullNode)) { // index 0xFFFFFFFF is reserved
        throw std::length_error("DynamicAabbTree: node index space exhausted");
    }
    const usize oldSize = m_nodes.size();
    m_nodes.resize(newSize); // may throw: nothing else changed yet
    // Prepend the new range to the free list.
    for (usize i = oldSize; i < newSize; ++i) {
        m_nodes[i]        = Node{};
        m_nodes[i].parent = (i + 1u < newSize) ? static_cast<u32>(i + 1u) : m_freeList;
    }
    m_freeList = static_cast<u32>(oldSize);
}

u32 DynamicAabbTree::allocateNode() {
    if (m_freeList == kNullNode) {
        growTo(m_nodes.empty() ? 16u : m_nodes.size() * 2u); // geometric growth
    }
    const u32 id = m_freeList;
    Node& n      = m_nodes[id];
    m_freeList   = n.parent;
    n            = Node{};
    n.height     = 0;
    ++m_nodeCount;
    return id;
}

void DynamicAabbTree::freeNode(u32 id) noexcept {
    Node& n    = m_nodes[id];
    n          = Node{};
    n.parent   = m_freeList;
    n.height   = -1;
    m_freeList = id;
    --m_nodeCount;
}

void DynamicAabbTree::reserve(u32 proxyCount) {
    growTo(2u * static_cast<usize>(proxyCount));
}

u32 DynamicAabbTree::createProxy(const AABB& aabb, u32 userData) {
    // Allocate both nodes this insertion can need before linking anything, so
    // a throwing growth leaves the tree unchanged.
    const u32 leaf = allocateNode();
    if (m_root != kNullNode && m_freeList == kNullNode) {
        try {
            const u32 spare = allocateNode();
            freeNode(spare);
        } catch (...) {
            freeNode(leaf);
            throw;
        }
    }
    Node& n    = m_nodes[leaf];
    n.aabb     = aabb;
    n.userData = userData;
    n.height   = 0;
    insertLeaf(leaf);
    ++m_proxyCount;
    return leaf;
}

void DynamicAabbTree::destroyProxy(u32 proxyId) noexcept {
    assert(proxyId < m_nodes.size() && m_nodes[proxyId].isLeaf() && m_nodes[proxyId].height == 0);
    removeLeaf(proxyId);
    freeNode(proxyId);
    --m_proxyCount;
}

void DynamicAabbTree::moveProxy(u32 proxyId, const AABB& aabb) noexcept {
    assert(proxyId < m_nodes.size() && m_nodes[proxyId].isLeaf());
    removeLeaf(proxyId);          // releases the old parent (if any) to the free list
    m_nodes[proxyId].aabb = aabb;
    insertLeaf(proxyId);          // takes it back: no growth
}

void DynamicAabbTree::clear() noexcept {
    m_root       = kNullNode;
    m_nodeCount  = 0;
    m_proxyCount = 0;
    m_freeList   = m_nodes.empty() ? kNullNode : 0u;
    for (usize i = 0; i < m_nodes.size(); ++i) {
        m_nodes[i]        = Node{};
        m_nodes[i].parent = (i + 1u < m_nodes.size()) ? static_cast<u32>(i + 1u) : kNullNode;
    }
}

void DynamicAabbTree::refitFrom(u32 id) noexcept {
    while (id != kNullNode) {
        id = balance(id);
        Node& n        = m_nodes[id];
        const Node& c1 = m_nodes[n.child1];
        const Node& c2 = m_nodes[n.child2];
        n.height       = 1 + std::max(c1.height, c2.height);
        n.aabb         = merge(c1.aabb, c2.aabb);
        id             = n.parent;
    }
}

void DynamicAabbTree::insertLeaf(u32 leaf) noexcept {
    if (m_root == kNullNode) {
        m_root                 = leaf;
        m_nodes[leaf].parent   = kNullNode;
        return;
    }

    // Descend towards the sibling that minimizes the added surface area:
    // creating a parent at `index` costs area(index U leaf); every ancestor
    // of the new parent grows by its inherited cost.
    const AABB leafBox = m_nodes[leaf].aabb;
    u32 index          = m_root;
    while (!m_nodes[index].isLeaf()) {
        const Node& n            = m_nodes[index];
        const f32 area           = halfArea(n.aabb);
        const f32 combinedArea   = halfArea(merge(n.aabb, leafBox));
        const f32 cost           = 2.0f * combinedArea;
        const f32 inheritance    = 2.0f * (combinedArea - area);

        auto descendCost = [&](u32 child) noexcept {
            const Node& c   = m_nodes[child];
            const f32 joint = halfArea(merge(c.aabb, leafBox));
            return (c.isLeaf() ? joint : joint - halfArea(c.aabb)) + inheritance;
        };
        const f32 cost1 = descendCost(n.child1);
        const f32 cost2 = descendCost(n.child2);
        if (cost < cost1 && cost < cost2) {
            break;
        }
        index = (cost1 < cost2) ? n.child1 : n.child2;
    }

    const u32 sibling   = index;
    const u32 oldParent = m_nodes[sibling].parent;
    // The caller guarantees a free node (createProxy reserves it; a move
    // releases one in removeLeaf), so this never reallocates.
    assert(m_freeList != kNullNode);
    const u32 newParent = m_freeList;
    m_freeList          = m_nodes[newParent].parent;
    ++m_nodeCount;

    Node& p   = m_nodes[newParent];
    p         = Node{};
    p.parent  = oldParent;
    p.aabb    = merge(leafBox, m_nodes[sibling].aabb);
    p.height  = m_nodes[sibling].height + 1;
    p.child1  = sibling;
    p.child2  = leaf;
    m_nodes[sibling].parent = newParent;
    m_nodes[leaf].parent    = newParent;

    if (oldParent == kNullNode) {
        m_root = newParent;
    } else if (m_nodes[oldParent].child1 == sibling) {
        m_nodes[oldParent].child1 = newParent;
    } else {
        m_nodes[oldParent].child2 = newParent;
    }

    refitFrom(m_nodes[leaf].parent);
}

void DynamicAabbTree::removeLeaf(u32 leaf) noexcept {
    if (leaf == m_root) {
        m_root = kNullNode;
        return;
    }
    const u32 parent      = m_nodes[leaf].parent;
    const u32 grandParent = m_nodes[parent].parent;
    const u32 sibling     = (m_nodes[parent].child1 == leaf) ? m_nodes[parent].child2 : m_nodes[parent].child1;

    if (grandParent == kNullNode) {
        m_root                   = sibling;
        m_nodes[sibling].parent  = kNullNode;
        freeNode(parent);
    } else {
        if (m_nodes[grandParent].child1 == parent) {
            m_nodes[grandParent].child1 = sibling;
        } else {
            m_nodes[grandParent].child2 = sibling;
        }
        m_nodes[sibling].parent = grandParent;
        freeNode(parent);
        refitFrom(grandParent);
    }
    m_nodes[leaf].parent = kNullNode;
}

// Rotates the taller grandchild up when the children of `iA` differ in height
// by more than one; returns the node now at A's position.
u32 DynamicAabbTree::balance(u32 iA) noexcept {
    Node& A = m_nodes[iA];
    if (A.isLeaf() || A.height < 2) {
        return iA;
    }
    const u32 iB = A.child1;
    const u32 iC = A.child2;
    Node& B      = m_nodes[iB];
    Node& C      = m_nodes[iC];
    const i32 bal = C.height - B.height;

    auto rotateUp = [&](u32 iTall, Node& tall, u32 iShort, bool tallIsChild2) -> u32 {
        // tall becomes the parent of A; one of tall's children moves to A.
        const u32 iF = tall.child1;
        const u32 iG = tall.child2;
        Node& F = m_nodes[iF];
        Node& G = m_nodes[iG];

        tall.child1 = iA;
        tall.parent = A.parent;
        A.parent    = iTall;
        if (tall.parent != kNullNode) {
            Node& up = m_nodes[tall.parent];
            if (up.child1 == iA) {
                up.child1 = iTall;
            } else {
                up.child2 = iTall;
            }
        } else {
            m_root = iTall;
        }

        const Node& S = m_nodes[iShort];
        // Keep the taller of F/G under `tall`, hand the other to A.
        const bool keepF = F.height > G.height;
        const u32 iKeep  = keepF ? iF : iG;
        const u32 iGive  = keepF ? iG : iF;
        Node& give       = m_nodes[iGive];
        tall.child2      = iKeep;
        if (tallIsChild2) {
            A.child2 = iGive;
        } else {
            A.child1 = iGive;
        }
        give.parent = iA;
        A.aabb      = merge(S.aabb, give.aabb);
        A.height    = 1 + std::max(S.height, give.height);
        tall.aabb   = merge(A.aabb, m_nodes[iKeep].aabb);
        tall.height = 1 + std::max(A.height, m_nodes[iKeep].height);
        return iTall;
    };

    if (bal > 1) {
        return rotateUp(iC, C, iB, true);
    }
    if (bal < -1) {
        return rotateUp(iB, B, iC, false);
    }
    return iA;
}

void DynamicAabbTree::rebuild() {
    if (m_proxyCount < 3u) {
        return;
    }
    // Collect leaves (bounds and centroid copied once, so the build streams a
    // compact array), release every internal node to the free list. The build
    // takes back exactly proxyCount - 1 internal nodes: no growth.
    m_buildScratch.clear();
    m_buildScratch.reserve(m_proxyCount);
    for (u32 i = 0; i < static_cast<u32>(m_nodes.size()); ++i) {
        const Node& n = m_nodes[i];
        if (n.height < 0) {
            continue;
        }
        if (!n.isLeaf()) {
            freeNode(i);
            continue;
        }
        BuildItem item{};
        item.box = n.aabb;
        item.id  = i;
        const f32 lo[3] = {n.aabb.min.x, n.aabb.min.y, n.aabb.min.z};
        const f32 hi[3] = {n.aabb.max.x, n.aabb.max.y, n.aabb.max.z};
        for (int a = 0; a < 3; ++a) {
            const f32 c = 0.5f * lo[a] + 0.5f * hi[a]; // no overflow for huge finite boxes
            item.c[a]   = std::isfinite(c) ? c : 0.0f;
        }
        m_buildScratch.push_back(item);
    }
    assert(m_buildScratch.size() == m_proxyCount);
    m_root = buildRange(m_buildScratch.data(), static_cast<u32>(m_buildScratch.size()), 0u);
    m_nodes[m_root].parent = kNullNode;
}

// Top-down binned SAH over leaf centroids; falls back to a median split on
// the widest centroid axis when the bins cannot separate the range or the
// recursion gets deep (bounded depth: ~log2(N) after the fallback).
u32 DynamicAabbTree::buildRange(BuildItem* items, u32 count, u32 depth) noexcept {
    if (count == 1u) {
        return items[0].id;
    }
    f32 cMin[3] = {items[0].c[0], items[0].c[1], items[0].c[2]};
    f32 cMax[3] = {cMin[0], cMin[1], cMin[2]};
    for (u32 i = 1; i < count; ++i) {
        for (int a = 0; a < 3; ++a) {
            cMin[a] = std::min(cMin[a], items[i].c[a]);
            cMax[a] = std::max(cMax[a], items[i].c[a]);
        }
    }
    int widest = 0;
    for (int a = 1; a < 3; ++a) {
        if (cMax[a] - cMin[a] > cMax[widest] - cMin[widest]) widest = a;
    }

    u32 split = 0;
    if (count > 4u && depth < 40u && cMax[widest] > cMin[widest]) {
        constexpr int kBins = 12;
        f32 bestCost = std::numeric_limits<f32>::infinity();
        int bestAxis = -1;
        int bestBin  = 0;
        // Bin along the widest centroid axis only (a third of the cost of all
        // three; the widest axis is where a spatial split pays off).
        {
            const int a = widest;
            const f32 extent = cMax[a] - cMin[a];
            const f32 scale  = static_cast<f32>(kBins) / extent;
            // Bin bounds kept as plain float arrays: no 24-byte aggregate is
            // stored and reloaded per item.
            constexpr f32 kInf = std::numeric_limits<f32>::infinity();
            f32 bMin[3][kBins], bMax[3][kBins];
            for (int k = 0; k < kBins; ++k) {
                bMin[0][k] = bMin[1][k] = bMin[2][k] = kInf;
                bMax[0][k] = bMax[1][k] = bMax[2][k] = -kInf;
            }
            u32 binCount[kBins] = {};
            for (u32 i = 0; i < count; ++i) {
                const int b = std::min(kBins - 1, static_cast<int>((items[i].c[a] - cMin[a]) * scale));
                const AABB& box = items[i].box;
                bMin[0][b] = std::min(bMin[0][b], box.min.x); bMax[0][b] = std::max(bMax[0][b], box.max.x);
                bMin[1][b] = std::min(bMin[1][b], box.min.y); bMax[1][b] = std::max(bMax[1][b], box.max.y);
                bMin[2][b] = std::min(bMin[2][b], box.min.z); bMax[2][b] = std::max(bMax[2][b], box.max.z);
                ++binCount[b];
            }
            AABB binBox[kBins];
            for (int k = 0; k < kBins; ++k) {
                binBox[k] = {{bMin[0][k], bMin[1][k], bMin[2][k]}, {bMax[0][k], bMax[1][k], bMax[2][k]}};
            }
            // Sweep: cost(split after bin k) = A(left) * nLeft + A(right) * nRight.
            f32 rightArea[kBins];
            u32 rightCount[kBins];
            AABB acc{};
            u32 n = 0;
            for (int k = kBins - 1; k > 0; --k) {
                if (binCount[k] != 0u) {
                    acc = n == 0u ? binBox[k] : merge(acc, binBox[k]);
                    n += binCount[k];
                }
                rightArea[k]  = n == 0u ? 0.0f : halfArea(acc);
                rightCount[k] = n;
            }
            n = 0;
            for (int k = 0; k < kBins - 1; ++k) {
                if (binCount[k] != 0u) {
                    acc = n == 0u ? binBox[k] : merge(acc, binBox[k]);
                    n += binCount[k];
                }
                if (n == 0u || rightCount[k + 1] == 0u) continue;
                const f32 cost = halfArea(acc) * static_cast<f32>(n) + rightArea[k + 1] * static_cast<f32>(rightCount[k + 1]);
                if (cost < bestCost) {
                    bestCost = cost;
                    bestAxis = a;
                    bestBin  = k;
                }
            }
        }
        if (bestAxis >= 0) {
            const f32 scale = static_cast<f32>(kBins) / (cMax[bestAxis] - cMin[bestAxis]);
            const f32 lo    = cMin[bestAxis];
            BuildItem* mid  = std::partition(items, items + count, [&](const BuildItem& it) noexcept {
                return std::min(kBins - 1, static_cast<int>((it.c[bestAxis] - lo) * scale)) <= bestBin;
            });
            split = static_cast<u32>(mid - items);
        }
    }
    if (split == 0u || split == count) {
        split = count / 2u;
        std::nth_element(items, items + split, items + count, [&](const BuildItem& l, const BuildItem& r) noexcept {
            return l.c[widest] < r.c[widest];
        });
    }

    const u32 left  = buildRange(items, split, depth + 1u);
    const u32 right = buildRange(items + split, count - split, depth + 1u);
    assert(m_freeList != kNullNode);
    const u32 id = m_freeList;
    m_freeList   = m_nodes[id].parent;
    ++m_nodeCount;
    Node& n  = m_nodes[id];
    n        = Node{};
    n.child1 = left;
    n.child2 = right;
    n.aabb   = merge(m_nodes[left].aabb, m_nodes[right].aabb);
    n.height = 1 + std::max(m_nodes[left].height, m_nodes[right].height);
    m_nodes[left].parent  = id;
    m_nodes[right].parent = id;
    return id;
}

f32 DynamicAabbTree::areaRatio() const noexcept {
    if (m_root == kNullNode) {
        return 0.0f;
    }
    const f32 rootArea = halfArea(m_nodes[m_root].aabb);
    if (!(rootArea > 0.0f)) {
        return 0.0f;
    }
    f64 total = 0.0;
    for (const Node& n : m_nodes) {
        if (n.height >= 0) {
            total += static_cast<f64>(halfArea(n.aabb));
        }
    }
    return static_cast<f32>(total / static_cast<f64>(rootArea));
}

i32 DynamicAabbTree::maxBalance() const noexcept {
    i32 worst = 0;
    for (const Node& n : m_nodes) {
        if (n.height > 0) {
            worst = std::max(worst, std::abs(m_nodes[n.child2].height - m_nodes[n.child1].height));
        }
    }
    return worst;
}

bool DynamicAabbTree::validate() const {
    // Free list: every entry is free and appears once.
    std::vector<u8> state(m_nodes.size(), 0u); // 1 = free, 2 = reached from root
    usize freeCount = 0;
    for (u32 f = m_freeList; f != kNullNode; f = m_nodes[f].parent) {
        if (f >= m_nodes.size() || state[f] != 0u || m_nodes[f].height != -1) return false;
        state[f] = 1u;
        if (++freeCount > m_nodes.size()) return false;
    }
    if (m_root == kNullNode) {
        return m_nodeCount == 0u && m_proxyCount == 0u && freeCount == m_nodes.size();
    }
    if (m_nodes[m_root].parent != kNullNode) return false;

    usize reached = 0;
    usize leaves  = 0;
    std::vector<u32> stack{m_root};
    while (!stack.empty()) {
        const u32 id = stack.back();
        stack.pop_back();
        if (id >= m_nodes.size() || state[id] != 0u) return false;
        state[id] = 2u;
        ++reached;
        const Node& n = m_nodes[id];
        if (n.isLeaf()) {
            if (n.child2 != kNullNode || n.height != 0) return false;
            ++leaves;
            continue;
        }
        if (n.child2 == kNullNode) return false;
        const Node& c1 = m_nodes[n.child1];
        const Node& c2 = m_nodes[n.child2];
        if (c1.parent != id || c2.parent != id) return false;
        if (n.height != 1 + std::max(c1.height, c2.height)) return false;
        const AABB u = merge(c1.aabb, c2.aabb);
        if (!(u.min.x == n.aabb.min.x && u.min.y == n.aabb.min.y && u.min.z == n.aabb.min.z &&
              u.max.x == n.aabb.max.x && u.max.y == n.aabb.max.y && u.max.z == n.aabb.max.z)) {
            return false;
        }
        stack.push_back(n.child1);
        stack.push_back(n.child2);
    }
    return reached == m_nodeCount && leaves == m_proxyCount && reached + freeCount == m_nodes.size() &&
           (m_proxyCount == 0u || m_nodeCount == 2u * m_proxyCount - 1u);
}

} // namespace agi
