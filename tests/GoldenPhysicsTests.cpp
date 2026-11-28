// Bit-exact regression oracle for narrowphase manifolds and solver trajectories.
//
// The expected hashes were produced by the v0.2.2 implementation (commit
// f349e3c, before any v0.3 change) in each build configuration. v0.3 replaces
// containers (heap vectors -> bounded scratch, hash map -> sorted cache, linear
// ids -> generational slots) but must not change a single floating-point result
// while no body is removed. Run with --print to regenerate the table.
#include "agi/Engine.hpp"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>
#include <string_view>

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

u64 pyramid(bool sleeping) {
    PhysicsConfig cfg{};
    cfg.enableSleeping = sleeping;
    PhysicsWorld world{cfg};
    api::create(world, BodyType::Static, Collider::makeBox({25.0f, 0.5f, 25.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    for (int row = 0; row < 11; ++row) {
        const int count  = 11 - row;
        const f32 startX = -0.52f * static_cast<f32>(count - 1);
        for (int i = 0; i < count; ++i) {
            api::create(world, BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(),
                        {startX + static_cast<f32>(i) * 1.04f, 0.5f + static_cast<f32>(row), 0.0f});
        }
    }
    // 10 s with sleeping enabled lets the stack settle and fall asleep.
    const int steps = sleeping ? 1200 : 360;
    u32 asleep = 0;
    for (int s = 0; s < steps; ++s) world.stepFixed(1.0f / 120.0f);
    for (const RigidBody& b : world.bodies()) asleep += b.isSleeping ? 1u : 0u;
    if (sleeping) std::cout << "pyramid asleep bodies: " << asleep << std::endl;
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

// Recorded with the v0.2.2 implementation (f349e3c); see file header.
constexpr Golden kGolden[] = {
    {"Debug",        0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
    {"Release",      0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
    {"Profiling",    0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
    {"Distribution", 0xe86d3f2c1b7f3304ULL, 0xe65059eaee703efbULL, 0x747c997c69977497ULL, 0xa1850f010aa52c0cULL, 0x95c476a0f3c0e34eULL},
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
    const Golden got{nullptr, narrowphaseHash(hits, points), pyramid(false), pyramid(true), mixedArena(), ccdBarrage()};
    if (print) {
        std::cout << std::hex << "{\"" << config << "\", 0x" << got.narrowphase << "ULL, 0x" << got.pyramidAwake
                  << "ULL, 0x" << got.pyramidSleep << "ULL, 0x" << got.arena << "ULL, 0x" << got.ccd << "ULL},\n"
                  << std::dec << "hits=" << hits << " points=" << points << '\n';
        return 0;
    }
    for (const Golden& g : kGolden) {
        if (config != g.config) continue;
        int failures = 0;
        auto expect = [&](u64 a, u64 b, const char* what) {
            if (a != b) { std::cerr << "[FAIL] golden mismatch: " << what << " got 0x" << std::hex << a << " expected 0x" << b << std::dec << '\n'; ++failures; }
        };
        expect(got.narrowphase, g.narrowphase, "narrowphase manifolds");
        expect(got.pyramidAwake, g.pyramidAwake, "pyramid (sleep off)");
        expect(got.pyramidSleep, g.pyramidSleep, "pyramid (sleep on)");
        expect(got.arena, g.arena, "mixed arena");
        expect(got.ccd, g.ccd, "CCD barrage");
        expect(Narrowphase::clipCapacityOverflowCount(), 0u, "clip capacity guard must never trigger");
        if (failures == 0) std::cout << "[PASS] golden physics hashes match v0.2.2 (" << config << ", " << hits << " hits, " << points << " points)\n";
        return failures == 0 ? 0 : 1;
    }
    std::cerr << "[FAIL] no golden table for configuration " << config << '\n';
    return 1;
}
