// v0.4 Scalable Physics tests: dynamic AABB tree, tree broadphase against the
// quadratic oracle, and spatial queries against brute-force references built
// from the same per-body predicates (SpatialQuery / Narrowphase).
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

namespace {

using namespace agi;

int g_failures = 0;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kNaN = std::numeric_limits<f32>::quiet_NaN();
constexpr f32 kInf = std::numeric_limits<f32>::infinity();

bool sameBits(f32 a, f32 b) { return std::memcmp(&a, &b, sizeof(f32)) == 0; }
bool sameVec(const math::Vec3& a, const math::Vec3& b) { return sameBits(a.x, b.x) && sameBits(a.y, b.y) && sameBits(a.z, b.z); }

AABB randomBox(std::mt19937_64& rng, f32 span, f32 maxSize) {
    std::uniform_real_distribution<f32> pos(-span, span);
    std::uniform_real_distribution<f32> size(0.01f, maxSize);
    const math::Vec3 c{pos(rng), pos(rng) * 0.3f, pos(rng)};
    const math::Vec3 h{size(rng), size(rng), size(rng)};
    return {c - h, c + h};
}

// ---------------------------------------------------------------------------
// DynamicAabbTree
// ---------------------------------------------------------------------------
void testTreeRandomOperations() {
    DynamicAabbTree tree;
    AGI_EXPECT(tree.validate() && tree.height() == 0);
    std::mt19937_64 rng(0xA61E0401ULL);
    struct Live { u32 proxy; AABB box; u32 user; };
    std::vector<Live> live;
    u32 nextUser = 0;
    bool queriesMatch = true;
    i32 worstBalance = 0;
    for (int op = 0; op < 20000; ++op) {
        const u32 kind = static_cast<u32>(rng() % 10u);
        if (kind < 5u || live.size() < 8u) {
            const AABB b = randomBox(rng, 200.0f, 3.0f);
            live.push_back({tree.createProxy(b, nextUser), b, nextUser});
            ++nextUser;
        } else if (kind < 8u) {
            Live& l = live[rng() % live.size()];
            l.box   = randomBox(rng, 200.0f, 3.0f);
            tree.moveProxy(l.proxy, l.box);
        } else {
            const usize i = rng() % live.size();
            tree.destroyProxy(live[i].proxy);
            live[i] = live.back();
            live.pop_back();
        }
        if (op % 997 == 0) {
            AGI_EXPECT(tree.validate());
            worstBalance = std::max(worstBalance, tree.maxBalance());
            for (int q = 0; q < 32; ++q) {
                const AABB qb = randomBox(rng, 200.0f, 20.0f);
                std::vector<u32> got, expected;
                tree.query(qb, [&](u32 user) { got.push_back(user); return true; });
                for (const Live& l : live) {
                    if (l.box.overlaps(qb)) expected.push_back(l.user);
                }
                std::sort(got.begin(), got.end());
                std::sort(expected.begin(), expected.end());
                queriesMatch &= got == expected;
            }
        }
    }
    AGI_EXPECT(queriesMatch);
    AGI_EXPECT(tree.validate());
    AGI_EXPECT(tree.proxyCount() == live.size());
    // Height rotations keep the AVL bound: |h1 - h2| <= 1 everywhere, height
    // <= 1.44 log2(n + 2).
    AGI_EXPECT(worstBalance <= 1);
    const f64 bound = 1.4405 * std::log2(static_cast<f64>(live.size()) + 2.0);
    AGI_EXPECT(static_cast<f64>(tree.height()) <= bound + 1.0);
    std::cout << "tree: " << live.size() << " proxies, height " << tree.height() << " (AVL bound " << bound
              << "), area ratio " << tree.areaRatio() << ", max balance " << worstBalance << '\n';

    // Moves never allocate: capacity is stable across a move-only phase.
    const usize bytes = tree.capacityBytes();
    for (Live& l : live) {
        l.box = randomBox(rng, 200.0f, 3.0f);
        tree.moveProxy(l.proxy, l.box);
    }
    AGI_EXPECT(tree.capacityBytes() == bytes && tree.validate());

    tree.clear();
    AGI_EXPECT(tree.validate() && tree.proxyCount() == 0u && tree.capacityBytes() == bytes);
    bool called = false;
    tree.query(AABB{{-1e30f, -1e30f, -1e30f}, {1e30f, 1e30f, 1e30f}}, [&](u32) { called = true; return true; });
    AGI_EXPECT(!called);
}

void testTreeRebuildKeepsProxiesAndImprovesQuality() {
    // Bulk load in cell order (like a streamed level), then rebuild.
    DynamicAabbTree tree;
    std::mt19937_64 rng(0xA61E040BULL);
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    struct Live { u32 proxy; AABB box; u32 user; };
    std::vector<Live> live;
    u32 user = 0;
    for (int c = 0; c < 100; ++c) {
        const f32 ox = static_cast<f32>(c % 10) * 32.0f, oz = static_cast<f32>(c / 10) * 32.0f;
        const AABB slab{{ox, -1.0f, oz}, {ox + 32.0f, 0.0f, oz + 32.0f}};
        live.push_back({tree.createProxy(slab, user), slab, user});
        ++user;
        for (int p = 0; p < 60; ++p) {
            const math::Vec3 c0{ox + u(rng) * 32.0f, u(rng) * 3.0f, oz + u(rng) * 32.0f};
            const AABB b{c0 - math::Vec3{0.5f}, c0 + math::Vec3{0.5f}};
            live.push_back({tree.createProxy(b, user), b, user});
            ++user;
        }
    }
    const f32 before = tree.areaRatio();
    const usize bytes = tree.capacityBytes();
    tree.rebuild();
    AGI_EXPECT(tree.validate());
    AGI_EXPECT(tree.capacityBytes() == bytes); // reuses the released internal nodes
    AGI_EXPECT(tree.areaRatio() < 0.75f * before);
    std::cout << "rebuild: area ratio " << before << " -> " << tree.areaRatio() << ", height " << tree.height() << '\n';
    bool same = true;
    for (const Live& l : live) {
        same &= tree.userData(l.proxy) == l.user && tree.fatAabb(l.proxy).min.x == l.box.min.x;
    }
    // Queries, moves and destroys keep working on the rebuilt hierarchy.
    for (int q = 0; q < 200; ++q) {
        if (q % 2 == 0) {
            Live& l = live[rng() % live.size()];
            l.box = randomBox(rng, 160.0f, 2.0f);
            l.box.min = l.box.min + math::Vec3{160.0f, 0.0f, 160.0f};
            l.box.max = l.box.max + math::Vec3{160.0f, 0.0f, 160.0f};
            tree.moveProxy(l.proxy, l.box);
        }
        const AABB qb = randomBox(rng, 160.0f, 10.0f);
        const AABB shifted{qb.min + math::Vec3{160.0f, 0.0f, 160.0f}, qb.max + math::Vec3{160.0f, 0.0f, 160.0f}};
        std::vector<u32> got, expected;
        tree.query(shifted, [&](u32 v) { got.push_back(v); return true; });
        for (const Live& l : live) if (l.box.overlaps(shifted)) expected.push_back(l.user);
        std::sort(got.begin(), got.end());
        std::sort(expected.begin(), expected.end());
        same &= got == expected;
    }
    tree.destroyProxy(live.back().proxy);
    AGI_EXPECT(same && tree.validate());
    DynamicAabbTree tiny;
    tiny.createProxy(AABB{{0, 0, 0}, {1, 1, 1}}, 1u);
    tiny.rebuild(); // fewer than 3 proxies: no-op
    AGI_EXPECT(tiny.validate() && tiny.proxyCount() == 1u);
}

void testTreeSortedInsertionStaysBalanced() {
    // Sorted insertion is the worst case for a naive BVH (a list).
    DynamicAabbTree tree;
    for (u32 i = 0; i < 4096u; ++i) {
        const f32 x = static_cast<f32>(i);
        tree.createProxy(AABB{{x, 0.0f, 0.0f}, {x + 0.5f, 1.0f, 1.0f}}, i);
    }
    AGI_EXPECT(tree.validate());
    AGI_EXPECT(tree.maxBalance() <= 1);
    AGI_EXPECT(tree.height() <= 18);
}

void testTreeRaycastMatchesSlabReference() {
    DynamicAabbTree tree;
    std::mt19937_64 rng(0xA61E0402ULL);
    std::vector<AABB> boxes;
    for (u32 i = 0; i < 1500u; ++i) {
        boxes.push_back(randomBox(rng, 100.0f, 4.0f));
        tree.createProxy(boxes.back(), i);
    }
    std::uniform_real_distribution<f32> unit(-1.0f, 1.0f);
    bool same = true;
    usize visits = 0;
    for (int r = 0; r < 400; ++r) {
        const math::Vec3 o{unit(rng) * 120.0f, unit(rng) * 30.0f, unit(rng) * 120.0f};
        math::Vec3 d{unit(rng), unit(rng) * 0.3f, unit(rng)};
        if (r % 7 == 0) d = {1.0f, 0.0f, 0.0f}; // axis-parallel rays: parallel slabs
        d = d.normalized();
        const f32 maxT = 250.0f;
        const math::Vec3 inflate = (r % 2 == 0) ? math::Vec3{0.0f} : math::Vec3{0.4f, 0.9f, 0.4f};
        std::vector<u32> got;
        tree.raycast(o, d, maxT, inflate, [&](u32 user, f32 t) { got.push_back(user); return t; });
        // Reference: inflated slab test on every leaf. The tree may visit no
        // fewer leaves (no early exit here: the callback never shortens maxT).
        std::vector<u32> expected;
        for (u32 i = 0; i < boxes.size(); ++i) {
            const AABB b = boxes[i];
            f32 tMin = 0.0f, tMax = maxT;
            bool hit = true;
            const f32 o3[3] = {o.x, o.y, o.z}, d3[3] = {d.x, d.y, d.z};
            const f32 lo[3] = {b.min.x - inflate.x, b.min.y - inflate.y, b.min.z - inflate.z};
            const f32 hi[3] = {b.max.x + inflate.x, b.max.y + inflate.y, b.max.z + inflate.z};
            for (int k = 0; k < 3 && hit; ++k) {
                if (std::fabs(d3[k]) < 1.0e-12f) {
                    hit = o3[k] >= lo[k] && o3[k] <= hi[k];
                    continue;
                }
                f32 t1 = (lo[k] - o3[k]) / d3[k], t2 = (hi[k] - o3[k]) / d3[k];
                if (t1 > t2) std::swap(t1, t2);
                tMin = std::max(tMin, t1);
                tMax = std::min(tMax, t2);
                hit  = tMin <= tMax;
            }
            if (hit) expected.push_back(i);
        }
        std::sort(got.begin(), got.end());
        // Division vs multiplication by the reciprocal can disagree by one ulp
        // at a grazing boundary; require the tree to be a superset minus none.
        same &= std::includes(got.begin(), got.end(), expected.begin(), expected.end());
        same &= got.size() <= expected.size() + 2u;
        visits += got.size();
    }
    AGI_EXPECT(same);
    AGI_EXPECT(visits > 200u);
}

void testTreeInfiniteBounds() {
    DynamicAabbTree tree;
    const u32 inf = tree.createProxy(AABB{{0.0f, kInf, 0.0f}, {1.0f, kInf, 1.0f}}, 7u);
    for (u32 i = 0; i < 64u; ++i) {
        const f32 x = static_cast<f32>(i) * 2.0f;
        tree.createProxy(AABB{{x, 0.0f, 0.0f}, {x + 1.0f, 1.0f, 1.0f}}, i + 100u);
    }
    AGI_EXPECT(tree.validate());
    usize found = 0;
    tree.query(AABB{{-1.0f, -1.0f, -1.0f}, {200.0f, 2.0f, 2.0f}}, [&](u32 u) { found += u >= 100u ? 1u : 0u; return true; });
    AGI_EXPECT(found == 64u); // the unbounded proxy does not hide finite leaves
    bool infFound = false;
    tree.query(AABB{{0.0f, kInf, 0.0f}, {1.0f, kInf, 1.0f}}, [&](u32 u) { infFound |= u == 7u; return true; });
    AGI_EXPECT(infFound);
    tree.destroyProxy(inf);
    AGI_EXPECT(tree.validate());
}

// ---------------------------------------------------------------------------
// Broadphase against the quadratic oracle under world changes
// ---------------------------------------------------------------------------
bool samePairs(PhysicsWorld& world, usize* outPairs = nullptr) {
    std::vector<BroadphasePair> got, expected;
    // Force the tree path (Auto would use the quadratic loop below 256 bodies).
    const BroadphaseMode mode = world.config().broadphaseMode;
    world.config().broadphaseMode = BroadphaseMode::DynamicTree;
    world.computeBroadphasePairs(got);
    world.config().broadphaseMode = mode;
    world.computeBroadphasePairsReference(expected);
    if (outPairs) *outPairs += expected.size();
    if (got.size() != expected.size()) return false;
    for (usize k = 0; k < got.size(); ++k) {
        if (got[k].indexA != expected[k].indexA || got[k].indexB != expected[k].indexB) return false;
    }
    return true;
}

Collider randomCollider(std::mt19937_64& rng) {
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    return u(rng) < 0.5f ? Collider::makeSphere(0.1f + 0.9f * u(rng))
                         : Collider::makeBox({0.1f + 1.2f * u(rng), 0.1f + 1.2f * u(rng), 0.1f + 1.2f * u(rng)});
}

void testBroadphaseMatchesOracleUnderChanges() {
    std::mt19937_64 rng(0xA61E0403ULL);
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    PhysicsConfig cfg{};
    cfg.gravity = {0.0f, -9.81f, 0.0f};
    PhysicsWorld world{cfg};
    std::vector<BodyHandle> handles;
    // Terrain-like statics plus dynamics and kinematics dropped onto them.
    world.createBody(BodyType::Static, Collider::makeBox({40.0f, 0.5f, 40.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    for (int i = 0; i < 120; ++i) {
        handles.push_back(world.createBody(BodyType::Static, randomCollider(rng), PhysicsMaterial::stone(),
                                           {(u(rng) - 0.5f) * 70.0f, u(rng) * 2.0f, (u(rng) - 0.5f) * 70.0f},
                                           math::Quat::fromEuler(ang(rng), ang(rng), ang(rng))));
    }
    for (int i = 0; i < 260; ++i) {
        const BodyType t = (i % 13 == 0) ? BodyType::Kinematic : BodyType::Dynamic;
        handles.push_back(world.createBody(t, randomCollider(rng), PhysicsMaterial::wood(),
                                           {(u(rng) - 0.5f) * 30.0f, 1.0f + u(rng) * 12.0f, (u(rng) - 0.5f) * 30.0f},
                                           math::Quat::fromEuler(ang(rng), ang(rng), ang(rng))));
        if (t == BodyType::Kinematic) world.getBodyMut(handles.back())->linearVelocity = {u(rng) * 3.0f, 0.0f, 0.0f};
    }

    bool same = true;
    usize pairs = 0;
    u32 reinserts = 0, transfers = 0;
    for (int step = 0; step < 360; ++step) {
        world.stepFixed(1.0f / 120.0f);
        reinserts += world.lastBroadphaseStats().proxiesReinserted;
        transfers += world.lastBroadphaseStats().treeTransfers;
        const u32 action = static_cast<u32>(rng() % 12u);
        if (!handles.empty()) {
            const BodyHandle h = handles[rng() % handles.size()];
            switch (action) {
                case 0: // large teleport (crosses the whole world)
                    world.teleportBody(h, {(u(rng) - 0.5f) * 70.0f, u(rng) * 6.0f, (u(rng) - 0.5f) * 70.0f},
                                       math::Quat::fromEuler(ang(rng), ang(rng), ang(rng)));
                    break;
                case 1: { // destroy, then create (LIFO reuse of the slot)
                    world.removeBody(h);
                    std::erase(handles, h);
                    handles.push_back(world.createBody(BodyType::Dynamic, randomCollider(rng), PhysicsMaterial::rubber(),
                                                       {(u(rng) - 0.5f) * 20.0f, 3.0f + u(rng) * 5.0f, (u(rng) - 0.5f) * 20.0f}));
                    AGI_EXPECT(!world.isAlive(h));
                    break;
                }
                case 2: // type change through getBodyMut (dynamic <-> static <-> kinematic)
                    if (RigidBody* b = world.getBodyMut(h)) {
                        b->type = static_cast<BodyType>(rng() % 3u);
                        b->recalculateMassProperties();
                        b->wakeUp();
                    }
                    break;
                case 3: // collider resize in place
                    if (RigidBody* b = world.getBodyMut(h)) {
                        b->collider = randomCollider(rng);
                        b->recalculateMassProperties();
                    }
                    break;
                case 4: // filter change
                    world.setCollisionFilter(h, CollisionFilter{1u << (rng() % 3u), (rng() % 2u) ? 0xFFFFFFFFu : 0x5u});
                    break;
                case 5: // write pose after getBodyMut without a step
                    if (RigidBody* b = world.getBodyMut(h)) b->position.y += 0.75f;
                    break;
                default:
                    break;
            }
        }
        // Compare both right after the external change (queued proxies) and
        // after the step that follows (refreshed by integration).
        if (step % 3 == 0) same &= samePairs(world, &pairs);
    }
    AGI_EXPECT(same);
    AGI_EXPECT(pairs > 5000u);
    AGI_EXPECT(reinserts > 0u && transfers > 0u);
    AGI_EXPECT(world.staticTree().validate() && world.movableTree().validate());
    std::cout << "broadphase under changes: " << pairs << " oracle pairs compared, " << reinserts
              << " reinserts, " << transfers << " tree transfers\n";
}

void testBroadphaseNonFiniteAndHuge() {
    PhysicsWorld world{};
    std::vector<BodyHandle> h;
    for (int i = 0; i < 40; ++i) {
        h.push_back(world.createBody(i % 3 == 0 ? BodyType::Static : BodyType::Dynamic, Collider::makeSphere(0.6f),
                                     PhysicsMaterial::wood(), {static_cast<f32>(i % 8), 0.0f, static_cast<f32>(i / 8)}));
    }
    world.getBodyMut(h[1])->position.x  = kNaN;
    world.getBodyMut(h[4])->position.y  = kInf; // two bodies at +inf overlap each other
    world.getBodyMut(h[5])->position.y  = kInf;
    world.getBodyMut(h[7])->position.z  = -kInf;
    world.getBodyMut(h[10])->position   = {3.0e38f, 3.0e38f, 3.0e38f}; // fat box overflows to inf
    world.getBodyMut(h[11])->position   = {3.0e38f, 3.0e38f, 3.0e38f};
    AGI_EXPECT(samePairs(world));
    AGI_EXPECT(world.lastBroadphaseStats().parkedProxies == 1u);
    AGI_EXPECT(world.staticTree().validate() && world.movableTree().validate());
    // Back to finite: the parked proxy re-enters the tree.
    world.teleportBody(h[1], {0.5f, 0.0f, 0.0f}, math::Quat::identity());
    AGI_EXPECT(samePairs(world));
    AGI_EXPECT(world.lastBroadphaseStats().parkedProxies == 0u);
}

// Full simulation in both modes: the tree must reproduce the reference
// trajectories bit for bit (same pairs in the same order => same solver).
u64 hashWorld(const PhysicsWorld& world) {
    u64 h = 1469598103934665603ULL;
    auto mix = [&](f32 v) { if (v == 0.0f) v = 0.0f; u32 b; std::memcpy(&b, &v, 4); h = (h ^ b) * 1099511628211ULL; };
    for (const RigidBody& b : world.bodies()) {
        mix(b.position.x); mix(b.position.y); mix(b.position.z);
        mix(b.rotation.x); mix(b.rotation.y); mix(b.rotation.z); mix(b.rotation.w);
        mix(b.linearVelocity.x); mix(b.linearVelocity.y); mix(b.linearVelocity.z);
    }
    return h;
}

void testTreeAndBruteForceTrajectoriesIdentical() {
    auto run = [](BroadphaseMode mode) {
        PhysicsConfig cfg{};
        cfg.broadphaseMode = mode;
        PhysicsWorld world{cfg};
        std::mt19937_64 rng(0xA61E0404ULL);
        std::uniform_real_distribution<f32> u(0.0f, 1.0f);
        world.createBody(BodyType::Static, Collider::makeBox({20.0f, 0.5f, 20.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
        for (int i = 0; i < 40; ++i) {
            world.createBody(BodyType::Static, Collider::makeBox({0.5f + u(rng), 0.5f + u(rng) * 2.0f, 0.5f + u(rng)}),
                             PhysicsMaterial::stone(), {(u(rng) - 0.5f) * 36.0f, 0.5f, (u(rng) - 0.5f) * 36.0f});
        }
        std::vector<BodyHandle> dyn;
        for (int i = 0; i < 200; ++i) {
            dyn.push_back(world.createBody(BodyType::Dynamic, (i % 2) ? Collider::makeSphere(0.4f) : Collider::makeBox({0.4f, 0.4f, 0.4f}),
                                           PhysicsMaterial::wood(), {(u(rng) - 0.5f) * 16.0f, 1.0f + 0.9f * static_cast<f32>(i / 16), (u(rng) - 0.5f) * 16.0f}));
        }
        std::vector<u64> hashes;
        for (int s = 0; s < 480; ++s) {
            world.stepFixed(1.0f / 120.0f);
            if (s == 120) world.removeBody(dyn[17]);                                       // removal mid-run
            if (s == 200) world.teleportBody(dyn[40], {0.0f, 9.0f, 0.0f}, math::Quat::identity());
            if (s == 260) world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::metal(), {1.0f, 8.0f, 1.0f});
            hashes.push_back(hashWorld(world));
        }
        return hashes;
    };
    const std::vector<u64> tree  = run(BroadphaseMode::DynamicTree);
    const std::vector<u64> brute = run(BroadphaseMode::BruteForce);
    const std::vector<u64> automatic = run(BroadphaseMode::Auto); // 241 bodies: quadratic loop
    AGI_EXPECT(tree == automatic);
    AGI_EXPECT(tree == brute);
}

void testCollisionFilteringSeparatesLayers() {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    PhysicsWorld world{cfg};
    const BodyHandle floor = world.createBody(BodyType::Static, Collider::makeBox({5.0f, 0.5f, 5.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    const BodyHandle ghost = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::wood(), {0.0f, 2.0f, 0.0f});
    const BodyHandle solid = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::wood(), {2.0f, 2.0f, 0.0f});
    world.setCollisionFilter(ghost, CollisionFilter{0x2u, 0xFFFFFFFFu & ~0x1u}); // ignores category 1 (the floor)
    for (int s = 0; s < 240; ++s) world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(world.getBody(ghost)->position.y < -3.0f); // fell through the floor
    AGI_EXPECT(world.getBody(solid)->position.y > 0.3f);  // rests on it
    AGI_EXPECT(samePairs(world));
    // Queries honour the filter both ways.
    QueryFilter onlyCat2{};
    onlyCat2.maskBits = 0x2u;
    std::vector<BodyHandle> out;
    world.overlapAabb(AABB{{-100.0f, -100.0f, -100.0f}, {100.0f, 100.0f, 100.0f}}, out, onlyCat2);
    AGI_EXPECT(out.size() == 1u && out[0] == ghost);
    QueryFilter category1{};
    category1.categoryBits = 0x1u; // a query in category 1 is invisible to the ghost's mask
    world.overlapAabb(AABB{{-100.0f, -100.0f, -100.0f}, {100.0f, 100.0f, 100.0f}}, out, category1);
    AGI_EXPECT(std::find(out.begin(), out.end(), ghost) == out.end() && out.size() == 2u);
    QueryFilter staticOnly{};
    staticOnly.bodyTypes = kQueryStatic;
    world.overlapAabb(AABB{{-100.0f, -100.0f, -100.0f}, {100.0f, 100.0f, 100.0f}}, out, staticOnly);
    AGI_EXPECT(out.size() == 1u && out[0] == floor);
}

void testOpenWorldScaleAgainstOracle() {
    // 18k statics in terrain cells with villages + 2k dynamics: one exhaustive
    // comparison at a scale where the oracle tests ~200 M pairs.
    PhysicsWorld world{};
    std::mt19937_64 rng(0xA61E0405ULL);
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    for (int cz = 0; cz < 12; ++cz) {
        for (int cx = 0; cx < 12; ++cx) {
            const f32 ox = static_cast<f32>(cx) * 64.0f, oz = static_cast<f32>(cz) * 64.0f;
            world.createBody(BodyType::Static, Collider::makeBox({32.0f, 0.5f, 32.0f}), PhysicsMaterial::stone(), {ox, -0.5f, oz});
            const int props = ((cx * 7 + cz * 3) % 5 == 0) ? 400 : 60; // villages vs wilderness
            for (int p = 0; p < props; ++p) {
                world.createBody(BodyType::Static, randomCollider(rng), PhysicsMaterial::stone(),
                                 {ox + (u(rng) - 0.5f) * 60.0f, u(rng) * 3.0f, oz + (u(rng) - 0.5f) * 60.0f});
            }
        }
    }
    for (int i = 0; i < 2000; ++i) {
        world.createBody(BodyType::Dynamic, randomCollider(rng), PhysicsMaterial::wood(),
                         {u(rng) * 760.0f, 0.5f + u(rng) * 3.0f, u(rng) * 760.0f});
    }
    usize pairs = 0;
    AGI_EXPECT(samePairs(world, &pairs));
    world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(samePairs(world, &pairs));
    AGI_EXPECT(pairs > 500u);
    std::cout << "open world: " << world.bodyCount() << " bodies, static height " << world.staticTree().height()
              << ", movable height " << world.movableTree().height() << ", " << pairs << " pairs compared\n";
}

void testStaticTreeRebuildAfterBulkLoad() {
    PhysicsWorld world{};
    std::mt19937_64 rng(0xA61E040CULL);
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    for (int i = 0; i < 3000; ++i) {
        world.createBody(BodyType::Static, randomCollider(rng), PhysicsMaterial::stone(), {u(rng) * 300.0f, u(rng) * 3.0f, u(rng) * 300.0f});
    }
    for (int i = 0; i < 300; ++i) {
        world.createBody(BodyType::Dynamic, randomCollider(rng), PhysicsMaterial::wood(), {u(rng) * 300.0f, u(rng) * 3.0f, u(rng) * 300.0f});
    }
    world.updateBroadphase();
    AGI_EXPECT(world.lastBroadphaseStats().staticRebuilds == 1u); // bulk load triggers one rebuild
    AGI_EXPECT(world.staticTree().validate());
    AGI_EXPECT(samePairs(world));
    world.updateBroadphase();
    AGI_EXPECT(world.lastBroadphaseStats().staticRebuilds == 0u); // nothing changed since
}

// ---------------------------------------------------------------------------
// Spatial queries against brute-force references
// ---------------------------------------------------------------------------
// The v0.3 raycast, verbatim apart from the filter.
RaycastHit raycastReference(const PhysicsWorld& world, const math::Vec3& origin, const math::Vec3& direction,
                            f32 maxDistance, const QueryFilter& filter) {
    const math::Vec3 dirNorm = direction.normalized();
    if (dirNorm.lengthSquared() < 1.0e-6f) return {};
    RaycastHit closest{};
    closest.distance = maxDistance;
    const std::span<const RigidBody> bodies = world.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const BodyHandle handle = world.bodyHandleAt(i);
        if (handle == filter.ignoreBody || !filter.acceptsFilter(bodies[i].type, bodies[i].filter)) continue;
        RaycastHit candidate{};
        if (Narrowphase::raycastBody(bodies[i], origin, dirNorm, closest.distance, candidate)) {
            if (candidate.hit && candidate.distance <= closest.distance) {
                closest      = candidate;
                closest.body = handle;
            }
        }
    }
    return closest;
}

ShapeCastHit castReference(const PhysicsWorld& world, const Capsule& capsule, const math::Vec3& direction,
                           f32 maxDistance, const QueryFilter& filter) {
    const math::Vec3 dirNorm = direction.normalized();
    ShapeCastHit closest{};
    f32 best = maxDistance;
    const std::span<const RigidBody> bodies = world.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const BodyHandle handle = world.bodyHandleAt(i);
        if (handle == filter.ignoreBody || !filter.acceptsFilter(bodies[i].type, bodies[i].filter)) continue;
        ShapeCastHit c{};
        if (SpatialQuery::castCapsule(bodies[i], capsule, dirNorm, best, c) && (!closest.hit || c.distance <= best)) {
            closest      = c;
            closest.body = handle;
            best         = c.distance;
        }
    }
    return closest;
}

std::vector<u64> sortedBits(const std::vector<BodyHandle>& v) {
    std::vector<u64> bits;
    for (const BodyHandle h : v) bits.push_back(h.bits());
    std::sort(bits.begin(), bits.end());
    return bits;
}

template <typename Pred>
std::vector<u64> bruteOverlap(const PhysicsWorld& world, const QueryFilter& filter, Pred&& pred) {
    std::vector<BodyHandle> out;
    const std::span<const RigidBody> bodies = world.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const BodyHandle handle = world.bodyHandleAt(i);
        if (handle == filter.ignoreBody || !filter.acceptsFilter(bodies[i].type, bodies[i].filter)) continue;
        if (pred(bodies[i])) out.push_back(handle);
    }
    return sortedBits(out);
}

bool sameRay(const RaycastHit& a, const RaycastHit& b) {
    if (a.hit != b.hit || !sameBits(a.distance, b.distance)) return false;
    return !a.hit || (a.body == b.body && sameVec(a.point, b.point) && sameVec(a.normal, b.normal));
}
bool sameCast(const ShapeCastHit& a, const ShapeCastHit& b) {
    if (a.hit != b.hit) return false;
    return !a.hit || (a.body == b.body && sameBits(a.distance, b.distance) && a.startPenetrating == b.startPenetrating &&
                      sameVec(a.point, b.point) && sameVec(a.normal, b.normal));
}

struct QueryWorld {
    PhysicsWorld world{};
    std::vector<BodyHandle> handles;
};

void buildQueryWorld(QueryWorld& qw, u64 seed) {
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<f32> u(0.0f, 1.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    qw.handles.push_back(qw.world.createBody(BodyType::Static, Collider::makeBox({60.0f, 0.5f, 60.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f}));
    for (int i = 0; i < 1400; ++i) {
        const BodyType t = (i % 4 == 0) ? BodyType::Dynamic : ((i % 9 == 0) ? BodyType::Kinematic : BodyType::Static);
        qw.handles.push_back(qw.world.createBody(t, randomCollider(rng), PhysicsMaterial::wood(),
                                                 {(u(rng) - 0.5f) * 110.0f, u(rng) * 8.0f, (u(rng) - 0.5f) * 110.0f},
                                                 math::Quat::fromEuler(ang(rng), ang(rng), ang(rng))));
        if (i % 50 == 0) qw.world.setCollisionFilter(qw.handles.back(), CollisionFilter{0x4u, 0xFFFFFFFFu});
    }
    // Exactly coincident twins: equal-distance ties must follow the rule.
    qw.handles.push_back(qw.world.createBody(BodyType::Static, Collider::makeBox({1.0f, 1.0f, 1.0f}), PhysicsMaterial::stone(), {5.0f, 20.0f, 5.0f}));
    qw.handles.push_back(qw.world.createBody(BodyType::Static, Collider::makeBox({1.0f, 1.0f, 1.0f}), PhysicsMaterial::stone(), {5.0f, 20.0f, 5.0f}));
}

void runQueryParity(QueryWorld& qw, std::mt19937_64& rng, int rounds, usize& hits, bool& same) {
    std::uniform_real_distribution<f32> u(-1.0f, 1.0f);
    std::uniform_real_distribution<f32> pos01(0.0f, 1.0f);
    std::vector<BodyHandle> out;
    for (int r = 0; r < rounds; ++r) {
        QueryFilter filter{};
        if (r % 5 == 1) filter.maskBits = 0x4u;
        if (r % 5 == 2) filter.bodyTypes = kQueryDynamic | kQueryKinematic;
        if (r % 5 == 3) filter.ignoreBody = qw.handles[static_cast<usize>(rng() % qw.handles.size())];

        math::Vec3 o{u(rng) * 70.0f, 2.0f + pos01(rng) * 20.0f, u(rng) * 70.0f};
        math::Vec3 d{u(rng), -0.2f - pos01(rng), u(rng)};
        if (r % 11 == 0) { o = {5.0f, 30.0f, 5.0f}; d = {0.0f, -1.0f, 0.0f}; } // the coincident twins
        if (r % 13 == 0) o = qw.world.bodies()[static_cast<usize>(rng() % qw.world.bodyCount())].position; // from inside
        const RaycastHit got = qw.world.raycast(o, d, 150.0f, filter);
        same &= sameRay(got, raycastReference(qw.world, o, d, 150.0f, filter));
        hits += got.hit ? 1u : 0u;

        const math::Vec3 c{u(rng) * 60.0f, pos01(rng) * 8.0f, u(rng) * 60.0f};
        const f32 radius = 0.2f + pos01(rng) * 6.0f;
        qw.world.overlapSphere(c, radius, out, filter);
        same &= sortedBits(out) == bruteOverlap(qw.world, filter, [&](const RigidBody& b) { return SpatialQuery::overlapSphere(b, c, radius); });
        hits += out.size();

        const AABB box{c - math::Vec3{radius, 1.0f, radius * 0.5f}, c + math::Vec3{radius, 2.0f, radius * 0.5f}};
        qw.world.overlapAabb(box, out, filter);
        same &= sortedBits(out) == bruteOverlap(qw.world, filter, [&](const RigidBody& b) { return SpatialQuery::overlapAabb(b, box); });

        const math::Quat rot = math::Quat::fromEuler(u(rng) * 3.0f, u(rng) * 3.0f, u(rng) * 3.0f);
        const math::Vec3 he{0.3f + pos01(rng) * 4.0f, 0.3f + pos01(rng) * 2.0f, 0.3f + pos01(rng) * 4.0f};
        qw.world.overlapBox(c, he, rot, out, filter);
        same &= sortedBits(out) == bruteOverlap(qw.world, filter, [&](const RigidBody& b) { return SpatialQuery::overlapBox(b, c, he, rot.normalized()); });

        const Capsule cap = Capsule::upright(c + math::Vec3{0.0f, 2.0f, 0.0f}, 0.5f + pos01(rng), 0.3f + pos01(rng) * 0.4f);
        qw.world.overlapCapsule(cap, out, filter);
        same &= sortedBits(out) == bruteOverlap(qw.world, filter, [&](const RigidBody& b) { return SpatialQuery::overlapCapsule(b, cap); });

        const math::Vec3 castDir{u(rng), -0.6f * pos01(rng), u(rng)};
        const ShapeCastHit gotCast = qw.world.capsuleCast(cap, castDir, 40.0f, filter);
        same &= sameCast(gotCast, castReference(qw.world, cap, castDir, 40.0f, filter));
        const ShapeCastHit gotSphere = qw.world.sphereCast(o, 0.5f, d, 60.0f, filter);
        same &= sameCast(gotSphere, castReference(qw.world, Capsule::sphere(o, 0.5f), d, 60.0f, filter));
        hits += (gotCast.hit ? 1u : 0u) + (gotSphere.hit ? 1u : 0u);
    }
}

void testQueriesMatchBruteForce() {
    QueryWorld qw;
    buildQueryWorld(qw, 0xA61E0406ULL);
    std::mt19937_64 rng(0xA61E0407ULL);
    usize hits = 0;
    bool same  = true;

    // 1. Every body still pending (never updated): exhaustive path only.
    AGI_EXPECT(qw.world.pendingProxyUpdates() == qw.world.bodyCount());
    runQueryParity(qw, rng, 40, hits, same);
    // 2. Tree path.
    qw.world.updateBroadphase();
    AGI_EXPECT(qw.world.pendingProxyUpdates() == 0u);
    runQueryParity(qw, rng, 300, hits, same);
    // 3. After simulation + external edits: mixed tree and pending path.
    for (int s = 0; s < 60; ++s) qw.world.stepFixed(1.0f / 120.0f);
    std::uniform_real_distribution<f32> u(-1.0f, 1.0f);
    for (int i = 0; i < 80; ++i) {
        const BodyHandle h = qw.handles[static_cast<usize>(rng() % qw.handles.size())];
        qw.world.teleportBody(h, {u(rng) * 50.0f, 4.0f + u(rng) * 3.0f, u(rng) * 50.0f}, math::Quat::identity());
    }
    AGI_EXPECT(qw.world.pendingProxyUpdates() > 0u);
    runQueryParity(qw, rng, 200, hits, same);
    AGI_EXPECT(same);
    AGI_EXPECT(hits > 2000u);
    std::cout << "queries: " << hits << " hits/results compared against brute force\n";
}

void testQueriesSeeTeleportDestroyAndReuse() {
    PhysicsWorld world{};
    const BodyHandle a = world.createBody(BodyType::Static, Collider::makeBox({1.0f, 1.0f, 1.0f}), PhysicsMaterial::stone(), {0.0f, 0.0f, 0.0f});
    for (int i = 0; i < 64; ++i) {
        world.createBody(BodyType::Static, Collider::makeSphere(0.5f), PhysicsMaterial::stone(), {static_cast<f32>(i) * 3.0f + 10.0f, 0.0f, 30.0f});
    }
    world.updateBroadphase();
    const math::Vec3 down{0.0f, -1.0f, 0.0f};
    AGI_EXPECT(world.raycast({0.0f, 10.0f, 0.0f}, down).body == a);
    // Teleport without a step: the pending path sees the new pose.
    world.teleportBody(a, {50.0f, 0.0f, 0.0f}, math::Quat::identity());
    AGI_EXPECT(!world.raycast({0.0f, 10.0f, 0.0f}, down).hit);
    AGI_EXPECT(world.raycast({50.0f, 10.0f, 0.0f}, down).body == a);
    world.updateBroadphase();
    AGI_EXPECT(!world.raycast({0.0f, 10.0f, 0.0f}, down).hit);
    AGI_EXPECT(world.raycast({50.0f, 10.0f, 0.0f}, down).body == a);
    std::vector<BodyHandle> out;
    AGI_EXPECT(world.overlapSphere({50.0f, 1.5f, 0.0f}, 0.6f, out) == 1u && out[0] == a);
    // Destroy: gone immediately from every query.
    AGI_EXPECT(world.removeBody(a));
    AGI_EXPECT(!world.raycast({50.0f, 10.0f, 0.0f}, down).hit);
    AGI_EXPECT(world.overlapSphere({50.0f, 1.5f, 0.0f}, 0.6f, out) == 0u);
    // Reuse the slot: the stale handle never comes back, the new one does.
    const BodyHandle b = world.createBody(BodyType::Dynamic, Collider::makeSphere(1.0f), PhysicsMaterial::wood(), {50.0f, 0.0f, 0.0f});
    AGI_EXPECT(b.index == a.index && b.generation != a.generation);
    RaycastHit hit = world.raycast({50.0f, 10.0f, 0.0f}, down);
    AGI_EXPECT(hit.body == b && hit.body != a);
    world.updateBroadphase();
    hit = world.raycast({50.0f, 10.0f, 0.0f}, down);
    AGI_EXPECT(hit.body == b);
    AGI_EXPECT(world.raycast({50.0f, 10.0f, 0.0f}, down, 200.0f, b).body != b); // ignoreBody
    // A stale handle as ignoreBody is harmless.
    AGI_EXPECT(world.raycast({50.0f, 10.0f, 0.0f}, down, 200.0f, a).body == b);
    // clear() invalidates everything.
    world.clear();
    AGI_EXPECT(!world.raycast({50.0f, 10.0f, 0.0f}, down).hit);
    AGI_EXPECT(world.staticTree().proxyCount() == 0u && world.movableTree().proxyCount() == 0u);
}

void testInvalidQueries() {
    PhysicsWorld world{};
    world.createBody(BodyType::Static, Collider::makeBox({5.0f, 0.5f, 5.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    world.updateBroadphase();
    std::vector<BodyHandle> out{BodyHandle{}};
    const math::Vec3 down{0.0f, -1.0f, 0.0f};
    AGI_EXPECT(!world.raycast({kNaN, 5.0f, 0.0f}, down).hit);
    AGI_EXPECT(!world.raycast({0.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}).hit);
    AGI_EXPECT(!world.raycast({0.0f, 5.0f, 0.0f}, {kNaN, -1.0f, 0.0f}).hit);
    AGI_EXPECT(!world.raycast({0.0f, 5.0f, 0.0f}, down, -1.0f).hit);
    AGI_EXPECT(!world.raycast({0.0f, 5.0f, 0.0f}, down, kNaN).hit);
    AGI_EXPECT(world.raycast({0.0f, 5.0f, 0.0f}, down, kInf).hit); // unbounded rays are valid
    AGI_EXPECT(world.overlapSphere({kNaN, 0.0f, 0.0f}, 1.0f, out) == 0u && out.empty());
    AGI_EXPECT(world.overlapSphere({0.0f, 0.0f, 0.0f}, -1.0f, out) == 0u);
    AGI_EXPECT(world.overlapSphere({0.0f, 0.0f, 0.0f}, kInf, out) == 0u);
    AGI_EXPECT(world.overlapAabb(AABB{{kNaN, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}}, out) == 0u);
    AGI_EXPECT(world.overlapBox({0.0f, 0.0f, 0.0f}, {-1.0f, 1.0f, 1.0f}, math::Quat::identity(), out) == 0u);
    AGI_EXPECT(world.overlapCapsule(Capsule{{0.0f, 0.0f, 0.0f}, {kNaN, 1.0f, 0.0f}, 0.5f}, out) == 0u);
    AGI_EXPECT(!world.sphereCast({0.0f, 5.0f, 0.0f}, 0.5f, down, kInf).hit);
    AGI_EXPECT(!world.sphereCast({0.0f, 5.0f, 0.0f}, -0.5f, down, 10.0f).hit);
    AGI_EXPECT(!world.sphereCast({0.0f, 5.0f, 0.0f}, 0.5f, {0.0f, 0.0f, 0.0f}, 10.0f).hit);
    AGI_EXPECT(!world.capsuleCast(Capsule{{0.0f, 5.0f, 0.0f}, {0.0f, 6.0f, kInf}, 0.5f}, down, 10.0f).hit);
    // Empty world.
    PhysicsWorld empty{};
    AGI_EXPECT(!empty.raycast({0.0f, 0.0f, 0.0f}, down).hit);
    AGI_EXPECT(empty.overlapSphere({0.0f, 0.0f, 0.0f}, 10.0f, out) == 0u);
    AGI_EXPECT(!empty.sphereCast({0.0f, 0.0f, 0.0f}, 1.0f, down, 10.0f).hit);
    std::vector<BroadphasePair> pairs{BroadphasePair{1u, 2u}};
    empty.computeBroadphasePairs(pairs);
    AGI_EXPECT(pairs.empty());
}

// ---------------------------------------------------------------------------
// Exact predicates
// ---------------------------------------------------------------------------
void testSegmentBoxDistanceAgainstSampling() {
    std::mt19937_64 rng(0xA61E0408ULL);
    std::uniform_real_distribution<f32> u(-1.0f, 1.0f);
    std::uniform_real_distribution<f32> e(0.1f, 2.0f);
    f64 worst = 0.0;
    bool lowerBound = true;
    for (int i = 0; i < 3000; ++i) {
        const math::Vec3 c{u(rng), u(rng), u(rng)};
        const math::Quat q = math::Quat::fromEuler(u(rng) * 3.0f, u(rng) * 3.0f, u(rng) * 3.0f);
        const math::Vec3 he{e(rng), e(rng), e(rng)};
        const math::Vec3 a{u(rng) * 5.0f, u(rng) * 5.0f, u(rng) * 5.0f};
        const math::Vec3 b = (i % 10 == 0) ? a : math::Vec3{u(rng) * 5.0f, u(rng) * 5.0f, u(rng) * 5.0f};
        const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBox(a, b, c, q, he);
        // Brute force: dense sampling of the segment, point-box distance each.
        f32 sampled = std::numeric_limits<f32>::infinity();
        for (int k = 0; k <= 4000; ++k) {
            const math::Vec3 p = a + (b - a) * (static_cast<f32>(k) / 4000.0f);
            sampled = std::min(sampled, SpatialQuery::closestSegmentBox(p, p, c, q, he).distance);
        }
        // The exact minimum is never above the sampled one (beyond rounding)
        // and the sampled one approaches it within the sampling step.
        lowerBound &= cp.distance <= sampled + 1.0e-4f;
        worst = std::max(worst, static_cast<f64>(sampled - cp.distance));
        // Reported points are consistent with the reported distance.
        lowerBound &= std::fabs((cp.onSegment - cp.onBody).length() - cp.distance) < 1.0e-3f;
    }
    AGI_EXPECT(lowerBound);
    AGI_EXPECT(worst < 5.0e-3); // segment length <= 17.4, step <= 4.4e-3
}

void testBoxOverlapAgreesWithNarrowphase() {
    std::mt19937_64 rng(0xA61E0409ULL);
    std::uniform_real_distribution<f32> u(-1.0f, 1.0f);
    std::uniform_real_distribution<f32> e(0.1f, 1.5f);
    int disagreements = 0, overlaps = 0;
    for (int i = 0; i < 20000; ++i) {
        RigidBody a{};
        a.collider = (i % 3 == 0) ? Collider::makeSphere(e(rng)) : Collider::makeBox({e(rng), e(rng), e(rng)});
        a.position = {u(rng) * 2.5f, u(rng) * 2.5f, u(rng) * 2.5f};
        a.rotation = math::Quat::fromEuler(u(rng) * 3.0f, u(rng) * 3.0f, u(rng) * 3.0f);
        RigidBody b{};
        b.collider = Collider::makeBox({e(rng), e(rng), e(rng)});
        b.rotation = math::Quat::fromEuler(u(rng) * 3.0f, u(rng) * 3.0f, u(rng) * 3.0f);
        const bool query = SpatialQuery::overlapBox(a, b.position, b.collider.halfExtents, b.rotation);
        ContactManifold m{};
        const bool narrow = Narrowphase::collide(a, b, m);
        if (query != narrow) {
            // Only allowed at (near) contact: the narrowphase may drop zero-depth contacts.
            if (!(narrow == false && (m.pointCount == 0))) ++disagreements;
            else {
                // Verify the disagreement is a touching configuration.
                RigidBody grown = b;
                grown.collider.halfExtents = b.collider.halfExtents * 0.98f;
                if (SpatialQuery::overlapBox(a, grown.position, grown.collider.halfExtents, grown.rotation)) ++disagreements;
            }
        }
        overlaps += query ? 1 : 0;
    }
    AGI_EXPECT(disagreements == 0);
    AGI_EXPECT(overlaps > 3000);
}

void testShapeCastGeometry() {
    PhysicsWorld world{};
    const BodyHandle ground = world.createBody(BodyType::Static, Collider::makeBox({10.0f, 0.5f, 10.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    const BodyHandle ball   = world.createBody(BodyType::Static, Collider::makeSphere(1.0f), PhysicsMaterial::stone(), {6.0f, 1.0f, 0.0f});
    const BodyHandle wall   = world.createBody(BodyType::Static, Collider::makeBox({0.005f, 3.0f, 3.0f}), PhysicsMaterial::stone(), {-6.0f, 3.0f, 0.0f});
    world.updateBroadphase();

    // Sphere dropped on the floor: contact after 5 - 0.5 = 4.5 m.
    ShapeCastHit h = world.sphereCast({0.0f, 5.0f, 0.0f}, 0.5f, {0.0f, -1.0f, 0.0f}, 20.0f);
    AGI_EXPECT(h.hit && h.body == ground && !h.startPenetrating);
    AGI_EXPECT(h.distance <= 4.5f && h.distance > 4.5f - 1.0e-3f);
    AGI_EXPECT(std::fabs(h.normal.y - 1.0f) < 1.0e-4f && std::fabs(h.point.y) < 1.0e-3f);
    // Upright capsule (character) walking into the ball: centres 1.3 + 1.0 apart at contact.
    const Capsule character = Capsule::upright({0.0f, 1.0f, 0.0f}, 0.5f, 0.3f);
    h = world.capsuleCast(character, {1.0f, 0.0f, 0.0f}, 10.0f);
    AGI_EXPECT(h.hit && h.body == ball);
    AGI_EXPECT(h.distance <= 6.0f - 1.3f && h.distance > 6.0f - 1.3f - 1.0e-3f);
    AGI_EXPECT(h.normal.x < -0.999f);
    // Fast thin-wall crossing in one cast: no tunnelling for queries.
    h = world.sphereCast({0.0f, 2.0f, 0.0f}, 0.05f, {-1.0f, 0.0f, 0.0f}, 100.0f);
    AGI_EXPECT(h.hit && h.body == wall && std::fabs(h.distance - (6.0f - 0.005f - 0.05f)) < 1.0e-3f);
    // Moving away / too short.
    AGI_EXPECT(!world.sphereCast({0.0f, 5.0f, 0.0f}, 0.5f, {0.0f, 1.0f, 0.0f}, 20.0f).hit);
    AGI_EXPECT(!world.sphereCast({0.0f, 5.0f, 0.0f}, 0.5f, {0.0f, -1.0f, 0.0f}, 4.0f).hit);
    // Start penetrating: distance 0, flagged.
    h = world.capsuleCast(Capsule::upright({0.0f, 0.4f, 0.0f}, 0.5f, 0.3f), {1.0f, 0.0f, 0.0f}, 1.0f);
    AGI_EXPECT(h.hit && h.distance == 0.0f && h.startPenetrating && h.body == ground);
    // Resting exactly on the floor: hit at 0 but not penetrating (ground probe).
    h = world.sphereCast({0.0f, 0.5f, 0.0f}, 0.5f, {0.0f, -1.0f, 0.0f}, 0.1f);
    AGI_EXPECT(h.hit && h.distance == 0.0f && !h.startPenetrating);
    // Filtering out the ground lets the probe pass.
    QueryFilter noStatic{};
    noStatic.bodyTypes = kQueryDynamic;
    AGI_EXPECT(!world.sphereCast({0.0f, 5.0f, 0.0f}, 0.5f, {0.0f, -1.0f, 0.0f}, 20.0f, noStatic).hit);
}

void testSteadyStateDoesNotAllocate() {
    PhysicsConfig cfg{};
    PhysicsWorld world{cfg};
    world.createBody(BodyType::Static, Collider::makeBox({20.0f, 0.5f, 20.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    std::mt19937_64 rng(0xA61E040AULL);
    std::uniform_real_distribution<f32> u(-1.0f, 1.0f);
    for (int i = 0; i < 300; ++i) {
        world.createBody(BodyType::Dynamic, randomCollider(rng), PhysicsMaterial::wood(), {u(rng) * 15.0f, 1.0f + 0.5f * static_cast<f32>(i % 10), u(rng) * 15.0f});
    }
    std::vector<BodyHandle> out;
    out.reserve(4096);
    if constexpr (MemoryTracker::isEnabled()) {
        // Queries never allocate (fixed traversal stacks, caller-owned output),
        // even while the pile is still settling.
        u64 queryAllocs = 0;
        for (int s = 0; s < 120; ++s) {
            world.stepFixed(1.0f / 120.0f);
            const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
            (void)world.raycast({u(rng) * 10.0f, 10.0f, u(rng) * 10.0f}, {0.0f, -1.0f, 0.0f});
            (void)world.overlapSphere({u(rng) * 10.0f, 1.0f, u(rng) * 10.0f}, 3.0f, out);
            (void)world.capsuleCast(Capsule::upright({u(rng) * 10.0f, 3.0f, u(rng) * 10.0f}, 0.5f, 0.3f), {1.0f, -0.2f, 0.0f}, 5.0f);
            queryAllocs += MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
        }
        AGI_EXPECT(queryAllocs == 0u);
        // Steps: once the contact count has peaked (pile settled), the tree
        // updates, pair keys and manifolds reuse their capacity.
        for (int s = 0; s < 900; ++s) world.stepFixed(1.0f / 120.0f);
        const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
        for (int s = 0; s < 240; ++s) world.stepFixed(1.0f / 120.0f);
        const CpuMemoryDelta d = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
        AGI_EXPECT(d.allocations == 0u);
        if (d.allocations != 0u || queryAllocs != 0u) {
            std::cerr << "steady-state allocations: steps " << d.allocations << ", queries " << queryAllocs << '\n';
        }
    }
}

} // namespace

int main() {
    testTreeRandomOperations();
    testTreeRebuildKeepsProxiesAndImprovesQuality();
    testTreeSortedInsertionStaysBalanced();
    testTreeRaycastMatchesSlabReference();
    testTreeInfiniteBounds();
    testBroadphaseMatchesOracleUnderChanges();
    testBroadphaseNonFiniteAndHuge();
    testTreeAndBruteForceTrajectoriesIdentical();
    testCollisionFilteringSeparatesLayers();
    testOpenWorldScaleAgainstOracle();
    testStaticTreeRebuildAfterBulkLoad();
    testQueriesMatchBruteForce();
    testQueriesSeeTeleportDestroyAndReuse();
    testInvalidQueries();
    testSegmentBoxDistanceAgainstSampling();
    testBoxOverlapAgreesWithNarrowphase();
    testShapeCastGeometry();
    testSteadyStateDoesNotAllocate();

    if (g_failures == 0) {
        std::cout << "[PASS] Spatial physics tests passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " spatial physics expectation(s) failed.\n";
    return 1;
}
