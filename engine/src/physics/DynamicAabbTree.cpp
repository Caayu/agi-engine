#include "agi/physics/DynamicAabbTree.hpp"
#include <cassert>
#include <cstdlib>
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
