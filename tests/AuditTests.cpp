#include "agi/Engine.hpp"
#include <cmath>
#include <iostream>
#include <limits>

namespace {
int failures = 0;
void expect(bool value, const char* message) {
    if (!value) { std::cerr << "[FAIL] " << message << '\n'; ++failures; }
}

void forceAndTorqueAcrossCcd() {
    using namespace agi;
    // An isolated sphere has isotropic inertia. Without damping or contacts,
    // delta-v = F/m * dt and delta-omega = inverse-inertia * torque * dt.
    for (const f32 speed : {0.0f, 20.0f, 400.0f}) {
        PhysicsConfig cfg{};
        cfg.gravity = math::Vec3::zero();
        cfg.enableSleeping = false;
        PhysicsWorld world{cfg};
        auto material = PhysicsMaterial::wood();
        material.linearDamping = material.angularDamping = 0.0f;
        const agi::BodyHandle bodyHandle = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), material, {});
        agi::RigidBody& body = *world.getBodyMut(bodyHandle);
        body.linearVelocity.x = speed;
        body.applyForce({0.0f, body.mass * 12.0f, 0.0f});
        body.torqueAccumulator = {0.0f, 6.0f / body.localInvInertia.y, 0.0f};
        constexpr f32 dt = 0.05f;
        world.stepFixed(dt);
        expect(math::nearlyEqual(body.linearVelocity.y, 12.0f * dt, 1.0e-4f), "CCD must preserve force impulse over the entire fixed step");
        expect(math::nearlyEqual(body.angularVelocity.y, 6.0f * dt, 1.0e-4f), "CCD must preserve torque impulse over the entire fixed step");
        expect(body.forceAccumulator.lengthSquared() == 0.0f && body.torqueAccumulator.lengthSquared() == 0.0f, "forces must be consumed once per fixed step");
        world.stepFixed(dt);
        expect(math::nearlyEqual(body.linearVelocity.y, 12.0f * dt, 1.0e-4f), "force must not leak into the next fixed step");
    }
}

void invalidTimeDoesNotPoisonWorld() {
    using namespace agi;
    PhysicsConfig cfg{};
    cfg.gravity = math::Vec3::zero();
    PhysicsWorld world{cfg};
    const agi::BodyHandle bodyHandle = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.5f), PhysicsMaterial::wood(), {});
    agi::RigidBody& body = *world.getBodyMut(bodyHandle);
    body.enableCcd = false;
    for (f32 dt : {0.0f, -1.0f, std::numeric_limits<f32>::quiet_NaN(), std::numeric_limits<f32>::infinity()}) {
        world.stepFixed(dt);
        expect(std::isfinite(body.position.x) && body.position.lengthSquared() == 0.0f, "invalid fixed dt must be a no-op");
        expect(world.step(dt) == 0, "invalid frame dt must be a no-op");
    }
    expect(world.step(cfg.fixedDeltaTime) == 1, "invalid frame dt must not poison the accumulator");
    for (f32 dt : {0.0f, -1.0f, std::numeric_limits<f32>::quiet_NaN(), std::numeric_limits<f32>::infinity()}) {
        world.config().fixedDeltaTime = dt;
        expect(world.step(0.02f) == 0, "invalid configured fixed dt must be rejected");
    }
}

void generalMatrixInverse() {
    using namespace agi::math;
    const Mat4 a{{{4, 1, 2, 3}, {0, 5, 1, 2}, {1, 0, 6, 1}, {1, 2, 0, 7}}};
    for (const Mat4 product : {a * a.inverse(), a.inverse() * a}) {
        for (agi::usize r = 0; r < 4; ++r)
            for (agi::usize c = 0; c < 4; ++c)
                expect(nearlyEqual(product.m[r][c], r == c ? 1.0f : 0.0f, 1.0e-5f), "general inverse must work on both sides");
    }
}
}

int main() {
    forceAndTorqueAcrossCcd();
    invalidTimeDoesNotPoisonWorld();
    generalMatrixInverse();
    if (failures == 0) std::cout << "[PASS] Audit regressions verified.\n";
    return failures == 0 ? 0 : 1;
}
