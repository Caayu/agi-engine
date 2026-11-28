// v0.3 data-foundation tests: generational storage, handle invalidation,
// physics/scene identity and change-driven synchronization.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <string>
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

struct TestTag;
using TestHandle = Handle<TestTag>;
template <u32 kMaxGen = 0xFFFFFFFFu>
using TestMap = SlotMap<int, TestTag, kMaxGen>;

// ---------------------------------------------------------------------------
// D01/D02: SlotMap
// ---------------------------------------------------------------------------
void testHandleRepresentation() {
    const TestHandle null{};
    AGI_EXPECT(null.isNull() && !null);
    AGI_EXPECT(null.index == TestHandle::kInvalidIndex && null.generation == 0u);
    const TestHandle h{7u, 9u};
    AGI_EXPECT(TestHandle::fromBits(h.bits()) == h);
    AGI_EXPECT(h.bits() == ((u64{9} << 32u) | 7u));
    static_assert(sizeof(TestHandle) == 8u, "handle must stay 64-bit");
    static_assert(sizeof(EntityHandle) == 8u && sizeof(BodyHandle) == 8u, "handles are 64-bit");
}

void testCreateDestroyReuse() {
    TestMap<> map;
    AGI_EXPECT(map.empty() && map.capacityBytes() == 0u);
    AGI_EXPECT(map.get(TestHandle{}) == nullptr);
    AGI_EXPECT(!map.erase(TestHandle{}));

    const TestHandle a = map.insert(10);
    const TestHandle b = map.insert(20);
    AGI_EXPECT(a.generation == 1u && b.generation == 1u && a.index == 0u && b.index == 1u);
    AGI_EXPECT(*map.get(a) == 10 && *map.get(b) == 20);

    AGI_EXPECT(map.erase(a));
    AGI_EXPECT(!map.contains(a) && map.get(a) == nullptr);
    AGI_EXPECT(!map.erase(a)); // double erase is rejected, nothing changes
    AGI_EXPECT(*map.get(b) == 20 && map.size() == 1u);

    const TestHandle c = map.insert(30); // LIFO reuse of slot 0
    AGI_EXPECT(c.index == a.index && c.generation == 3u);
    AGI_EXPECT(map.get(a) == nullptr); // stale handle never sees the new occupant
    AGI_EXPECT(*map.get(c) == 30);
    AGI_EXPECT(map.slotCount() == 2u && map.validateInvariants());
}

void testInvalidAndForgedHandles() {
    TestMap<> map;
    const TestHandle a = map.insert(1);
    map.insert(2);
    AGI_EXPECT(map.get(TestHandle{a.index, 0u}) == nullptr);         // generation 0
    AGI_EXPECT(map.get(TestHandle{a.index, 2u}) == nullptr);         // even = free generation
    AGI_EXPECT(map.get(TestHandle{a.index, 5u}) == nullptr);         // future generation
    AGI_EXPECT(map.get(TestHandle{1000u, 1u}) == nullptr);           // out of range
    AGI_EXPECT(map.get(TestHandle{TestHandle::kInvalidIndex, 1u}) == nullptr);
    map.erase(a);
    // The freed slot holds an even generation and a free-list link in `dense`;
    // a forged even handle must not read through that link.
    AGI_EXPECT(map.get(TestHandle{a.index, 2u}) == nullptr);
    AGI_EXPECT(map.denseIndexOf(TestHandle{a.index, 2u}) == TestMap<>::kNoSlot);
}

void testRemoveFirstMiddleLast() {
    for (int which = 0; which < 3; ++which) {
        TestMap<> map;
        std::vector<TestHandle> h;
        for (int i = 0; i < 5; ++i) h.push_back(map.insert(i * 100));
        const usize victim = which == 0 ? 0u : (which == 1 ? 2u : 4u);
        AGI_EXPECT(map.erase(h[victim]));
        AGI_EXPECT(map.size() == 4u && map.validateInvariants());
        for (usize i = 0; i < h.size(); ++i) {
            if (i == victim) {
                AGI_EXPECT(map.get(h[i]) == nullptr);
            } else {
                AGI_EXPECT(map.get(h[i]) != nullptr && *map.get(h[i]) == static_cast<int>(i) * 100);
            }
        }
        // handleAt() must round-trip after the swap-and-pop.
        for (usize d = 0; d < map.size(); ++d) {
            AGI_EXPECT(map.get(map.handleAt(d)) == &map.atDense(d));
        }
    }
    TestMap<> single;
    const TestHandle only = single.insert(7);
    AGI_EXPECT(single.erase(only) && single.empty() && single.validateInvariants());
}

void testGrowthKeepsValues() {
    TestMap<> map;
    std::vector<TestHandle> handles;
    for (int i = 0; i < 100000; ++i) handles.push_back(map.insert(i));
    bool ok = true;
    for (int i = 0; i < 100000; ++i) ok &= map.get(handles[static_cast<usize>(i)]) != nullptr && *map.get(handles[static_cast<usize>(i)]) == i;
    AGI_EXPECT(ok);
    AGI_EXPECT(map.validateInvariants());
    // Capacity bookkeeping is predictable: >= 16 bytes per live element (int + u32 + slot).
    AGI_EXPECT(map.capacityBytes() >= 100000u * (sizeof(int) + 4u + 8u));
}

void testRepeatedCyclesAreBounded() {
    TestMap<> map;
    std::vector<TestHandle> live;
    for (int i = 0; i < 64; ++i) live.push_back(map.insert(i));
    const usize slotsBefore = map.slotCount();
    const usize bytesBefore = map.capacityBytes();
    for (int cycle = 0; cycle < 200000; ++cycle) {
        const usize at = static_cast<usize>(cycle * 7) % live.size();
        AGI_EXPECT(map.erase(live[at]));
        live[at] = map.insert(cycle);
    }
    // Monotonic churn must not grow the slot table or the arrays.
    AGI_EXPECT(map.slotCount() == slotsBefore);
    AGI_EXPECT(map.capacityBytes() == bytesBefore);
    AGI_EXPECT(map.size() == 64u && map.validateInvariants());
}

void testRandomOperationsAgainstOracle() {
    TestMap<> map;
    std::map<u64, int> oracle;      // live handle bits -> value
    std::vector<TestHandle> everIssued;
    std::mt19937_64 rng(0xA61E0301ULL);
    for (int op = 0; op < 60000; ++op) {
        const u32 kind = static_cast<u32>(rng() % 10u);
        if (kind < 4u || oracle.empty()) {
            const int v = static_cast<int>(rng() & 0x7FFFFFFF);
            const TestHandle h = map.insert(v);
            AGI_EXPECT(oracle.find(h.bits()) == oracle.end());
            oracle[h.bits()] = v;
            everIssued.push_back(h);
        } else if (kind < 7u) {
            auto it = oracle.begin();
            std::advance(it, static_cast<long>(rng() % oracle.size()));
            AGI_EXPECT(map.erase(TestHandle::fromBits(it->first)));
            oracle.erase(it);
        } else if (kind < 9u) {
            // Probe an arbitrary handle ever issued (live or stale).
            const TestHandle h = everIssued[static_cast<usize>(rng() % everIssued.size())];
            const auto it = oracle.find(h.bits());
            const int* got = map.get(h);
            AGI_EXPECT((it == oracle.end()) == (got == nullptr));
            if (got && it != oracle.end()) AGI_EXPECT(*got == it->second);
            if (it == oracle.end()) AGI_EXPECT(!map.erase(h));
        } else if (op % 997 == 0) {
            map.clear();
            oracle.clear();
        }
        if (op % 4096 == 0) AGI_EXPECT(map.validateInvariants());
    }
    AGI_EXPECT(map.size() == oracle.size());
    for (const auto& [bits, value] : oracle) {
        const int* got = map.get(TestHandle::fromBits(bits));
        AGI_EXPECT(got != nullptr && *got == value);
    }
    for (const TestHandle h : everIssued) {
        AGI_EXPECT(map.contains(h) == (oracle.count(h.bits()) == 1u));
    }
    AGI_EXPECT(map.validateInvariants());
}

void testGenerationRetirement() {
    // kMaxGeneration = 5: live generations 1, 3, 5, then the slot retires.
    TestMap<5u> map;
    TestHandle h = map.insert(1);
    std::vector<TestHandle> old;
    for (int i = 0; i < 2; ++i) {
        old.push_back(h);
        map.erase(h);
        h = map.insert(2 + i);
        AGI_EXPECT(h.index == 0u);
    }
    AGI_EXPECT(h.generation == 5u);
    old.push_back(h);
    AGI_EXPECT(map.erase(h));
    AGI_EXPECT(map.retiredSlotCount() == 1u && map.freeSlotCount() == 0u);
    const TestHandle next = map.insert(99);
    AGI_EXPECT(next.index == 1u && next.generation == 1u); // retired slot is not reused
    for (const TestHandle o : old) AGI_EXPECT(map.get(o) == nullptr);
    AGI_EXPECT(map.validateInvariants());

    // Default limit wraps 0xFFFFFFFF -> 0 on retirement; 0 never validates.
    SlotMap<int, TestTag> big;
    const TestHandle forged{0u, 0u};
    const TestHandle live = big.insert(5);
    AGI_EXPECT(big.get(forged) == nullptr && big.get(live) != nullptr);
}

void testClearInvalidatesAll() {
    TestMap<> map;
    std::vector<TestHandle> hs;
    for (int i = 0; i < 10; ++i) hs.push_back(map.insert(i));
    map.clear();
    AGI_EXPECT(map.empty() && map.validateInvariants());
    for (const TestHandle h : hs) AGI_EXPECT(map.get(h) == nullptr);
    const TestHandle again = map.insert(42);
    AGI_EXPECT(again.generation == 3u && *map.get(again) == 42);
}

// ---------------------------------------------------------------------------
// Scene and PhysicsWorld identity
// ---------------------------------------------------------------------------
void testSceneHandles() {
    Scene scene;
    const EntityHandle a = scene.createEntity("A");
    const EntityHandle b = scene.createEntity("B");
    const EntityHandle c = scene.createEntity("C");
    scene.get(b)->transform.position = {2.0f, 0.0f, 0.0f};
    AGI_EXPECT(scene.destroyEntity(a));
    AGI_EXPECT(!scene.destroyEntity(a));
    AGI_EXPECT(!scene.isAlive(a) && scene.get(a) == nullptr);
    AGI_EXPECT(scene.get(b)->name == "B" && scene.get(b)->transform.position.x == 2.0f);
    AGI_EXPECT(scene.get(c)->name == "C");
    AGI_EXPECT(scene.findHandleByName("C") == c);
    AGI_EXPECT(scene.findHandleByName("A").isNull());
    const EntityHandle d = scene.createEntity("D");
    AGI_EXPECT(d.index == a.index && d != a && scene.get(a) == nullptr);
    AGI_EXPECT(scene.entityCount() == 3u && scene.entityStore().validateInvariants());
    scene.clearEntities();
    AGI_EXPECT(scene.get(b) == nullptr && scene.get(d) == nullptr && scene.entityCount() == 0u);
}

void testPhysicsHandles() {
    PhysicsWorld world;
    const BodyHandle floor = world.createBody(BodyType::Static, Collider::makeBox({10, 0.5f, 10}), PhysicsMaterial::stone(), {0, -0.5f, 0});
    std::vector<BodyHandle> boxes;
    for (int i = 0; i < 5; ++i) {
        boxes.push_back(world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(),
                                         {static_cast<f32>(i) * 2.0f, 2.0f, 0.0f}));
    }
    AGI_EXPECT(world.removeBody(boxes[0]) && world.removeBody(boxes[2]) && world.removeBody(boxes[4]));
    AGI_EXPECT(!world.removeBody(boxes[2]));
    AGI_EXPECT(world.getBody(boxes[2]) == nullptr && world.getBodyMut(boxes[4]) == nullptr);
    AGI_EXPECT(world.getBody(boxes[1])->position.x == 2.0f && world.getBody(boxes[3])->position.x == 6.0f);
    AGI_EXPECT(world.getBody(floor)->type == BodyType::Static);
    AGI_EXPECT(!world.teleportBody(boxes[0], {}, math::Quat::identity()));
    AGI_EXPECT(!world.setLinkedEntity(boxes[0], {}));
    for (int s = 0; s < 30; ++s) world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(world.bodyCount() == 3u && world.bodyStore().validateInvariants());
    const RaycastHit hit = world.raycast({6.0f, 10.0f, 0.0f}, {0, -1, 0});
    AGI_EXPECT(hit.hit && hit.body == boxes[3]);
    const RaycastHit ignored = world.raycast({6.0f, 10.0f, 0.0f}, {0, -1, 0}, 200.0f, boxes[3]);
    AGI_EXPECT(ignored.hit && ignored.body == floor);
    world.clear();
    AGI_EXPECT(world.getBody(floor) == nullptr && world.getBody(boxes[1]) == nullptr);
}

// A body created in a reused slot at the same place must not warm start from
// the impulses of the removed body (generation mismatch in the cache).
void testWarmStartCacheRejectsReusedSlot() {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    PhysicsWorld world{cfg};
    world.createBody(BodyType::Static, Collider::makeBox({5, 0.5f, 5}), PhysicsMaterial::stone(), {0, -0.5f, 0});
    const BodyHandle box = world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(), {0, 0.5f, 0});
    for (int s = 0; s < 60; ++s) world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(world.lastStepStats().manifolds == 1u && world.lastStepStats().warmStartedManifolds == 1u);
    const math::Vec3 pos = world.getBody(box)->position;
    AGI_EXPECT(world.removeBody(box));
    const BodyHandle reused = world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(), pos);
    AGI_EXPECT(reused.index == box.index && reused.generation != box.generation);
    world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(world.lastStepStats().manifolds == 1u);
    AGI_EXPECT(world.lastStepStats().warmStartedManifolds == 0u);
    world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(world.lastStepStats().warmStartedManifolds == 1u); // its own cache from now on
}

// ---------------------------------------------------------------------------
// D03: change-driven synchronization
// ---------------------------------------------------------------------------
struct LinkedWorld {
    Scene scene;
    PhysicsWorld world;
    std::vector<EntityHandle> entities;
    std::vector<BodyHandle> bodies;
};

bool poseMatches(const Scene& scene, const PhysicsWorld& world, BodyHandle h) {
    const RigidBody* b = world.getBody(h);
    if (!b || b->linkedEntity.isNull()) return true;
    const Entity* e = scene.get(b->linkedEntity);
    if (!e) return true;
    return e->transform.position.x == b->position.x && e->transform.position.y == b->position.y &&
           e->transform.position.z == b->position.z && e->transform.rotation.x == b->rotation.x &&
           e->transform.rotation.y == b->rotation.y && e->transform.rotation.z == b->rotation.z &&
           e->transform.rotation.w == b->rotation.w;
}

bool allLinkedMatch(const Scene& scene, const PhysicsWorld& world) {
    for (usize i = 0; i < world.bodyCount(); ++i) {
        if (!poseMatches(scene, world, world.bodyHandleAt(i))) return false;
    }
    return true;
}

void testSyncTypesAndStates() {
    PhysicsWorld world;
    Scene scene;
    const EntityHandle eStatic = scene.createEntity("static");
    const EntityHandle eKin    = scene.createEntity("kinematic");
    const EntityHandle eDyn    = scene.createEntity("dynamic");
    const BodyHandle bStatic = world.createBody(BodyType::Static, Collider::makeBox({5, 0.5f, 5}), PhysicsMaterial::stone(), {0, -0.5f, 0}, math::Quat::identity(), eStatic);
    const BodyHandle bKin    = world.createBody(BodyType::Kinematic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(), {8, 3, 0}, math::Quat::identity(), eKin);
    const BodyHandle bDyn    = world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(), {0, 0.6f, 0}, math::Quat::identity(), eDyn);

    // Creation publishes initial poses.
    PhysicsSyncStats s = world.syncToScene(scene);
    AGI_EXPECT(s.applied == 3u && allLinkedMatch(scene, world));
    s = world.syncToScene(scene);
    AGI_EXPECT(s.applied == 0u && s.inspected == 0u); // nothing changed

    // Kinematic with velocity moves and is synced.
    world.getBodyMut(bKin)->linearVelocity = {1, 0, 0};
    world.stepFixed(1.0f / 60.0f);
    s = world.syncToScene(scene);
    AGI_EXPECT(allLinkedMatch(scene, world));
    AGI_EXPECT(scene.get(eKin)->transform.position.x > 8.0f);

    // Let the dynamic box fall asleep; sleeping bodies stop producing changes.
    for (int i = 0; i < 400 && !world.getBody(bDyn)->isSleeping; ++i) world.stepFixed(1.0f / 120.0f);
    AGI_EXPECT(world.getBody(bDyn)->isSleeping);
    world.syncToScene(scene);
    AGI_EXPECT(allLinkedMatch(scene, world));
    world.getBodyMut(bKin)->linearVelocity = {};
    world.syncToScene(scene);
    world.stepFixed(1.0f / 120.0f);
    s = world.syncToScene(scene);
    AGI_EXPECT(s.applied == 1u); // only the (stopped) kinematic body is still integrated

    // Teleporting a sleeping body is synced (sleeping != unchanged) and wakes it.
    AGI_EXPECT(world.teleportBody(bDyn, {3, 4, 5}, math::Quat::fromAxisAngle({0, 1, 0}, 0.5f)));
    AGI_EXPECT(!world.getBody(bDyn)->isSleeping);
    s = world.syncToScene(scene);
    AGI_EXPECT(scene.get(eDyn)->transform.position.x == 3.0f && allLinkedMatch(scene, world));

    // Static teleport.
    world.teleportBody(bStatic, {0, -1.0f, 0}, math::Quat::identity());
    world.syncToScene(scene);
    AGI_EXPECT(scene.get(eStatic)->transform.position.y == -1.0f);

    // Multiple changes in one tick: one application with the final pose.
    world.teleportBody(bStatic, {1, -1, 0}, math::Quat::identity());
    world.teleportBody(bStatic, {2, -1, 0}, math::Quat::identity());
    world.getBodyMut(bStatic)->position.x = 3.0f;
    s = world.syncToScene(scene);
    AGI_EXPECT(s.applied == 1u && s.inspected == 1u && scene.get(eStatic)->transform.position.x == 3.0f);

    // Unlink: the entity keeps its last pose and is no longer written.
    AGI_EXPECT(world.setLinkedEntity(bStatic, {}));
    world.teleportBody(bStatic, {9, 9, 9}, math::Quat::identity());
    world.syncToScene(scene);
    AGI_EXPECT(scene.get(eStatic)->transform.position.x == 3.0f);
    // Relink publishes the current pose immediately.
    world.setLinkedEntity(bStatic, eStatic);
    world.syncToScene(scene);
    AGI_EXPECT(scene.get(eStatic)->transform.position.x == 9.0f);

    // Entity destroyed: the stale link is detected and cleared.
    AGI_EXPECT(scene.destroyEntity(eDyn));
    const EntityHandle intruder = scene.createEntity("reuses slot");
    AGI_EXPECT(intruder.index == eDyn.index);
    world.teleportBody(bDyn, {0, 5, 0}, math::Quat::identity());
    s = world.syncToScene(scene);
    AGI_EXPECT(s.staleLinks == 1u && world.getBody(bDyn)->linkedEntity.isNull());
    AGI_EXPECT(scene.get(intruder)->transform.position.y == 0.0f); // never written through the stale link

    // Body removed after being marked: entry skipped, nothing written.
    world.teleportBody(bKin, {50, 0, 0}, math::Quat::identity());
    world.removeBody(bKin);
    s = world.syncToScene(scene);
    AGI_EXPECT(s.applied == 0u && scene.get(eKin)->transform.position.x < 50.0f);
}

void testSyncCcdAndSubsteps() {
    PhysicsConfig cfg{};
    cfg.gravity = {};
    PhysicsWorld world{cfg};
    Scene scene;
    const EntityHandle e = scene.createEntity("bullet");
    const BodyHandle b = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.05f), PhysicsMaterial::metal(), {}, math::Quat::identity(), e);
    world.getBodyMut(b)->linearVelocity = {300, 0, 0};
    world.syncToScene(scene);
    world.step(1.0f / 30.0f); // several fixed steps, each with CCD substeps
    AGI_EXPECT(world.lastStepStats().ccdSubSteps > 1u);
    const PhysicsSyncStats s = world.syncToScene(scene);
    AGI_EXPECT(s.applied == 1u && allLinkedMatch(scene, world));
}

// Random operations: after every sync, incremental and full sync agree exactly.
void testSyncEquivalenceRandom() {
    std::mt19937_64 rng(0xA61E0304ULL);
    PhysicsConfig cfg{};
    PhysicsWorld world{cfg};
    Scene scene;     // receives incremental sync
    Scene mirror;    // receives full sync
    std::vector<BodyHandle> bodies;
    std::vector<std::pair<EntityHandle, EntityHandle>> links; // scene, mirror (same creation order)
    world.createBody(BodyType::Static, Collider::makeBox({30, 0.5f, 30}), PhysicsMaterial::stone(), {0, -0.5f, 0});
    std::uniform_real_distribution<f32> pos(-6.0f, 6.0f);

    auto spawn = [&] {
        const EntityHandle es = scene.createEntity();
        const EntityHandle em = mirror.createEntity();
        AGI_EXPECT(es == em); // identical histories produce identical handles
        const u32 kind = static_cast<u32>(rng() % 3u);
        const BodyType type = kind == 0 ? BodyType::Dynamic : (kind == 1 ? BodyType::Kinematic : BodyType::Static);
        const BodyHandle b = world.createBody(type, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::wood(),
                                              {pos(rng), 1.0f + std::fabs(pos(rng)), pos(rng)}, math::Quat::identity(), es);
        if (type == BodyType::Kinematic) world.getBodyMut(b)->linearVelocity = {pos(rng) * 0.1f, 0, 0};
        bodies.push_back(b);
    };
    for (int i = 0; i < 40; ++i) spawn();

    for (int op = 0; op < 3000; ++op) {
        const u32 kind = static_cast<u32>(rng() % 12u);
        if (kind < 4u) {
            world.stepFixed(1.0f / 120.0f);
        } else if (kind == 4u) {
            spawn();
        } else if (kind == 5u && !bodies.empty()) {
            const usize at = static_cast<usize>(rng() % bodies.size());
            world.removeBody(bodies[at]);
            bodies[at] = bodies.back();
            bodies.pop_back();
        } else if (kind == 6u && !bodies.empty()) {
            const BodyHandle b = bodies[static_cast<usize>(rng() % bodies.size())];
            world.teleportBody(b, {pos(rng), 3.0f, pos(rng)}, math::Quat::fromAxisAngle({0, 1, 0}, pos(rng)));
        } else if (kind == 7u && !bodies.empty()) {
            if (RigidBody* r = world.getBodyMut(bodies[static_cast<usize>(rng() % bodies.size())])) {
                r->position.z += 0.25f; // external edit through a fresh mutable acquisition
            }
        } else if (kind == 8u && scene.entityCount() > 0u) {
            const usize at = static_cast<usize>(rng() % scene.entityCount());
            const EntityHandle victim = scene.handleAt(at);
            AGI_EXPECT(mirror.destroyEntity(victim) && scene.destroyEntity(victim));
        } else if (kind == 9u && !bodies.empty()) {
            world.setLinkedEntity(bodies[static_cast<usize>(rng() % bodies.size())], {});
        } else {
            const PhysicsSyncStats inc = world.syncToScene(scene);
            AGI_EXPECT(inc.applied <= inc.inspected);
            PhysicsWorld& w = world;
            w.syncToSceneFull(mirror);
            AGI_EXPECT(allLinkedMatch(scene, world));
            // Both scenes hold identical transforms for every entity.
            bool same = scene.entityCount() == mirror.entityCount();
            for (usize i = 0; same && i < scene.entityCount(); ++i) {
                const EntityHandle h = scene.handleAt(i);
                const Entity* a = scene.get(h);
                const Entity* m = mirror.get(h);
                same = m && a->transform.position.x == m->transform.position.x &&
                       a->transform.position.y == m->transform.position.y &&
                       a->transform.position.z == m->transform.position.z &&
                       a->transform.rotation.w == m->transform.rotation.w;
            }
            AGI_EXPECT(same);
            // Full sync on the mirror cleared the change list; the next
            // incremental sync must see nothing until something changes.
            AGI_EXPECT(world.pendingPoseChanges() == 0u);
            world.markAllPosesDirty();
            world.syncToScene(scene);
        }
    }
    AGI_EXPECT(world.bodyStore().validateInvariants() && scene.entityStore().validateInvariants());
}

// Change tracking storage stays bounded under create/remove churn without sync.
void testDirtyListBoundedWithoutSync() {
    PhysicsWorld world;
    std::vector<BodyHandle> live;
    for (int i = 0; i < 32; ++i) live.push_back(world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::wood(), {static_cast<f32>(i) * 3.0f, 0, 0}));
    for (int cycle = 0; cycle < 100000; ++cycle) {
        const usize at = static_cast<usize>(cycle) % live.size();
        world.removeBody(live[at]);
        live[at] = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::wood(), {static_cast<f32>(at) * 3.0f, 0, 0});
    }
    // Capacity is reserved geometrically from 2 * slots + 16, so it stays below 4 * slots + 32.
    AGI_EXPECT(world.pendingPoseChanges() < 4u * world.bodyStore().slotCount() + 32u);
    AGI_EXPECT(world.bodyStore().slotCount() == 32u);
}

// ---------------------------------------------------------------------------
// D04: steady-state heap allocations. Counters exist only when profiling hooks
// are compiled in (Debug/Release/Profiling); Distribution reports 0 because
// the counter is disabled, so the check is skipped there, not passed.
// ---------------------------------------------------------------------------
u64 allocationsDuring(const std::function<void()>& fn) {
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    fn();
    return MemoryTracker::diff(before, MemoryTracker::captureSnapshot()).allocations;
}

void testZeroAllocationSteadyState() {
    if constexpr (!kProfilingEnabled) {
        std::cout << "[SKIP] allocation counters disabled in this configuration\n";
        return;
    }
    // Box-box face clipping: the path that used six heap vectors per contact.
    std::mt19937_64 rng(0xA61E0305ULL);
    std::uniform_real_distribution<f32> u(-0.35f, 0.35f);
    std::vector<std::pair<RigidBody, RigidBody>> pairs(512);
    for (auto& [a, b] : pairs) {
        a.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
        b.collider = Collider::makeBox({0.5f, 0.5f, 0.5f});
        a.rotation = math::Quat::fromEuler(u(rng), u(rng), u(rng));
        b.position = {u(rng) * 0.3f, 0.94f, u(rng) * 0.3f};
        b.rotation = math::Quat::fromEuler(u(rng) * 0.1f, u(rng), 0.0f);
    }
    u32 points = 0;
    const u64 narrowAllocs = allocationsDuring([&] {
        ContactManifold m{};
        for (const auto& [a, b] : pairs) {
            if (Narrowphase::collide(a, b, m)) points += m.pointCount;
        }
    });
    AGI_EXPECT(points > 512u);
    AGI_EXPECT(narrowAllocs == 0u);

    // Full world: after warmup (capacities settled) a step allocates nothing.
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    PhysicsWorld world{cfg};
    world.createBody(BodyType::Static, Collider::makeBox({25.0f, 0.5f, 25.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    for (int row = 0; row < 8; ++row) {
        for (int i = 0; i < 8 - row; ++i) {
            world.createBody(BodyType::Dynamic, (i % 2) ? Collider::makeSphere(0.5f) : Collider::makeBox({0.5f, 0.5f, 0.5f}),
                             PhysicsMaterial::wood(), {static_cast<f32>(i) * 1.04f - 3.5f + 0.52f * static_cast<f32>(row), 0.5f + static_cast<f32>(row), 0.0f});
        }
    }
    Scene scene;
    for (int s = 0; s < 120; ++s) world.stepFixed(1.0f / 120.0f);
    u64 worstStep = 0;
    for (int s = 0; s < 240; ++s) {
        worstStep = std::max(worstStep, allocationsDuring([&] { world.stepFixed(1.0f / 120.0f); }));
    }
    AGI_EXPECT(worstStep == 0u);
    AGI_EXPECT(allocationsDuring([&] { world.syncToScene(scene); }) == 0u);
    AGI_EXPECT(Narrowphase::clipCapacityOverflowCount() == 0u);
}

} // namespace

int main() {
    testHandleRepresentation();
    testCreateDestroyReuse();
    testInvalidAndForgedHandles();
    testRemoveFirstMiddleLast();
    testGrowthKeepsValues();
    testRepeatedCyclesAreBounded();
    testRandomOperationsAgainstOracle();
    testGenerationRetirement();
    testClearInvalidatesAll();
    testSceneHandles();
    testPhysicsHandles();
    testWarmStartCacheRejectsReusedSlot();
    testSyncTypesAndStates();
    testSyncCcdAndSubsteps();
    testSyncEquivalenceRandom();
    testDirtyListBoundedWithoutSync();
    testZeroAllocationSteadyState();
    std::cout << "sizeof(Entity)=" << sizeof(Entity) << " sizeof(RigidBody)=" << sizeof(RigidBody)
              << " sizeof(EntityHandle)=" << sizeof(EntityHandle) << '\n';
    if (g_failures == 0) {
        std::cout << "[PASS] Data foundation tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " failure(s)\n";
    return 1;
}
