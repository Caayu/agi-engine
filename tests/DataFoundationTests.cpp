// v0.3 data-foundation tests: generational storage, handle invalidation,
// physics/scene identity and change-driven synchronization.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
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

// v0.5.1 (assessment finding P2-03). clear() releases every live slot the
// same way erase() does: the generation advances, the slot goes back to the
// free list, and nothing issued before the clear can resolve again, whatever
// is created afterwards in the same storage. (The finding described a
// clear() that dropped the slot table and restarted generations at 1; that
// is not what this container does, and these tests keep it that way.)
void testClearNeverAliasesOldHandles() {
    // Reuse after clear: same slots, later generations.
    {
        TestMap<> map;
        std::vector<TestHandle> old;
        for (int i = 0; i < 8; ++i) old.push_back(map.insert(i));
        const usize slotsBefore = map.slotCount();
        map.clear();
        AGI_EXPECT(map.freeSlotCount() == 8u && map.slotCount() == slotsBefore && map.validateInvariants());
        std::vector<TestHandle> fresh;
        for (int i = 0; i < 8; ++i) fresh.push_back(map.insert(100 + i));
        AGI_EXPECT(map.slotCount() == slotsBefore); // the storage was reused, not regrown
        for (const TestHandle f : fresh) {
            AGI_EXPECT(f.generation == 3u && map.get(f) != nullptr);
            for (const TestHandle o : old) AGI_EXPECT(f != o);
        }
        for (const TestHandle o : old) {
            AGI_EXPECT(!map.contains(o) && map.get(o) == nullptr && !map.erase(o));
            AGI_EXPECT(map.denseIndexOf(o) == TestMap<>::kNoSlot);
        }
        AGI_EXPECT(map.size() == 8u); // the failed erases removed nothing
    }
    // Many resets: a handle from any earlier epoch stays dead in every later one.
    {
        TestMap<> map;
        std::vector<TestHandle> everIssued;
        std::mt19937_64 rng(0xA61E0501ULL);
        bool ok = true;
        for (int epoch = 0; epoch < 64; ++epoch) {
            std::vector<TestHandle> live;
            const int count = 1 + static_cast<int>(rng() % 40u);
            for (int i = 0; i < count; ++i) live.push_back(map.insert(epoch * 1000 + i));
            // Some erases before the reset, so the free list has both kinds of entry.
            for (usize i = 0; i < live.size(); i += 3) {
                ok &= map.erase(live[i]);
                everIssued.push_back(live[i]);
                live[i] = TestHandle{};
            }
            for (const TestHandle old : everIssued) ok &= map.get(old) == nullptr;
            for (usize i = 0; i < live.size(); ++i) {
                if (live[i].isNull()) continue;
                const int* v = map.get(live[i]);
                ok &= v != nullptr && *v == epoch * 1000 + static_cast<int>(i);
                everIssued.push_back(live[i]);
            }
            map.clear();
            map.clear(); // clearing an empty map changes nothing
            ok &= map.empty() && map.validateInvariants();
        }
        AGI_EXPECT(ok);
        // Fill the storage once more: none of the 64 epochs' handles sees the new values.
        std::vector<TestHandle> last;
        const usize refill = map.slotCount() + 5u; // every reused slot and a few new ones
        for (usize i = 0; i < refill; ++i) last.push_back(map.insert(-1));
        bool dead = true, distinct = true;
        std::map<u64, int> issuedBits;
        for (const TestHandle old : everIssued) {
            dead &= map.get(old) == nullptr && !map.contains(old);
            distinct &= issuedBits.emplace(old.bits(), 0).second; // no identity was ever handed out twice
        }
        for (const TestHandle l : last) distinct &= issuedBits.emplace(l.bits(), 0).second;
        AGI_EXPECT(dead && distinct && map.validateInvariants());
    }
    // Retirement survives clear(): a slot at its last generation is retired
    // by the reset instead of wrapping back to a generation it already used.
    {
        TestMap<5u> map; // live generations 1, 3, 5
        std::vector<TestHandle> old;
        for (int round = 0; round < 3; ++round) {
            const TestHandle a = map.insert(round);
            const TestHandle b = map.insert(round + 10);
            AGI_EXPECT(a.generation == static_cast<u32>(2 * round + 1) && b.generation == a.generation);
            old.push_back(a);
            old.push_back(b);
            map.clear();
        }
        AGI_EXPECT(map.retiredSlotCount() == 2u && map.freeSlotCount() == 0u && map.validateInvariants());
        const TestHandle next = map.insert(99);
        AGI_EXPECT(next.index == 2u && next.generation == 1u); // a new slot: the retired ones are never reused
        for (const TestHandle o : old) AGI_EXPECT(map.get(o) == nullptr);
        AGI_EXPECT(map.get(TestHandle{0u, 0u}) == nullptr && map.get(TestHandle{0u, 6u}) == nullptr); // retired generation
        map.clear();
        AGI_EXPECT(map.retiredSlotCount() == 2u && map.freeSlotCount() == 1u && map.validateInvariants());
    }
}

// The same guarantee through the containers built on SlotMap: a handle kept
// across a reset never reaches whatever now lives in its slot.
void testResetsNeverAliasInSceneAndPhysics() {
    Scene scene;
    PhysicsWorld world;
    std::vector<EntityHandle> oldEntities;
    std::vector<BodyHandle> oldBodies;
    for (int cycle = 0; cycle < 4; ++cycle) {
        const EntityHandle eFloor = scene.createEntity("floor");
        const EntityHandle eBox   = scene.createEntity("box");
        const BodyHandle floor = world.createBody(BodyType::Static, Collider::makeBox({10, 0.5f, 10}), PhysicsMaterial::stone(),
                                                  {0, -0.5f, 0}, math::Quat::identity(), eFloor);
        const BodyHandle box   = world.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(),
                                                  {0, 0.5f, 0}, math::Quat::identity(), eBox);
        // The slots are the same in every cycle; the identities are not.
        AGI_EXPECT(eFloor.index <= 1u && eBox.index <= 1u && floor.index <= 1u && box.index <= 1u);
        for (const EntityHandle old : oldEntities) {
            AGI_EXPECT(old != eFloor && old != eBox && scene.get(old) == nullptr && !scene.isAlive(old) && !scene.destroyEntity(old));
        }
        for (const BodyHandle old : oldBodies) {
            AGI_EXPECT(old != floor && old != box);
            AGI_EXPECT(world.getBody(old) == nullptr && world.getBodyMut(old) == nullptr && !world.isAlive(old));
            AGI_EXPECT(!world.removeBody(old) && !world.teleportBody(old, {9, 9, 9}, math::Quat::identity()));
            AGI_EXPECT(!world.setCollisionFilter(old, CollisionFilter{0x2u, 0x0u}) && !world.setLinkedEntity(old, {}) && !world.wakeBody(old));
            AGI_EXPECT(!world.isGrounded(old));
            // A stale handle used as "ignore this body" ignores nothing.
            const RaycastHit hit = world.raycast({0.0f, 10.0f, 0.0f}, {0, -1, 0}, 200.0f, old);
            AGI_EXPECT(hit.hit && hit.body == box);
        }
        AGI_EXPECT(world.bodyCount() == 2u && scene.entityCount() == 2u); // the stale calls changed nothing
        AGI_EXPECT(world.getBody(box)->position.x == 0.0f && world.getBody(box)->filter == CollisionFilter{});

        // The first step after a reset starts cold: no impulse, no sleep and
        // no pending edit of the previous world reaches the new bodies.
        u32 warmAtFirstContact = 99u;
        for (int s = 0; s < 10 && warmAtFirstContact == 99u; ++s) {
            world.stepFixed(1.0f / 120.0f);
            AGI_EXPECT(world.lastStepStats().sleepingBodies == 0u && world.lastStepStats().wokenBodies == 0u);
            if (world.lastStepStats().manifolds == 1u) warmAtFirstContact = world.lastStepStats().warmStartedManifolds;
        }
        AGI_EXPECT(warmAtFirstContact == 0u); // the box met the floor with an empty cache
        for (int s = 0; s < 400 && !world.getBody(box)->isSleeping; ++s) world.stepFixed(1.0f / 120.0f);
        AGI_EXPECT(world.getBody(box)->isSleeping); // asleep when the world is cleared
        world.getBodyMut(floor)->position.y = -0.5f; // an edit left pending across the reset
        world.syncToScene(scene);
        AGI_EXPECT(scene.get(eBox)->transform.position.y == world.getBody(box)->position.y);

        oldEntities.push_back(eFloor);
        oldEntities.push_back(eBox);
        oldBodies.push_back(floor);
        oldBodies.push_back(box);
        if (cycle % 2 == 0) {
            // Bodies outlive their entities for one sync: the links are stale,
            // and entities created in those slots are never written through them.
            scene.clearEntities();
            const EntityHandle intruder = scene.createEntity("reuses a slot");
            scene.get(intruder)->transform.position = {7.0f, 7.0f, 7.0f};
            world.markAllPosesDirty();
            const PhysicsSyncStats s = world.syncToScene(scene);
            AGI_EXPECT(s.applied == 0u && s.staleLinks == 2u && scene.get(intruder)->transform.position.x == 7.0f);
            AGI_EXPECT(world.getBody(box)->linkedEntity.isNull());
            scene.clearEntities();
            oldEntities.push_back(intruder);
        } else {
            scene.clearEntities();
        }
        world.clear();
        AGI_EXPECT(world.bodyCount() == 0u && world.pendingPoseChanges() == 0u && world.pendingProxyUpdates() == 0u);
        AGI_EXPECT(world.bodyStore().validateInvariants() && scene.entityStore().validateInvariants());
        world.stepFixed(1.0f / 120.0f); // an empty world steps without touching stale state
    }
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
    // v0.5.1: a kinematic body at rest keeps its pose, so nothing is integrated
    // and nothing changes (until v0.5.0 it was integrated and reported every step).
    AGI_EXPECT(s.applied == 0u && s.inspected == 0u);
    AGI_EXPECT(world.lastStepStats().awakeBodies == 0u && world.lastStepStats().activePairs == 0u);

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

// ---------------------------------------------------------------------------
// v0.3.0 closure: the packed AABB test of the broadphase yields exactly the
// pairs, in the order, of the scalar definition (AABB::overlaps + mass filter).
// ---------------------------------------------------------------------------
void testBroadphaseMatchesScalarOracle() {
    std::mt19937_64 rng(0xA61E0308ULL);
    std::uniform_real_distribution<f32> unit(0.0f, 1.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    usize totalPairs = 0, touchingPairs = 0;
    bool same = true;
    for (int round = 0; round < 48; ++round) {
        // v0.4: every mode must match the scalar definition (Auto switches at 256 bodies).
        PhysicsConfig modeCfg{};
        modeCfg.broadphaseMode = static_cast<BroadphaseMode>(round % 3);
        PhysicsWorld world{modeCfg};
        const usize n = 2u + static_cast<usize>(rng() % 320u);
        const f32 spread = 1.5f + 1.25f * static_cast<f32>(round % 12); // dense to sparse
        const bool grid = (round % 4) == 3; // integer lattice of unit spheres: many exactly touching boxes
        std::vector<BodyHandle> handles;
        for (usize i = 0; i < n; ++i) {
            const f32 kind = unit(rng);
            const BodyType type = kind < 0.6f ? BodyType::Dynamic : BodyType::Static;
            Collider collider = unit(rng) < 0.5f
                ? Collider::makeSphere(0.05f + 1.5f * unit(rng))
                : Collider::makeBox({0.05f + 2.0f * unit(rng), 0.05f + 2.0f * unit(rng), 0.05f + 2.0f * unit(rng)});
            math::Vec3 pos{(unit(rng) - 0.5f) * spread * 2.0f, (unit(rng) - 0.5f) * spread, (unit(rng) - 0.5f) * spread * 2.0f};
            math::Quat rot = math::Quat::fromEuler(ang(rng), ang(rng), ang(rng));
            if (grid) {
                collider = Collider::makeSphere(0.5f);
                pos = {static_cast<f32>(i % 7u), static_cast<f32>((i / 7u) % 7u), static_cast<f32>(i / 49u)};
                rot = math::Quat::identity();
            }
            handles.push_back(world.createBody(type, collider, PhysicsMaterial::wood(), pos, rot));
        }
        // Non-finite boxes must be filtered the same way by both formulations.
        if (round >= 40 && n > 8u) {
            const f32 inf = std::numeric_limits<f32>::infinity();
            world.getBodyMut(handles[1])->position.x = std::numeric_limits<f32>::quiet_NaN();
            world.getBodyMut(handles[3])->position.y = inf;
            world.getBodyMut(handles[5])->position.y = inf;
            world.getBodyMut(handles[7])->position.z = -inf;
        }

        std::vector<BroadphasePair> got;
        world.computeBroadphasePairs(got);

        const std::span<const RigidBody> bodies = world.bodies();
        std::vector<AABB> bounds(bodies.size());
        for (usize i = 0; i < bodies.size(); ++i) {
            bounds[i] = bodies[i].collider.computeWorldAABB(bodies[i].position, bodies[i].rotation);
        }
        std::vector<BroadphasePair> expected;
        for (usize i = 0; i < bodies.size(); ++i) {
            for (usize j = i + 1; j < bodies.size(); ++j) {
                if (!bodies[i].hasFiniteMass() && !bodies[j].hasFiniteMass()) continue;
                if (!bounds[i].overlaps(bounds[j])) continue;
                expected.push_back(BroadphasePair{static_cast<u32>(i), static_cast<u32>(j)});
                if (bounds[i].max.x == bounds[j].min.x || bounds[j].max.x == bounds[i].min.x) ++touchingPairs;
            }
        }
        same &= got.size() == expected.size();
        for (usize k = 0; same && k < got.size(); ++k) {
            same &= got[k].indexA == expected[k].indexA && got[k].indexB == expected[k].indexB;
        }
        totalPairs += expected.size();
    }
    AGI_EXPECT(same);
    AGI_EXPECT(totalPairs > 20000u);  // the comparison is not vacuous
    AGI_EXPECT(touchingPairs > 100u); // exact contact (min == max) is covered
}

// ---------------------------------------------------------------------------
// D05: direct TRS construction against the v0.2 generic reference.
// ---------------------------------------------------------------------------
bool matricesEqual(const math::Mat4& a, const math::Mat4& b) {
    for (usize r = 0; r < 4; ++r)
        for (usize c = 0; c < 4; ++c)
            if (!(a.m[r][c] == b.m[r][c])) return false; // -0 == +0 by design
    return true;
}

void testTrsWorldExactAndNormalBounded() {
    std::mt19937_64 rng(0xA61E0306ULL);
    std::uniform_real_distribution<f32> pos(-1000.0f, 1000.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    std::uniform_real_distribution<f32> mag(0.05f, 20.0f);
    std::uniform_real_distribution<f32> qlen(0.5f, 2.0f);
    constexpr f64 kEps = 1.1920928955078125e-7; // FLT_EPSILON
    f64 worstFast = 0.0, worstRef = 0.0, worstRef3 = 0.0, worstFast3 = 0.0;
    bool worldExact = true, normalBounded = true, combinedSame = true;
    for (int i = 0; i < 200000; ++i) {
        Transform t{};
        t.position = {pos(rng), pos(rng), pos(rng)};
        math::Quat q = math::Quat::fromEuler(ang(rng), ang(rng), ang(rng));
        if (i % 3 == 0) { const f32 l = qlen(rng); q = {q.x * l, q.y * l, q.z * l, q.w * l}; } // non-unit
        t.rotation = q;
        const u32 mode = static_cast<u32>(i % 4);
        const f32 su = mag(rng);
        t.scale = mode == 0 ? math::Vec3{su, su, su}                                   // uniform
                : mode == 1 ? math::Vec3{mag(rng), mag(rng), mag(rng)}                 // non-uniform
                : mode == 2 ? math::Vec3{-mag(rng), mag(rng), mag(rng)}                // one negative (mirror)
                            : math::Vec3{-mag(rng), -mag(rng), -mag(rng)};             // all negative
        const math::Mat4 w = t.worldMatrix();
        worldExact &= matricesEqual(w, t.referenceWorldMatrix());

        const math::Mat4 n  = t.normalMatrix();
        const math::Mat4 nr = t.referenceNormalMatrix();
        math::Mat4 w2{}, n2{};
        t.worldAndNormalMatrices(w2, n2);
        combinedSame &= matricesEqual(w2, w) && matricesEqual(n2, n);

        // Double-precision truth from the same float rotation entries.
        const math::Mat4 r = t.rotation.toMat4();
        const f64 s[3] = {t.scale.x, t.scale.y, t.scale.z};
        const f64 tr[3] = {t.position.x, t.position.y, t.position.z};
        for (usize c = 0; c < 3; ++c) {
            for (usize row = 0; row < 3; ++row) {
                const f64 truth = static_cast<f64>(r.m[row][c]) / s[c];
                const f64 bound = 4.0 * kEps * (std::fabs(truth) + 1.0e-30) + 1.0e-12;
                const f64 ef = std::fabs(n.m[row][c] - truth);
                normalBounded &= ef <= bound;
                worstFast3 = std::max(worstFast3, ef / bound);
                worstRef3  = std::max(worstRef3, std::fabs(nr.m[row][c] - truth) / bound);
            }
            f64 dot = 0.0, absSum = 0.0;
            for (usize k = 0; k < 3; ++k) { dot += r.m[k][c] * tr[k]; absSum += std::fabs(r.m[k][c] * tr[k]); }
            const f64 truth = -dot / s[c];
            // 3 products + 2 sums + reciprocal + product: <= 8 roundings of the magnitude sum.
            const f64 bound = 8.0 * kEps * (absSum / std::fabs(s[c])) + 1.0e-12;
            const f64 ef = std::fabs(n.m[3][c] - truth);
            normalBounded &= ef <= bound;
            worstFast = std::max(worstFast, ef / bound);
            worstRef  = std::max(worstRef, std::fabs(nr.m[3][c] - truth) / bound);
        }
        normalBounded &= n.m[0][3] == 0.0f && n.m[1][3] == 0.0f && n.m[2][3] == 0.0f && n.m[3][3] == 1.0f;
    }
    AGI_EXPECT(worldExact);
    AGI_EXPECT(normalBounded);
    AGI_EXPECT(combinedSame);
    std::cout << "TRS normal error / bound (3x3 | translation row): fast " << worstFast3 << " | " << worstFast
              << ", v0.2 reference " << worstRef3 << " | " << worstRef << '\n';
    AGI_EXPECT(worstFast3 <= 1.0 && worstFast <= 1.0);
}

void testTrsEdgeCases() {
    // Singular scales follow the reference contract: identity normal matrix.
    for (const math::Vec3 s : {math::Vec3{0, 1, 1}, math::Vec3{1, 0, 1}, math::Vec3{0, 0, 0}, math::Vec3{1.0e-3f, 1.0e-3f, 1.0e-3f}}) {
        Transform t{};
        t.position = {1, 2, 3};
        t.rotation = math::Quat::fromAxisAngle({0, 1, 0}, 0.7f);
        t.scale    = s;
        AGI_EXPECT(matricesEqual(t.normalMatrix(), math::Mat4::identity()));
        AGI_EXPECT(matricesEqual(t.referenceNormalMatrix(), math::Mat4::identity()));
        AGI_EXPECT(matricesEqual(t.worldMatrix(), t.referenceWorldMatrix()));
    }
    // Zero quaternion normalizes to identity rotation in both paths.
    Transform z{};
    z.rotation = {0, 0, 0, 0};
    z.position = {4, 5, 6};
    z.scale    = {2, 3, 4};
    AGI_EXPECT(matricesEqual(z.worldMatrix(), z.referenceWorldMatrix()));
    AGI_EXPECT(z.worldMatrix().m[0][0] == 2.0f && z.worldMatrix().m[1][1] == 3.0f && z.worldMatrix().m[0][1] == 0.0f);

    // Composition order T*R*S and column-vector convention: p' = t + R(s * p).
    Transform t{};
    t.position = {10, -2, 3};
    t.rotation = math::Quat::fromEuler(0.3f, -1.1f, 0.6f);
    t.scale    = {2.0f, 0.5f, -1.5f};
    const math::Vec3 p{0.7f, -1.3f, 2.2f};
    const math::Vec3 viaMatrix = t.worldMatrix().transformPoint(p);
    const math::Vec3 viaParts  = t.position + t.rotation.rotate({p.x * t.scale.x, p.y * t.scale.y, p.z * t.scale.z});
    AGI_EXPECT(math::nearlyEqual(viaMatrix.x, viaParts.x, 1.0e-4f) && math::nearlyEqual(viaMatrix.y, viaParts.y, 1.0e-4f) &&
               math::nearlyEqual(viaMatrix.z, viaParts.z, 1.0e-4f));

    // Normals stay perpendicular to transformed tangents under non-uniform scale.
    const math::Vec3 tangent{1.0f, 2.0f, 0.5f};
    const math::Vec3 normal = math::Vec3::cross(tangent, {0.3f, -0.2f, 1.0f}).normalized();
    const math::Vec3 tw = t.worldMatrix().transformDirection(tangent);
    const math::Vec3 nw = t.normalMatrix().transformDirection(normal);
    AGI_EXPECT(std::fabs(math::Vec3::dot(tw, nw)) < 1.0e-4f * tw.length() * nw.length());

    // Handedness: an odd number of negative scale axes flips the determinant.
    const math::Mat4 w = t.worldMatrix();
    const f32 det3 = w.m[0][0] * (w.m[1][1] * w.m[2][2] - w.m[1][2] * w.m[2][1]) -
                     w.m[0][1] * (w.m[1][0] * w.m[2][2] - w.m[1][2] * w.m[2][0]) +
                     w.m[0][2] * (w.m[1][0] * w.m[2][1] - w.m[1][1] * w.m[2][0]);
    AGI_EXPECT(det3 < 0.0f && math::nearlyEqual(det3, 2.0f * 0.5f * -1.5f, 1.0e-4f));

    // HLSL `row_major float4x4` + mul(M, v): translation at floats 3, 7, 11.
    const math::Mat4 m = t.worldMatrix();
    f32 flat[16]{};
    std::memcpy(flat, &m, sizeof(flat));
    AGI_EXPECT(flat[3] == 10.0f && flat[7] == -2.0f && flat[11] == 3.0f && flat[15] == 1.0f);
    static_assert(sizeof(math::Mat4) == 64u, "cbuffer float4x4 is 64 bytes");
}

// ---------------------------------------------------------------------------
// v0.3.0 closure: the SSE2 TRS (ADR 0006) against the scalar v0.3.0 code.
// The oracle below is the scalar formulation that shipped in e7fbff1, kept
// here verbatim. Every output float must have the same bits; where an input is
// non-finite both sides must be NaN in the same element (the payload of a NaN
// produced from two different NaN operands depends on operand order).
// ---------------------------------------------------------------------------
math::Mat4 scalarOracleWorld(const Transform& t) {
    const math::Mat4 r = t.rotation.toMat4();
    math::Mat4 w{};
    const f32 sc[3] = {t.scale.x, t.scale.y, t.scale.z};
    const f32 tr[3] = {t.position.x, t.position.y, t.position.z};
    for (usize i = 0; i < 3; ++i) {
        for (usize j = 0; j < 3; ++j) w.m[i][j] = r.m[i][j] * sc[j];
        w.m[i][3] = tr[i];
    }
    w.m[3][0] = 0.0f; w.m[3][1] = 0.0f; w.m[3][2] = 0.0f; w.m[3][3] = 1.0f;
    return w;
}

math::Mat4 scalarOracleNormal(const Transform& t) {
    const math::Mat4 r = t.rotation.toMat4();
    const math::Vec3& s = t.scale;
    const math::Vec3& p = t.position;
    const f32 det = s.x * s.y * s.z;
    if (std::fabs(det) < 1.0e-8f) return math::Mat4::identity();
    const f32 inv[3] = {1.0f / s.x, 1.0f / s.y, 1.0f / s.z};
    math::Mat4 n{};
    for (usize i = 0; i < 3; ++i) {
        for (usize j = 0; j < 3; ++j) n.m[i][j] = r.m[i][j] * inv[j];
        n.m[i][3] = 0.0f;
    }
    for (usize j = 0; j < 3; ++j) n.m[3][j] = -(r.m[0][j] * p.x + r.m[1][j] * p.y + r.m[2][j] * p.z) * inv[j];
    n.m[3][3] = 1.0f;
    return n;
}

bool sameBitsOrBothNan(const math::Mat4& a, const math::Mat4& b) {
    for (usize r = 0; r < 4; ++r) {
        for (usize c = 0; c < 4; ++c) {
            u32 ba = 0, bb = 0;
            std::memcpy(&ba, &a.m[r][c], 4);
            std::memcpy(&bb, &b.m[r][c], 4);
            if (ba != bb && !(std::isnan(a.m[r][c]) && std::isnan(b.m[r][c]))) return false;
        }
    }
    return true;
}

void testTrsSimdBitIdenticalToScalar() {
    std::mt19937_64 rng(0xA61E0307ULL);
    std::uniform_real_distribution<f32> pos(-1000.0f, 1000.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    std::uniform_real_distribution<f32> mag(0.05f, 20.0f);
    std::uniform_real_distribution<f32> qlen(0.5f, 2.0f);
    bool finiteSame = true, overloadSame = true, fullyWritten = true;
    u32 sentinelBits = 0x7FC12345u; // a NaN payload no computation here produces
    f32 sentinel = 0.0f;
    std::memcpy(&sentinel, &sentinelBits, 4);
    auto checkOne = [&](const Transform& t, bool& flag) {
        const math::Mat4 w = t.worldMatrix();
        const math::Mat4 n = t.normalMatrix();
        flag &= sameBitsOrBothNan(w, scalarOracleWorld(t));
        flag &= sameBitsOrBothNan(n, scalarOracleNormal(t));
        // Combined API, Mat4 and raw-row overloads: same bits, every float written.
        math::Mat4 w2{}, n2{};
        t.worldAndNormalMatrices(w2, n2);
        overloadSame &= sameBitsOrBothNan(w2, w) && sameBitsOrBothNan(n2, n);
        f32 rw[4][4], rn[4][4];
        for (auto& row : rw) for (f32& v : row) v = sentinel;
        for (auto& row : rn) for (f32& v : row) v = sentinel;
        t.worldAndNormalMatrices(rw, rn);
        overloadSame &= std::memcmp(rw, &w2, sizeof(rw)) == 0 && std::memcmp(rn, &n2, sizeof(rn)) == 0;
        for (auto& row : rw) for (f32& v : row) { u32 b = 0; std::memcpy(&b, &v, 4); fullyWritten &= b != sentinelBits; }
        for (auto& row : rn) for (f32& v : row) { u32 b = 0; std::memcpy(&b, &v, 4); fullyWritten &= b != sentinelBits; }
    };
    for (int i = 0; i < 200000; ++i) {
        Transform t{};
        t.position = {pos(rng), pos(rng), pos(rng)};
        math::Quat q = math::Quat::fromEuler(ang(rng), ang(rng), ang(rng));
        if (i % 3 == 0) { const f32 l = qlen(rng); q = {q.x * l, q.y * l, q.z * l, q.w * l}; }
        t.rotation = q;
        const u32 mode = static_cast<u32>(i % 4);
        const f32 su = mag(rng);
        t.scale = mode == 0 ? math::Vec3{su, su, su}
                : mode == 1 ? math::Vec3{mag(rng), mag(rng), mag(rng)}
                : mode == 2 ? math::Vec3{-mag(rng), mag(rng), mag(rng)}
                            : math::Vec3{-mag(rng), -mag(rng), -mag(rng)};
        checkOne(t, finiteSame);
    }
    AGI_EXPECT(finiteSame);

    // Degenerate and extreme inputs: zeros of both signs, denormals, values
    // that overflow or underflow in the products, infinities and NaN, in every
    // component. Behaviour stays defined and equal to the scalar code.
    const f32 inf = std::numeric_limits<f32>::infinity();
    const f32 special[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 3.0f, 1.0e-20f, -1.0e-20f, 1.0e20f, -1.0e20f,
                           std::numeric_limits<f32>::max(), std::numeric_limits<f32>::min(),
                           std::numeric_limits<f32>::denorm_min(), 1.0e-6f, 1.0e-3f, inf, -inf,
                           std::numeric_limits<f32>::quiet_NaN()};
    std::uniform_int_distribution<usize> pick(0, std::size(special) - 1);
    bool specialSame = true;
    for (int i = 0; i < 200000; ++i) {
        Transform t{};
        t.position = {special[pick(rng)], special[pick(rng)], special[pick(rng)]};
        t.rotation = {special[pick(rng)], special[pick(rng)], special[pick(rng)], special[pick(rng)]};
        t.scale    = {special[pick(rng)], special[pick(rng)], special[pick(rng)]};
        checkOne(t, specialSame);
    }
    AGI_EXPECT(specialSame);
    AGI_EXPECT(overloadSame);
    AGI_EXPECT(fullyWritten);
}

// ---------------------------------------------------------------------------
// D06: per-object constants shared between shadow and forward passes.
// ---------------------------------------------------------------------------
void testRendererSharesObjectConstants() {
    GraphicsDevice device{};
    GraphicsDeviceDesc desc{};
    desc.nativeWindowHandle = nullptr;
    desc.width  = 160;
    desc.height = 120;
    desc.vsync  = false;
    if (!device.initialize(desc)) {
        std::cout << "[SKIP] no D3D12 device for renderer reuse test\n";
        return;
    }
    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));
    auto cube = Primitives::createCube(device, 1.0f);
    AGI_EXPECT(cube != nullptr);

    Scene scene{};
    scene.camera().setPerspective(math::radians(60.0f), 160.0f / 120.0f, 0.1f, 100.0f);
    scene.camera().setPosition({0.0f, 3.0f, -8.0f});
    scene.camera().lookAt({0.0f, 0.0f, 0.0f});
    scene.directionalLight().castsShadows = true;
    // 6 shadow casters, 3 forward-only, 2 invisible, 2 without mesh.
    std::vector<EntityHandle> casters;
    for (int i = 0; i < 13; ++i) {
        const EntityHandle h = scene.createEntity();
        Entity& e = *scene.get(h);
        e.mesh = (i >= 11) ? nullptr : cube;
        e.castsShadow = i < 6;
        e.visible = !(i == 9 || i == 10);
        e.transform.position = {static_cast<f32>(i % 5) * 1.2f - 2.4f, 0.0f, static_cast<f32>(i / 5) * 1.5f};
        e.transform.scale = {0.5f, 0.5f + 0.1f * static_cast<f32>(i), 0.5f};
        if (i < 6) casters.push_back(h);
    }
    auto frame = [&] {
        device.beginFrame({0.0f, 0.0f, 0.0f, 1.0f});
        renderer.renderScene(device, scene);
        const RenderStats s = renderer.lastFrameStats();
        device.endFrame();
        return s;
    };
    RenderStats s = frame();
    AGI_EXPECT(s.drawCalls == 9u && s.shadowDrawCalls == 6u && s.droppedDraws == 0u);
    AGI_EXPECT(s.transformBuilds == 9u);          // v0.2: 15 (6 shadow + 9 forward)
    AGI_EXPECT(s.objectConstantUploads == 9u);    // v0.2: 15
    AGI_EXPECT(s.objectConstantBytes == 9u * 256u);

    // Identical frames produce identical images.
    std::vector<u32> a, b;
    u32 w = 0, h = 0;
    AGI_EXPECT(device.readBackbufferRGBA8(a, w, h));
    frame();
    AGI_EXPECT(device.readBackbufferRGBA8(b, w, h));
    AGI_EXPECT(a == b);

    // Changing scale/light between frames changes the image; counts unchanged.
    scene.get(casters[0])->transform.scale = {2.0f, 2.0f, 2.0f};
    scene.directionalLight().direction = {0.3f, -1.0f, 0.2f};
    s = frame();
    AGI_EXPECT(s.transformBuilds == 9u && s.shadowDrawCalls == 6u);
    AGI_EXPECT(device.readBackbufferRGBA8(b, w, h));
    AGI_EXPECT(a != b);

    // Destroy entities and release a mesh while a frame is being recorded:
    // the scratch only holds arena addresses, the mesh is kept alive by the
    // device's deferred release until the frame's fence.
    device.beginFrame({0.0f, 0.0f, 0.0f, 1.0f});
    renderer.renderScene(device, scene);
    for (const EntityHandle c : casters) scene.destroyEntity(c);
    cube.reset();
    device.endFrame();
    s = frame();
    AGI_EXPECT(s.drawCalls == 3u && s.shadowDrawCalls == 0u && s.transformBuilds == 3u);
    AGI_EXPECT(scene.entityCount() == 7u);

    // Shadows off: one upload per forward draw, still one build per object.
    scene.directionalLight().castsShadows = false;
    s = frame();
    AGI_EXPECT(s.objectConstantUploads == 3u && s.shadowDrawCalls == 0u);

    // Reinit rebuilds the scratch; nothing from the old renderer is reused.
    renderer.shutdown();
    AGI_EXPECT(renderer.initialize(device));
    s = frame();
    AGI_EXPECT(s.drawCalls == 3u && s.transformBuilds == 3u);
    AGI_EXPECT(device.waitIdle());
}

// ---------------------------------------------------------------------------
// v0.3.0 closure: geometry and albedo bindings are sent only when they change,
// and the mirror of the command list state is dropped with the command list.
// ---------------------------------------------------------------------------
void testRendererSkipsRedundantBindings() {
    GraphicsDevice device{};
    GraphicsDeviceDesc desc{};
    desc.nativeWindowHandle = nullptr;
    desc.width  = 320;
    desc.height = 240;
    desc.vsync  = false;
    if (!device.initialize(desc)) {
        std::cout << "[SKIP] no D3D12 device for redundant binding test\n";
        return;
    }
    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));
    auto cube   = Primitives::createCube(device, 1.0f);
    auto sphere = Primitives::createSphere(device, 0.5f, 16, 12);
    auto texA   = Texture2D::createCheckerboard(device, 64, 4, {1.0f, 1.0f, 1.0f, 1.0f}, {0.2f, 0.2f, 0.2f, 1.0f});
    auto texB   = Texture2D::createCheckerboard(device, 64, 8, {0.9f, 0.6f, 0.3f, 1.0f}, {0.3f, 0.2f, 0.1f, 1.0f});
    AGI_EXPECT(cube && sphere && texA && texB);

    constexpr int kCount = 16;
    // The same 16 objects (8 cubes with texA, 8 spheres with texB, disjoint in
    // space) created in two orders. Draw order is creation order.
    auto build = [&](Scene& scene, bool interleaved) {
        scene.camera().setPerspective(math::radians(60.0f), 320.0f / 240.0f, 0.1f, 100.0f);
        scene.camera().setPosition({0.0f, 7.0f, -12.0f});
        scene.camera().lookAt({0.0f, 0.0f, 0.0f});
        scene.directionalLight().castsShadows = true;
        for (int slot = 0; slot < kCount; ++slot) {
            // object k: cubes are k < 8, spheres k >= 8
            const int k = interleaved ? (slot / 2 + (slot % 2) * 8) : slot;
            Entity& e = *scene.get(scene.createEntity());
            e.mesh = k < 8 ? cube : sphere;
            e.material.albedoTexture = k < 8 ? texA : texB;
            e.material.baseColor = {0.4f + 0.03f * static_cast<f32>(k), 0.9f - 0.03f * static_cast<f32>(k), 0.6f, 1.0f};
            e.transform.position = {static_cast<f32>(k % 4) * 2.2f - 3.3f, 0.2f * static_cast<f32>(k % 3),
                                    static_cast<f32>(k / 4) * 2.2f - 3.3f};
            e.transform.rotation = math::Quat::fromEuler(0.1f * static_cast<f32>(k), 0.37f * static_cast<f32>(k), 0.0f);
            e.transform.scale = {0.8f, 0.6f + 0.05f * static_cast<f32>(k), 1.1f};
        }
    };
    auto frame = [&](const Scene& scene, std::vector<u32>& pixels) {
        device.beginFrame({0.05f, 0.05f, 0.08f, 1.0f});
        renderer.renderScene(device, scene);
        const RenderStats s = renderer.lastFrameStats();
        device.endFrame();
        u32 w = 0, h = 0;
        AGI_EXPECT(device.readBackbufferRGBA8(pixels, w, h));
        return s;
    };

    Scene grouped{}, interleaved{};
    build(grouped, false);
    build(interleaved, true);
    std::vector<u32> g1, g2, i1;

    // Grouped: per pass one binding for the cubes and one for the spheres.
    RenderStats s = frame(grouped, g1);
    AGI_EXPECT(s.drawCalls == 16u && s.shadowDrawCalls == 16u && s.droppedDraws == 0u);
    AGI_EXPECT(s.geometryBinds == 4u);  // shadow: cube, sphere; forward: cube, sphere
    AGI_EXPECT(s.textureBinds == 2u);   // forward: texA, texB

    // A new command list starts with nothing bound: the same frame again
    // must send the same bindings and produce the same image.
    s = frame(grouped, g2);
    AGI_EXPECT(s.geometryBinds == 4u && s.textureBinds == 2u);
    AGI_EXPECT(g1 == g2);

    // Interleaved: every draw changes mesh and texture, nothing is skipped,
    // and the image of the same opaque objects does not depend on the order.
    s = frame(interleaved, i1);
    AGI_EXPECT(s.drawCalls == 16u && s.shadowDrawCalls == 16u);
    AGI_EXPECT(s.geometryBinds == 32u && s.textureBinds == 16u);
    AGI_EXPECT(i1 == g1);
    usize lit = 0;
    for (const u32 px : g1) lit += (px != g1.front()) ? 1u : 0u;
    AGI_EXPECT(lit > g1.size() / 50u); // the scene is actually visible

    // One mesh, one texture: a single binding per frame, re-sent every frame
    // even though the previous frame ended with the same mesh bound.
    Scene single{};
    single.camera() = grouped.camera();
    single.directionalLight().castsShadows = true;
    for (int k = 0; k < 5; ++k) {
        Entity& e = *single.get(single.createEntity());
        e.mesh = cube;
        e.material.albedoTexture = texA;
        e.transform.position = {static_cast<f32>(k) * 1.8f - 3.6f, 0.0f, 0.0f};
    }
    std::vector<u32> s1, s2;
    s = frame(single, s1);
    AGI_EXPECT(s.geometryBinds == 1u && s.textureBinds == 1u && s.drawCalls == 5u && s.shadowDrawCalls == 5u);
    s = frame(single, s2);
    AGI_EXPECT(s.geometryBinds == 1u && s.textureBinds == 1u);
    AGI_EXPECT(s1 == s2);

    // No texture falls back to the white texture: still one table for the run.
    for (Entity& e : single.entities()) e.material.albedoTexture = nullptr;
    s = frame(single, s2);
    AGI_EXPECT(s.textureBinds == 1u);
    AGI_EXPECT(s1 != s2);

    // Re-uploading a mesh between frames changes its buffers; the next frame
    // binds the new views (compared by value, not by owner pointer).
    AGI_EXPECT(device.waitIdle());
    cube = Primitives::createCube(device, 0.5f);
    AGI_EXPECT(cube != nullptr);
    for (Entity& e : single.entities()) { e.mesh = cube; e.material.albedoTexture = texA; }
    std::vector<u32> s3;
    s = frame(single, s3);
    AGI_EXPECT(s.geometryBinds == 1u && s.drawCalls == 5u);
    AGI_EXPECT(s3 != s1); // smaller cubes
    AGI_EXPECT(device.waitIdle());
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
    testClearNeverAliasesOldHandles();
    testResetsNeverAliasInSceneAndPhysics();
    testSceneHandles();
    testPhysicsHandles();
    testWarmStartCacheRejectsReusedSlot();
    testSyncTypesAndStates();
    testSyncCcdAndSubsteps();
    testSyncEquivalenceRandom();
    testDirtyListBoundedWithoutSync();
    testZeroAllocationSteadyState();
    testBroadphaseMatchesScalarOracle();
    testTrsWorldExactAndNormalBounded();
    testTrsEdgeCases();
    testTrsSimdBitIdenticalToScalar();
    testRendererSharesObjectConstants();
    testRendererSkipsRedundantBindings();
    std::cout << "sizeof(Entity)=" << sizeof(Entity) << " sizeof(RigidBody)=" << sizeof(RigidBody)
              << " sizeof(EntityHandle)=" << sizeof(EntityHandle) << '\n';
    if (g_failures == 0) {
        std::cout << "[PASS] Data foundation tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " failure(s)\n";
    return 1;
}
