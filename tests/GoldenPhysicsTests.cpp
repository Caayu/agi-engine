// Bit-exact regression oracle for narrowphase manifolds and solver trajectories.
//
// History of the expected hashes (docs/releases/evidence/v0.5.1/README.md):
//
// - v0.2.2 (commit f349e3c): all five recorded in each build configuration.
//   v0.3, v0.4 and v0.5.0 replaced containers, the broadphase and added the
//   bounded kinematic push without changing a single floating-point result.
//   That table is kept below as kGoldenV022.
// - v0.5.1: three trajectories changed on purpose, because the behaviour they
//   froze was wrong (the scenes did not rest; left running, the pyramid of
//   this file fell down in v0.5.0):
//     pyramid (sleep off), mixed arena: impact velocities are read before any
//       warm start, and warm-start impulses are carried over whole (not x0.85);
//     pyramid (sleep on): the two above, plus sleeping by island.
//   The narrowphase and the CCD barrage hashes are still the v0.2.2 ones and
//   are checked against kGoldenV022.
//
// A hash only says "same as when it was recorded". What makes the v0.5.1
// trajectories right is asserted next to them (the pyramid rests, keeps its
// shape and falls asleep whole) and in SleepAndSolverTests.cpp.
// Run with --print to regenerate the table; do it only for a change whose
// effect on these scenes is understood and written down.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <random>
#include <string_view>
#include <vector>

namespace {

using namespace agi;

// ---- identity adapters (the only API-dependent code) ----------------------
namespace api {
using BodyKey = BodyHandle;
BodyKey create(PhysicsWorld& w, BodyType t, const Collider& c, const PhysicsMaterial& m,
               const math::Vec3& p, const math::Quat& q = math::Quat::identity()) {
    return w.createBody(t, c, m, p, q);
}
void setVelocity(PhysicsWorld& w, BodyKey k, const math::Vec3& v) {
    w.getBodyMut(k)->linearVelocity = v;
}
} // namespace api

struct Fnv {
    u64 h = 14695981039346656037ULL;
    void bytes(const void* p, usize n) {
        const auto* b = static_cast<const u8*>(p);
        for (usize i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ULL;
    }
    void f(f32 v) {
        if (v == 0.0f) v = 0.0f; // fold -0 into +0: sign of zero is not a contract
        bytes(&v, sizeof(v));
    }
    void v3(const math::Vec3& v) { f(v.x); f(v.y); f(v.z); }
    void u(u32 v) { bytes(&v, sizeof(v)); }
};

void hashManifold(Fnv& h, bool hit, const ContactManifold& m) {
    h.u(hit ? 1u : 0u);
    if (!hit) return;
    h.v3(m.normal); h.v3(m.tangent1); h.v3(m.tangent2);
    h.u(m.pointCount);
    for (u32 i = 0; i < m.pointCount; ++i) {
        h.v3(m.points[i].position);
        h.f(m.points[i].penetration);
    }
    h.f(m.materialProps.staticFriction); h.f(m.materialProps.restitution);
}

RigidBody makeBody(ColliderType type, const math::Vec3& ext, const math::Vec3& pos, const math::Quat& rot) {
    RigidBody b{};
    b.type     = BodyType::Dynamic;
    b.collider = type == ColliderType::Box ? Collider::makeBox(ext) : Collider::makeSphere(ext.x);
    b.material = PhysicsMaterial::wood();
    b.position = pos;
    b.rotation = rot.normalized();
    return b;
}

// Box-box pairs cover face-face stacks, near-parallel faces (angles down to
// 1e-4 rad), tangent contacts, deep overlaps, edge-edge and extreme aspect.
u64 narrowphaseHash(u32& outHits, u32& outPoints) {
    Fnv h;
    std::mt19937_64 rng(0xA61E0300ULL);
    std::uniform_real_distribution<f32> unit(-1.0f, 1.0f);
    std::uniform_real_distribution<f32> ext(0.05f, 2.0f);
    outHits = outPoints = 0;
    ContactManifold m{};
    for (u32 i = 0; i < 20000; ++i) {
        const u32 kind = i % 5u;
        math::Vec3 eA{ext(rng), ext(rng), ext(rng)};
        math::Vec3 eB{ext(rng), ext(rng), ext(rng)};
        math::Quat qA = math::Quat::fromEuler(unit(rng) * 3.14f, unit(rng) * 3.14f, unit(rng) * 3.14f);
        math::Quat qB = math::Quat::fromEuler(unit(rng) * 3.14f, unit(rng) * 3.14f, unit(rng) * 3.14f);
        math::Vec3 d{unit(rng), unit(rng), unit(rng)};
        if (kind == 0) { // stacked, nearly parallel
            const f32 tiny = std::pow(10.0f, -1.0f - 3.0f * std::fabs(unit(rng)));
            qA = math::Quat::identity();
            qB = math::Quat::fromEuler(tiny * unit(rng), unit(rng), tiny * unit(rng));
            d  = {0.3f * unit(rng) * eA.x, eA.y + eB.y - 0.02f * std::fabs(unit(rng)), 0.3f * unit(rng) * eA.z};
        } else if (kind == 1) { // tangent / grazing
            qA = qB = math::Quat::identity();
            d  = {unit(rng) * eA.x, eA.y + eB.y + 1.0e-4f * unit(rng), unit(rng) * eA.z};
        } else if (kind == 2) { // extreme aspect plates and rods
            eA = {4.0f * ext(rng), 0.01f + 0.02f * std::fabs(unit(rng)), 4.0f * ext(rng)};
            eB = {0.02f + 0.02f * std::fabs(unit(rng)), 2.0f * ext(rng), 0.02f + 0.02f * std::fabs(unit(rng))};
            d  = {unit(rng), unit(rng) * 0.1f, unit(rng)};
        }
        const RigidBody a = makeBody(ColliderType::Box, eA, {0.0f, 0.0f, 0.0f}, qA);
        const RigidBody b = makeBody(ColliderType::Box, eB, d, qB);
        const bool hit = Narrowphase::collide(a, b, m);
        hashManifold(h, hit, m);
        if (hit) { ++outHits; outPoints += m.pointCount; }

        // Sphere variants exercise the other dispatch paths.
        const RigidBody s = makeBody(ColliderType::Sphere, {0.5f * eB.x + 0.05f, 0, 0}, d, qB);
        const bool hs = Narrowphase::collide(s, a, m);
        hashManifold(h, hs, m);
        const bool hr = Narrowphase::collide(a, s, m);
        hashManifold(h, hr, m);
    }
    return h.h;
}

u64 hashWorld(const PhysicsWorld& world) {
    Fnv h;
    for (const RigidBody& b : world.bodies()) {
        h.v3(b.position);
        h.f(b.rotation.x); h.f(b.rotation.y); h.f(b.rotation.z); h.f(b.rotation.w);
        h.v3(b.linearVelocity); h.v3(b.angularVelocity);
        h.u(b.isSleeping ? 1u : 0u);
    }
    h.u(static_cast<u32>(world.activeManifolds().size()));
    for (const ContactManifold& m : world.activeManifolds()) {
        for (u32 i = 0; i < m.pointCount; ++i) h.f(m.points[i].normalImpulse);
    }
    return h.h;
}

// What the pyramid must do whatever its hash is (v0.5.1).
struct PyramidState {
    u32 asleep{0};      // dynamic bodies asleep at the end
    f32 maxDrift{0.0f}; // largest horizontal distance of a box from where it was built (m)
    f32 maxSink{0.0f};  // largest drop of a box below where it was built (m)
    f32 maxSpeed{0.0f}; // fastest box at the end (m/s)
};
constexpr u32 kPyramidBoxes = 66u;

u64 pyramid(bool sleeping, PyramidState& state) {
    PhysicsConfig cfg{};
    cfg.enableSleeping = sleeping;
    PhysicsWorld world{cfg};
    api::create(world, BodyType::Static, Collider::makeBox({25.0f, 0.5f, 25.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    std::vector<api::BodyKey> boxes;
    std::vector<math::Vec3> built;
    for (int row = 0; row < 11; ++row) {
        const int count  = 11 - row;
        const f32 startX = -0.52f * static_cast<f32>(count - 1);
        for (int i = 0; i < count; ++i) {
            built.push_back({startX + static_cast<f32>(i) * 1.04f, 0.5f + static_cast<f32>(row), 0.0f});
            boxes.push_back(api::create(world, BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(), built.back()));
        }
    }
    // 10 s with sleeping enabled lets the stack settle and fall asleep.
    const int steps = sleeping ? 1200 : 360;
    for (int s = 0; s < steps; ++s) world.stepFixed(1.0f / 120.0f);
    state = PyramidState{};
    for (usize i = 0; i < boxes.size(); ++i) {
        const RigidBody& b = *world.getBody(boxes[i]);
        state.asleep  += b.isSleeping ? 1u : 0u;
        const f32 dx   = b.position.x - built[i].x;
        const f32 dz   = b.position.z - built[i].z;
        state.maxDrift = std::max(state.maxDrift, std::sqrt(dx * dx + dz * dz));
        state.maxSink  = std::max(state.maxSink, built[i].y - b.position.y);
        state.maxSpeed = std::max(state.maxSpeed, b.linearVelocity.length());
    }
    if (sleeping) std::cout << "pyramid asleep bodies: " << state.asleep << std::endl;
    return hashWorld(world);
}

u64 mixedArena() {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    PhysicsWorld world{cfg};
    api::create(world, BodyType::Static, Collider::makeBox({12.0f, 0.5f, 12.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    api::create(world, BodyType::Static, Collider::makeBox({12.0f, 4.0f, 0.5f}), PhysicsMaterial::stone(), {0.0f, 3.5f, 12.0f});
    api::create(world, BodyType::Static, Collider::makeBox({12.0f, 4.0f, 0.5f}), PhysicsMaterial::stone(), {0.0f, 3.5f, -12.0f});
    api::create(world, BodyType::Static, Collider::makeBox({0.5f, 4.0f, 12.0f}), PhysicsMaterial::stone(), {12.0f, 3.5f, 0.0f});
    api::create(world, BodyType::Static, Collider::makeBox({0.5f, 4.0f, 12.0f}), PhysicsMaterial::stone(), {-12.0f, 3.5f, 0.0f});
    std::mt19937_64 rng(0xA61E0200ULL ^ 0x502ULL);
    std::uniform_real_distribution<f32> xz(-7.0f, 7.0f);
    std::uniform_real_distribution<f32> vel(-4.5f, 4.5f);
    constexpr PhysicsMaterialPreset kPresets[4] = {
        PhysicsMaterialPreset::Rubber, PhysicsMaterialPreset::Wood, PhysicsMaterialPreset::Metal, PhysicsMaterialPreset::Stone};
    for (usize i = 0; i < 160; ++i) {
        const Collider col = (i % 2u == 0u) ? Collider::makeBox({0.45f, 0.45f, 0.45f}) : Collider::makeSphere(0.45f);
        const f32 y = 0.6f + static_cast<f32>(i / 20u) * 1.05f;
        const auto k = api::create(world, BodyType::Dynamic, col, PhysicsMaterial::fromPreset(kPresets[i % 4u]), {xz(rng), y, xz(rng)});
        api::setVelocity(world, k, {vel(rng), 0.0f, vel(rng)});
    }
    for (int s = 0; s < 240; ++s) world.stepFixed(1.0f / 120.0f);
    return hashWorld(world);
}

u64 ccdBarrage() {
    PhysicsConfig cfg{};
    cfg.enableSleeping = false;
    cfg.gravity = {0.0f, -4.0f, 0.0f};
    PhysicsWorld world{cfg};
    api::create(world, BodyType::Static, Collider::makeBox({8.0f, 0.15f, 8.0f}), PhysicsMaterial::stone(), {0.0f, -0.15f, 0.0f});
    api::create(world, BodyType::Static, Collider::makeBox({8.0f, 0.15f, 8.0f}), PhysicsMaterial::stone(), {0.0f, 8.15f, 0.0f});
    api::create(world, BodyType::Static, Collider::makeBox({8.0f, 4.0f, 0.15f}), PhysicsMaterial::stone(), {0.0f, 4.0f, 8.0f});
    api::create(world, BodyType::Static, Collider::makeBox({8.0f, 4.0f, 0.15f}), PhysicsMaterial::stone(), {0.0f, 4.0f, -8.0f});
    api::create(world, BodyType::Static, Collider::makeBox({0.15f, 4.0f, 8.0f}), PhysicsMaterial::stone(), {8.0f, 4.0f, 0.0f});
    api::create(world, BodyType::Static, Collider::makeBox({0.15f, 4.0f, 8.0f}), PhysicsMaterial::stone(), {-8.0f, 4.0f, 0.0f});
    std::mt19937_64 rng(0xA61E0200ULL ^ 0x503ULL);
    std::uniform_real_distribution<f32> pos(-5.5f, 5.5f);
    std::uniform_real_distribution<f32> yd(1.0f, 7.0f);
    std::uniform_real_distribution<f32> spd(28.0f, 48.0f);
    std::uniform_real_distribution<f32> ang(-math::kPi, math::kPi);
    for (usize i = 0; i < 48; ++i) {
        const auto k = api::create(world, BodyType::Dynamic, Collider::makeSphere(0.22f), PhysicsMaterial::rubber(),
                                   {pos(rng), yd(rng), pos(rng)});
        const f32 theta = ang(rng);
        const f32 s     = spd(rng);
        api::setVelocity(world, k, {std::cos(theta) * s, 4.0f, std::sin(theta) * s});
    }
    for (int s = 0; s < 240; ++s) world.stepFixed(1.0f / 120.0f);
    return hashWorld(world);
}

struct Golden {
    const char* config;
    u64 narrowphase, pyramidAwake, pyramidSleep, arena, ccd;
};

// Recorded with the v0.2.2 implementation (f349e3c) and valid through v0.5.0
// (18cdc00). Historical evidence: only the narrowphase and CCD columns are
// still compared (see file header).
constexpr Golden kGoldenV022[] = {
    {"Debug",        0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
    {"Release",      0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
    {"Profiling",    0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
    {"Distribution", 0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
};

// Recorded with v0.5.1 (pyramid x2 and mixed arena regenerated; see file header).
constexpr Golden kGolden[] = {
    {"Debug",        0xe86d3f2c1b7f3304ULL, 0x33297e858d4711d0ULL, 0x4deea4c7309e0fd0ULL, 0x1f02c3e50b5e3b59ULL, 0x95c476a0f3c0e34eULL},
    {"Release",      0xe86d3f2c1b7f3304ULL, 0x33297e858d4711d0ULL, 0x4deea4c7309e0fd0ULL, 0x1f02c3e50b5e3b59ULL, 0x95c476a0f3c0e34eULL},
    {"Profiling",    0xe86d3f2c1b7f3304ULL, 0x33297e858d4711d0ULL, 0x4deea4c7309e0fd0ULL, 0x1f02c3e50b5e3b59ULL, 0x95c476a0f3c0e34eULL},
    {"Distribution", 0xe86d3f2c1b7f3304ULL, 0x33297e858d4711d0ULL, 0x4deea4c7309e0fd0ULL, 0x1f02c3e50b5e3b59ULL, 0x95c476a0f3c0e34eULL},
};

} // namespace

int main(int argc, char** argv) {
    const bool print = argc > 1 && std::string_view(argv[1]) == "--print";
#ifdef AGI_BUILD_CONFIG_STR
    const std::string_view config = AGI_BUILD_CONFIG_STR;
#else
    const std::string_view config = "Unknown";
#endif
    u32 hits = 0, points = 0;
    PyramidState awake{}, slept{};
    const u64 narrowphase  = narrowphaseHash(hits, points);
    const u64 pyramidAwake = pyramid(false, awake);
    const u64 pyramidSleep = pyramid(true, slept);
    const Golden got{nullptr, narrowphase, pyramidAwake, pyramidSleep, mixedArena(), ccdBarrage()};
    if (print) {
        std::cout << std::hex << "{\"" << config << "\", 0x" << got.narrowphase << "ULL, 0x" << got.pyramidAwake
                  << "ULL, 0x" << got.pyramidSleep << "ULL, 0x" << got.arena << "ULL, 0x" << got.ccd << "ULL},\n"
                  << std::dec << "hits=" << hits << " points=" << points << '\n'
                  << "pyramid after 3 s awake: drift " << awake.maxDrift << " m, sink " << awake.maxSink << " m, speed "
                  << awake.maxSpeed << " m/s; after 10 s with sleep: " << slept.asleep << " asleep, drift "
                  << slept.maxDrift << " m, sink " << slept.maxSink << " m\n";
        return 0;
    }
    for (usize row = 0; row < std::size(kGolden); ++row) {
        const Golden& g = kGolden[row];
        if (config != g.config) continue;
        int failures = 0;
        auto expect = [&](u64 a, u64 b, const char* what) {
            if (a != b) { std::cerr << "[FAIL] golden mismatch: " << what << " got 0x" << std::hex << a << " expected 0x" << b << std::dec << '\n'; ++failures; }
        };
        auto require = [&](bool ok, const char* what) {
            if (!ok) { std::cerr << "[FAIL] invariant: " << what << '\n'; ++failures; }
        };
        expect(got.narrowphase, g.narrowphase, "narrowphase manifolds");
        expect(got.pyramidAwake, g.pyramidAwake, "pyramid (sleep off)");
        expect(got.pyramidSleep, g.pyramidSleep, "pyramid (sleep on)");
        expect(got.arena, g.arena, "mixed arena");
        expect(got.ccd, g.ccd, "CCD barrage");
        // Unchanged since v0.2.2: the narrowphase and a scene without resting contacts.
        expect(got.narrowphase, kGoldenV022[row].narrowphase, "narrowphase manifolds (v0.2.2 table)");
        expect(got.ccd, kGoldenV022[row].ccd, "CCD barrage (v0.2.2 table)");
        expect(Narrowphase::clipCapacityOverflowCount(), 0u, "clip capacity guard must never trigger");
        // What the regenerated trajectories have to show, whatever their bits:
        // the pyramid stands (each resting contact keeps up to the 3 mm slop,
        // so the top of 11 rows sits a few centimetres lower), is still, and
        // with sleeping enabled every box is asleep. In v0.5.0 this scene had
        // 43 of 66 asleep after 10 s and fell down within 15 s.
        require(awake.maxDrift < 0.02f && awake.maxSink < 0.044f, "pyramid (sleep off) keeps its shape");
        require(awake.maxSpeed < 0.02f, "pyramid (sleep off) is at rest after 3 s");
        require(slept.asleep == kPyramidBoxes, "pyramid (sleep on): every box asleep after 10 s");
        require(slept.maxDrift < 0.02f && slept.maxSink < 0.044f, "pyramid (sleep on) keeps its shape");
        if (failures == 0) {
            std::cout << "[PASS] golden physics hashes match (" << config << ", " << hits << " hits, " << points
                      << " points; narrowphase and CCD as v0.2.2, pyramid and arena as v0.5.1)\n";
        }
        return failures == 0 ? 0 : 1;
    }
    std::cerr << "[FAIL] no golden table for configuration " << config << '\n';
    return 1;
}
