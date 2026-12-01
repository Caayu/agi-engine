#include "agi/Engine.hpp"
#include <algorithm>
#include <atomic>
#include <barrier>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <string_view>
#include <thread>

namespace {

int g_failures = 0;

void check(bool condition, std::string_view expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}

#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

void testMathVectorsAndQuaternions() {
    using namespace agi::math;

    const Vec3 r = Vec3::cross(Vec3::up(), Vec3::forward());
    AGI_EXPECT(nearlyEqual(r.x, 1.0f) && nearlyEqual(r.y, 0.0f) && nearlyEqual(r.z, 0.0f));

    const Quat qY    = Quat::fromAxisAngle(Vec3::up(), radians(90.0f));
    const Vec3 vRotQ = qY.rotate(Vec3::forward());
    const Vec3 vRotM = qY.toMat4().transformDirection(Vec3::forward());
    AGI_EXPECT(nearlyEqual(vRotQ.x, 1.0f, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(vRotQ.z, 0.0f, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(vRotQ.x, vRotM.x, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(vRotQ.y, vRotM.y, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(vRotQ.z, vRotM.z, 1.0e-4f));

    const Quat qArbitrary = Quat::fromEuler(radians(33.0f), radians(-47.0f), radians(19.0f));
    const Vec3 testVec{1.5f, -2.0f, 3.25f};
    const Vec3 a = qArbitrary.rotate(testVec);
    const Vec3 b = qArbitrary.toMat4().transformDirection(testVec);
    AGI_EXPECT(nearlyEqual(a.x, b.x, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(a.y, b.y, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(a.z, b.z, 1.0e-4f));
}

void testMatricesAndTransforms() {
    using namespace agi::math;

    agi::Transform tr{};
    tr.position = {3.0f, 1.5f, -4.0f};
    tr.rotation = Quat::fromEuler(radians(15.0f), radians(40.0f), radians(-10.0f));
    tr.scale    = {2.0f, 0.5f, 1.25f};

    const Mat4 world    = tr.worldMatrix();
    const Mat4 worldInv = world.inverse();
    const Mat4 prod     = world * worldInv;

    for (agi::usize row = 0; row < 4; ++row) {
        for (agi::usize col = 0; col < 4; ++col) {
            const agi::f32 expected = (row == col) ? 1.0f : 0.0f;
            AGI_EXPECT(nearlyEqual(prod.m[row][col], expected, 1.0e-4f));
        }
    }

    const Mat4 proj    = Mat4::perspectiveFovLH(radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
    const Vec3 nearNdc = proj.transformPoint({0.0f, 0.0f, 0.1f});
    const Vec3 farNdc  = proj.transformPoint({0.0f, 0.0f, 100.0f});
    AGI_EXPECT(nearlyEqual(nearNdc.z, 0.0f, 1.0e-4f));
    AGI_EXPECT(nearlyEqual(farNdc.z, 1.0f, 1.0e-4f));
}

void testPrimitiveWindingAndNormals() {
    using namespace agi::math;

    auto verifyMesh = [](const agi::MeshData& mesh, agi::f32 minNormalDot) {
        AGI_EXPECT(!mesh.vertices.empty());
        AGI_EXPECT(!mesh.indices.empty());
        AGI_EXPECT(mesh.indices.size() % 3 == 0);

        for (agi::usize i = 0; i < mesh.indices.size(); i += 3) {
            const agi::Vertex& v0 = mesh.vertices[mesh.indices[i + 0]];
            const agi::Vertex& v1 = mesh.vertices[mesh.indices[i + 1]];
            const agi::Vertex& v2 = mesh.vertices[mesh.indices[i + 2]];

            const Vec3 e1    = v1.position - v0.position;
            const Vec3 e2    = v2.position - v0.position;
            const Vec3 cross = Vec3::cross(e1, e2);
            if (cross.lengthSquared() < 1.0e-10f) {
                continue;
            }
            const Vec3 faceNormal = cross.normalized();
            const Vec3 avgNormal  = (v0.normal + v1.normal + v2.normal).normalized();
            AGI_EXPECT(Vec3::dot(faceNormal, avgNormal) > minNormalDot);
        }
    };

    const agi::MeshData cube   = agi::Primitives::buildCubeData(1.0f);
    const agi::MeshData plane  = agi::Primitives::buildPlaneData(10.0f, 10.0f, 4, 2.0f);
    const agi::MeshData sphere = agi::Primitives::buildSphereData(0.5f, 16, 12);

    AGI_EXPECT(cube.vertices.size() == 24);
    AGI_EXPECT(cube.indices.size() == 36);
    verifyMesh(cube, 0.99f);
    verifyMesh(plane, 0.99f);
    verifyMesh(sphere, 0.90f);
}

void testPhysicsMaterialBounceAndSettle() {
    using namespace agi;

    auto runDropSimulation = [](const PhysicsMaterial& mat, f32& outFirstPeakY, f32& outFinalY, f32& outFinalSpeed) {
        PhysicsWorld world{};
        // Static concrete floor: top surface at y = 0.0 (center y = -0.5, halfExtent.y = 0.5)
        world.createBody(
            BodyType::Static,
            Collider::makeBox({20.0f, 0.5f, 20.0f}),
            PhysicsMaterial::stone(),
            {0.0f, -0.5f, 0.0f}
        );

        // Drop 1x1x1 cube from y = 4.5m (bottom at 4.0m above floor)
        const agi::BodyHandle cubeHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            mat,
            {0.0f, 4.5f, 0.0f}
        );
        const agi::BodyHandle cubeId = cubeHandle;

        bool hitFloorOnce = false;
        outFirstPeakY     = 0.5f;

        // Simulate 12 seconds (analytical bounce time from 4m for e=0.85 rubber is ~9.9s + 0.6s sleep)
        constexpr f32 dt = 1.0f / 120.0f;
        for (int step = 0; step < 120 * 12; ++step) {
            world.stepFixed(dt);
            const RigidBody* b = world.getBody(cubeId);
            if (!hitFloorOnce && b->position.y <= 0.55f && b->linearVelocity.y > 0.0f) {
                hitFloorOnce = true;
            }
            if (hitFloorOnce && b->position.y > outFirstPeakY) {
                outFirstPeakY = b->position.y;
            }
        }

        const RigidBody* finalBody = world.getBody(cubeId);
        outFinalY     = finalBody->position.y;
        outFinalSpeed = finalBody->linearVelocity.length();
    };

    f32 peakRubber = 0.0f, finalYRubber = 0.0f, speedRubber = 0.0f;
    f32 peakWood   = 0.0f, finalYWood   = 0.0f, speedWood   = 0.0f;
    f32 peakMetal  = 0.0f, finalYMetal  = 0.0f, speedMetal  = 0.0f;
    f32 peakIce    = 0.0f, finalYIce    = 0.0f, speedIce    = 0.0f;

    runDropSimulation(PhysicsMaterial::rubber(), peakRubber, finalYRubber, speedRubber);
    runDropSimulation(PhysicsMaterial::wood(),   peakWood,   finalYWood,   speedWood);
    runDropSimulation(PhysicsMaterial::metal(),  peakMetal,  finalYMetal,  speedMetal);
    runDropSimulation(PhysicsMaterial::ice(),    peakIce,    finalYIce,    speedIce);

    // 1. Strict physical bounce ordering: Rubber >> Wood > Metal > Ice
    AGI_EXPECT(peakRubber > 2.8f); // Dropped 4m with e=0.85 -> ~0.5 + 4.0*(0.85^2) ≈ 3.39m!
    AGI_EXPECT(peakRubber > peakWood + 1.2f);
    AGI_EXPECT(peakWood > peakMetal + 0.15f);
    AGI_EXPECT(peakMetal > peakIce);

    // 2. All materials must settle cleanly on the floor at y = 0.50m without sinking or jittering
    AGI_EXPECT(math::nearlyEqual(finalYRubber, 0.5f, 0.01f) && speedRubber < 0.01f);
    AGI_EXPECT(math::nearlyEqual(finalYWood,   0.5f, 0.01f) && speedWood   < 0.01f);
    AGI_EXPECT(math::nearlyEqual(finalYMetal,  0.5f, 0.01f) && speedMetal  < 0.01f);
    AGI_EXPECT(math::nearlyEqual(finalYIce,    0.5f, 0.01f) && speedIce    < 0.01f);
}

void testPhysicsFrictionSlidingAndRampHold() {
    using namespace agi;

    // Part A: Horizontal sliding stopping distance on Stone floor: Ice >> Metal > Wood > Rubber
    auto measureSlideDistance = [](const PhysicsMaterial& mat) -> f32 {
        PhysicsWorld world{};
        world.createBody(
            BodyType::Static,
            Collider::makeBox({100.0f, 0.5f, 10.0f}),
            PhysicsMaterial::stone(),
            {0.0f, -0.5f, 0.0f}
        );

        const agi::BodyHandle blockHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            mat,
            {0.0f, 0.5f, 0.0f}
        );
        agi::RigidBody& block = *world.getBodyMut(blockHandle);
        block.linearVelocity = {6.0f, 0.0f, 0.0f};
        const agi::BodyHandle id      = blockHandle;

        constexpr f32 dt = 1.0f / 120.0f;
        for (int step = 0; step < 120 * 4; ++step) {
            world.stepFixed(dt);
        }
        return world.getBody(id)->position.x;
    };

    const f32 distRubber = measureSlideDistance(PhysicsMaterial::rubber());
    const f32 distWood   = measureSlideDistance(PhysicsMaterial::wood());
    const f32 distMetal  = measureSlideDistance(PhysicsMaterial::metal());
    const f32 distIce    = measureSlideDistance(PhysicsMaterial::ice());

    AGI_EXPECT(distIce > distMetal + 5.0f);
    AGI_EXPECT(distMetal > distWood);
    AGI_EXPECT(distWood > distRubber);
    AGI_EXPECT(distRubber > 0.5f);

    // Part B: 20-degree inclined ramp (tan(20°) ≈ 0.364):
    // Rubber (combined static friction ~0.865) MUST grip and remain motionless on the ramp,
    // while Ice (combined static friction 0.03) MUST slide down the ramp!
    auto measureRampSlip = [](const PhysicsMaterial& mat) -> f32 {
        PhysicsWorld world{};
        const f32 rampAngle     = math::radians(20.0f);
        const math::Quat rampRot = math::Quat::fromAxisAngle(math::Vec3::unitZ(), rampAngle);

        world.createBody(
            BodyType::Static,
            Collider::makeBox({8.0f, 0.5f, 4.0f}),
            PhysicsMaterial::stone(),
            {0.0f, 0.0f, 0.0f},
            rampRot
        );

        const math::Vec3 rampUp = rampRot.rotate(math::Vec3::up());
        const math::Vec3 startPos = rampUp * (0.5f + 0.5f);

        const agi::BodyHandle boxHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            mat,
            startPos,
            rampRot
        );
        const agi::BodyHandle id = boxHandle;

        constexpr f32 dt = 1.0f / 120.0f;
        for (int step = 0; step < 120 * 2; ++step) {
            world.stepFixed(dt);
        }
        return (world.getBody(id)->position - startPos).length();
    };

    const f32 slipRubber = measureRampSlip(PhysicsMaterial::rubber());
    const f32 slipIce    = measureRampSlip(PhysicsMaterial::ice());

    AGI_EXPECT(slipRubber < 0.03f); // Static friction holds Rubber firmly on 20° slope!
    AGI_EXPECT(slipIce > 3.0f);     // Ice slides rapidly down the 20° slope!
}

void testMomentumConservationAndOffCenterTorque() {
    using namespace agi;

    // 1. Heavy Metal cube (7850 kg) hitting light Wood cube (650 kg) in zero-gravity vacuum
    {
        PhysicsConfig cfg{};
        cfg.gravity = math::Vec3::zero();
        PhysicsWorld world{cfg};

        PhysicsMaterial metal = PhysicsMaterial::metal();
        PhysicsMaterial wood  = PhysicsMaterial::wood();
        metal.linearDamping   = 0.0f;
        wood.linearDamping    = 0.0f;

        const agi::BodyHandle bMetalHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            metal,
            {-2.0f, 0.0f, 0.0f}
        );
        agi::RigidBody& bMetal = *world.getBodyMut(bMetalHandle);
        bMetal.linearVelocity = {5.0f, 0.0f, 0.0f};
        const agi::BodyHandle metalId  = bMetalHandle;
        const f32 metalMass   = bMetal.mass;

        const agi::BodyHandle bWoodHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            wood,
            {0.0f, 0.0f, 0.0f}
        );
        agi::RigidBody& bWood = *world.getBodyMut(bWoodHandle);
        const agi::BodyHandle woodId = bWoodHandle;
        const f32 woodMass  = bWood.mass;

        const f32 initialMomentumX = metalMass * 5.0f;

        for (int step = 0; step < 120; ++step) {
            world.stepFixed(1.0f / 120.0f);
        }

        const RigidBody* mAfter = world.getBody(metalId);
        const RigidBody* wAfter = world.getBody(woodId);
        const f32 finalMomentumX = metalMass * mAfter->linearVelocity.x + woodMass * wAfter->linearVelocity.x;

        // Momentum must be conserved!
        AGI_EXPECT(math::nearlyEqual(initialMomentumX, finalMomentumX, initialMomentumX * 1.0e-3f));
        // Heavy metal keeps moving forward fast (> 3.5 m/s), while light wood is launched even faster (> 5.5 m/s)!
        AGI_EXPECT(mAfter->linearVelocity.x > 3.5f);
        AGI_EXPECT(wAfter->linearVelocity.x > 5.5f);
    }

    // 2. Off-center sphere impact induces 3D angular spin on OBB
    {
        PhysicsConfig cfg{};
        cfg.gravity = math::Vec3::zero();
        PhysicsWorld world{cfg};

        const agi::BodyHandle targetHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 1.0f, 0.5f}),
            PhysicsMaterial::wood(),
            {0.0f, 0.0f, 0.0f}
        );
        const agi::BodyHandle targetId = targetHandle;

        const agi::BodyHandle strikerHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeSphere(0.25f),
            PhysicsMaterial::metal(),
            {-2.0f, 0.85f, 0.0f} // Hits near top edge (+Y = +0.85) moving +X -> induces clockwise Z spin!
        );
        agi::RigidBody& striker = *world.getBodyMut(strikerHandle);
        striker.linearVelocity = {8.0f, 0.0f, 0.0f};

        for (int step = 0; step < 60; ++step) {
            world.stepFixed(1.0f / 120.0f);
        }

        const RigidBody* tAfter = world.getBody(targetId);
        AGI_EXPECT(tAfter->angularVelocity.length() > 1.0f);
    }
}

void testFiveCubeStackAndHighSpeedCcd() {
    using namespace agi;

    // 1. 5-Cube Vertical Tower Stability over 5 seconds (600 physics steps)
    {
        PhysicsWorld world{};
        world.createBody(
            BodyType::Static,
            Collider::makeBox({20.0f, 0.5f, 20.0f}),
            PhysicsMaterial::stone(),
            {0.0f, -0.5f, 0.0f}
        );

        std::vector<agi::BodyHandle> stackIds;
        for (int i = 0; i < 5; ++i) {
            const agi::BodyHandle boxHandle = world.createBody(
                BodyType::Dynamic,
                Collider::makeBox({0.5f, 0.5f, 0.5f}),
                PhysicsMaterial::wood(),
                {0.0f, 0.5f + static_cast<f32>(i) * 1.0f, 0.0f}
            );
            stackIds.push_back(boxHandle);
        }

        for (int step = 0; step < 120 * 5; ++step) {
            world.stepFixed(1.0f / 120.0f);
        }

        for (int i = 0; i < 5; ++i) {
            const RigidBody* b      = world.getBody(stackIds[static_cast<usize>(i)]);
            const f32 expectedHeight = 0.5f + static_cast<f32>(i) * 1.0f;
            AGI_EXPECT(std::fabs(b->position.x) < 0.02f);
            AGI_EXPECT(std::fabs(b->position.z) < 0.02f);
            AGI_EXPECT(math::nearlyEqual(b->position.y, expectedHeight, 0.03f));
        }
    }

    // 2. High-Speed 75 m/s Projectile vs Thin 0.24m Wall (CCD Anti-Tunneling)
    {
        PhysicsWorld world{};
        // Thin vertical stone wall at x = 2.0 (halfExtent.x = 0.12 -> total thickness 0.24m)
        world.createBody(
            BodyType::Static,
            Collider::makeBox({0.12f, 3.0f, 3.0f}),
            PhysicsMaterial::stone(),
            {2.0f, 1.5f, 0.0f}
        );

        // Fast rubber sphere launched at 75 m/s (without CCD, 75/120 = 0.625m/step would jump straight past 0.24m wall!)
        const agi::BodyHandle bulletHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeSphere(0.20f),
            PhysicsMaterial::rubber(),
            {0.0f, 1.5f, 0.0f}
        );
        agi::RigidBody& bullet = *world.getBodyMut(bulletHandle);
        bullet.linearVelocity = {75.0f, 0.0f, 0.0f};
        const agi::BodyHandle bulletId = bulletHandle;

        for (int step = 0; step < 30; ++step) {
            world.stepFixed(1.0f / 120.0f);
        }

        const RigidBody* after = world.getBody(bulletId);
        // Must have rebounded to the left of the wall (x < 2.0) with negative X velocity!
        AGI_EXPECT(after->position.x < 1.9f);
        AGI_EXPECT(after->linearVelocity.x < -10.0f);
    }
}

void testRotatedCubeTumbleAndSphereRolling() {
    using namespace agi;

    // 1. Tilted 3D Cubes (corner-first impact) must never tunnel below floor and must settle flat on a face!
    const PhysicsMaterial mats[4] = {
        PhysicsMaterial::rubber(),
        PhysicsMaterial::metal(),
        PhysicsMaterial::wood(),
        PhysicsMaterial::stone()
    };

    for (const PhysicsMaterial& mat : mats) {
        PhysicsWorld world{};
        world.createBody(
            BodyType::Static,
            Collider::makeBox({25.0f, 0.5f, 25.0f}),
            PhysicsMaterial::stone(),
            {0.0f, -0.5f, 0.0f}
        );

        const math::Quat tilted = math::Quat::fromEuler(
            math::radians(35.0f),
            math::radians(28.0f),
            math::radians(19.0f)
        );

        const agi::BodyHandle cubeHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            mat,
            {0.0f, 3.2f, 0.0f},
            tilted
        );
        const agi::BodyHandle id = cubeHandle;

        f32 minObservedCenterY = 10.0f;
        for (int step = 0; step < 120 * 12; ++step) {
            world.stepFixed(1.0f / 120.0f);
            const RigidBody* b = world.getBody(id);
            minObservedCenterY = std::min(minObservedCenterY, b->position.y);
        }

        const RigidBody* settled = world.getBody(id);
        const math::Mat3 rot     = math::Mat3::fromQuat(settled->rotation);
        const f32 maxAxisAlignY  = std::max({
            std::fabs(rot.column(0).y),
            std::fabs(rot.column(1).y),
            std::fabs(rot.column(2).y)
        });

        // Center never penetrated deep into floor, and cube settled flat on one of its 6 faces!
        AGI_EXPECT(minObservedCenterY > 0.35f);
        AGI_EXPECT(maxAxisAlignY > 0.995f);
        AGI_EXPECT(math::nearlyEqual(settled->position.y, 0.5f, 0.015f));
        AGI_EXPECT(settled->linearVelocity.length() < 0.02f);
    }

    // 2. Sphere 45° Ramp Deflection + Rolling Resistance (Metal sphere rolls further than Rubber sphere)
    auto measureSphereRoll = [](const PhysicsMaterial& mat) -> f32 {
        PhysicsWorld world{};
        world.createBody(
            BodyType::Static,
            Collider::makeBox({100.0f, 0.5f, 10.0f}),
            PhysicsMaterial::stone(),
            {0.0f, -0.5f, 0.0f}
        );

        const agi::BodyHandle ballHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeSphere(0.5f),
            mat,
            {0.0f, 0.5f, 0.0f}
        );
        agi::RigidBody& ball = *world.getBodyMut(ballHandle);
        ball.linearVelocity = {6.0f, 0.0f, 0.0f};
        const agi::BodyHandle id     = ballHandle;

        for (int step = 0; step < 120 * 6; ++step) {
            world.stepFixed(1.0f / 120.0f);
        }
        return world.getBody(id)->position.x;
    };

    const f32 metalRollDist  = measureSphereRoll(PhysicsMaterial::metal());
    const f32 rubberRollDist = measureSphereRoll(PhysicsMaterial::rubber());
    AGI_EXPECT(metalRollDist > rubberRollDist + 1.5f);

    // 3. Rubber Sphere dropped onto a 45° angled deflector block must deflect sideways (+X)!
    {
        PhysicsWorld world{};
        const math::Quat angle45 = math::Quat::fromAxisAngle(math::Vec3::unitZ(), math::radians(-45.0f));
        world.createBody(
            BodyType::Static,
            Collider::makeBox({3.0f, 0.3f, 3.0f}),
            PhysicsMaterial::stone(),
            {0.0f, 1.0f, 0.0f},
            angle45
        );

        const agi::BodyHandle ballHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeSphere(0.4f),
            PhysicsMaterial::rubber(),
            {0.0f, 4.0f, 0.0f}
        );
        const agi::BodyHandle ballId = ballHandle;

        for (int step = 0; step < 120; ++step) {
            world.stepFixed(1.0f / 120.0f);
        }
        AGI_EXPECT(world.getBody(ballId)->position.x > 1.0f);
    }

    // 4. Coplanar Tile Seam Crossing (Concrete -> Ice -> Concrete) at BOTH slow creep & high speed:
    //    Proves zero internal-edge snagging AND dynamic friction transition across floor zones!
    {
        PhysicsWorld world{};
        // Tile 1: Stone [-5..0], Tile 2: Ice [0..10], Tile 3: Stone [10..25], all flush at y = 0.0
        world.createBody(BodyType::Static, Collider::makeBox({2.5f, 0.5f, 4.0f}), PhysicsMaterial::stone(), {-2.5f, -0.5f, 0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({5.0f, 0.5f, 4.0f}), PhysicsMaterial::ice(),   { 5.0f, -0.5f, 0.0f});
        world.createBody(BodyType::Static, Collider::makeBox({7.5f, 0.5f, 4.0f}), PhysicsMaterial::stone(), {17.5f, -0.5f, 0.0f});

        // Rubber cube sliding across seam x = 0 onto Ice and then braking on Stone at x = 10!
        const agi::BodyHandle sliderHandle = world.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            PhysicsMaterial::rubber(),
            {-0.6f, 0.5f, 0.0f}
        );
        agi::RigidBody& slider = *world.getBodyMut(sliderHandle);
        slider.linearVelocity = {5.5f, 0.0f, 0.0f};
        const agi::BodyHandle id       = sliderHandle;

        // First settle 2 steps, then slide across x = 0 seam and all 10m of Ice onto Stone at x > 10!
        for (int step = 0; step < 120 * 5; ++step) {
            world.stepFixed(1.0f / 120.0f);
            // Must never get kicked upward or snagged at seams x = 0 or x = 10!
            AGI_EXPECT(std::fabs(world.getBody(id)->position.y - 0.5f) < 0.02f);
        }

        // Because Ice had near-zero friction (CombineMode::Minimum = 0.015), the Rubber cube glided
        // effortlessly across the entire 10m Ice Rink and came to a stop on the Stone tile (x > 10)!
        const RigidBody* endState = world.getBody(id);
        AGI_EXPECT(endState->position.x > 10.2f && endState->position.x < 16.0f);
        AGI_EXPECT(endState->linearVelocity.length() < 0.02f);
    }
}

void testInputSceneAndRaycast() {
    agi::InputSystem input{};
    AGI_EXPECT(!input.isKeyDown(agi::Key::W));

    input.onKeyStateChanged(static_cast<agi::u16>(agi::Key::W), true);
    AGI_EXPECT(input.isKeyDown(agi::Key::W));
    AGI_EXPECT(input.wasKeyPressed(agi::Key::W));

    input.beginFrame();
    AGI_EXPECT(input.isKeyDown(agi::Key::W));
    AGI_EXPECT(!input.wasKeyPressed(agi::Key::W));

    input.onKeyStateChanged(static_cast<agi::u16>(agi::Key::W), false);
    AGI_EXPECT(!input.isKeyDown(agi::Key::W));
    AGI_EXPECT(input.wasKeyReleased(agi::Key::W));

    agi::PhysicsWorld world{};
    const agi::BodyHandle boxHandle = world.createBody(
        agi::BodyType::Static,
        agi::Collider::makeBox({1.0f, 1.0f, 1.0f}),
        agi::PhysicsMaterial::metal(),
        {0.0f, 1.0f, 5.0f}
    );
    const agi::BodyHandle expectedId = boxHandle;

    const agi::RaycastHit hit = world.raycast({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 20.0f);
    AGI_EXPECT(hit.hit);
    AGI_EXPECT(hit.body == expectedId);
    AGI_EXPECT(agi::math::nearlyEqual(hit.distance, 4.0f, 1.0e-3f));
}

void testHeadlessRenderCubeMovementAndLighting() {
    agi::GraphicsDevice device{};
    agi::GraphicsDeviceDesc desc{};
    desc.nativeWindowHandle = nullptr;
    desc.width              = 320;
    desc.height             = 180;
    desc.vsync              = false;

    AGI_EXPECT(device.initialize(desc));

    agi::Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));

    agi::Scene scene{};
    scene.camera().setPerspective(agi::math::radians(60.0f), 320.0f / 180.0f, 0.1f, 100.0f);
    scene.camera().setPosition({0.0f, 2.8f, -5.5f});
    scene.camera().lookAt({0.0f, 0.5f, 0.0f});

    auto checker   = agi::Texture2D::createCheckerboard(device, 128, 4, {0.8f, 0.8f, 0.85f, 1.0f}, {0.4f, 0.42f, 0.48f, 1.0f});
    auto cubeMesh  = agi::Primitives::createCube(device, 1.0f);
    auto floorMesh = agi::Primitives::createPlane(device, 20.0f, 20.0f, 10, 5.0f);
    AGI_EXPECT(checker != nullptr && cubeMesh != nullptr && floorMesh != nullptr);

    const agi::EntityHandle floorHandle = scene.createEntity("Floor");
    agi::Entity& floor            = *scene.get(floorHandle);
    floor.mesh                    = floorMesh;
    floor.castsShadow             = false;
    floor.material.albedoTexture  = checker;

    const agi::EntityHandle cubeHandle = scene.createEntity("Cube");
    agi::Entity& cube       = *scene.get(cubeHandle);
    cube.mesh               = cubeMesh;
    cube.castsShadow        = true;
    cube.transform.position = {-1.5f, 0.5f, 0.0f};
    cube.material.baseColor = {0.95f, 0.35f, 0.15f, 1.0f};

    device.beginFrame({0.1f, 0.15f, 0.25f, 1.0f});
    renderer.renderScene(device, scene);
    device.endFrame();

    AGI_EXPECT(renderer.lastFrameStats().drawCalls == 2);
    AGI_EXPECT(renderer.lastFrameStats().shadowDrawCalls == 1);

    std::vector<agi::u32> frame1{};
    agi::u32 w1 = 0, h1 = 0;
    AGI_EXPECT(device.readBackbufferRGBA8(frame1, w1, h1));
    AGI_EXPECT(w1 == 320 && h1 == 180);

    cube.transform.position = {+1.5f, 0.5f, 0.0f};
    device.beginFrame({0.1f, 0.15f, 0.25f, 1.0f});
    renderer.renderScene(device, scene);
    device.endFrame();

    std::vector<agi::u32> frame2{};
    agi::u32 w2 = 0, h2 = 0;
    AGI_EXPECT(device.readBackbufferRGBA8(frame2, w2, h2));

    agi::usize changedPixels = 0;
    for (agi::usize i = 0; i < frame1.size(); ++i) {
        if (frame1[i] != frame2[i]) {
            ++changedPixels;
        }
    }
    AGI_EXPECT(changedPixels > 500);

    device.waitIdle();
}

void testUploadArenaCapacityOverflowAndGrowth() {
    using namespace agi;

    // 1. Hard-capped 1024-byte upload arena: exact boundary fit, invalid argument handling,
    //    and non-corrupting overflow (never returning gpuBase on failure).
    {
        GraphicsDevice device{};
        GraphicsDeviceDesc desc{};
        desc.nativeWindowHandle       = nullptr;
        desc.width                    = 160;
        desc.height                   = 120;
        desc.vsync                    = false;
        desc.frameUploadArenaBytes    = 1024;
        desc.maxFrameUploadArenaBytes = 1024;
        desc.allowUploadArenaGrowth   = false;

        AGI_EXPECT(device.initialize(desc));

        device.beginFrame({0.0f, 0.0f, 0.0f, 1.0f});

        // Invalid requests must fail cleanly without advancing offset or returning gpuBase
        AGI_EXPECT(!device.allocateFrameUpload(0, 256).isValid());
        AGI_EXPECT(!device.allocateFrameUpload(64, 0).isValid());
        AGI_EXPECT(!device.allocateFrameUpload(64, 3).isValid());
        AGI_EXPECT(!device.allocateFrameUpload(std::numeric_limits<usize>::max(), 256).isValid());

        const FrameUploadAllocation a1 = device.allocateFrameUpload(160, 256);
        const FrameUploadAllocation a2 = device.allocateFrameUpload(160, 256);
        const FrameUploadAllocation a3 = device.allocateFrameUpload(160, 256);
        const FrameUploadAllocation a4 = device.allocateFrameUpload(160, 256);

        AGI_EXPECT(a1.isValid() && a2.isValid() && a3.isValid() && a4.isValid());
        AGI_EXPECT((a1.gpuAddress % 256u) == 0u);
        AGI_EXPECT(a2.gpuAddress == a1.gpuAddress + 256u);
        AGI_EXPECT(a3.gpuAddress == a2.gpuAddress + 256u);
        AGI_EXPECT(a4.gpuAddress == a3.gpuAddress + 256u);

        const u32 sentinel = 0xDEADBEEFu;
        std::memcpy(a1.cpuPtr, &sentinel, sizeof(sentinel));

        // Arena is now 100% full (1024 / 1024 bytes): 5th allocation must fail cleanly
        const FrameUploadAllocation overflowAlloc = device.allocateFrameUpload(16, 256);
        AGI_EXPECT(!overflowAlloc.isValid());
        AGI_EXPECT(overflowAlloc.gpuAddress == 0u);
        AGI_EXPECT(overflowAlloc.gpuAddress != a1.gpuAddress);
        AGI_EXPECT(overflowAlloc.cpuPtr == nullptr);

        // Verify sentinel at gpuBase (a1) was NOT overwritten or corrupted
        u32 readBackSentinel = 0;
        std::memcpy(&readBackSentinel, a1.cpuPtr, sizeof(readBackSentinel));
        AGI_EXPECT(readBackSentinel == sentinel);

        const UploadArenaStats cappedStats = device.currentUploadArenaStats();
        AGI_EXPECT(cappedStats.capacityBytes == 1024u);
        AGI_EXPECT(cappedStats.usedBytes == 1024u);
        AGI_EXPECT(cappedStats.allocationCount == 4u);
        AGI_EXPECT(cappedStats.overflowCount >= 1u);

        device.endFrame();

        // Renderer graceful degradation on capped arena. Since the Northern Valley the PerFrameCB
        // (height fog, wind, 8 extra point lights) takes 3 slots of 256 B: 1 PerObjectCB fits.
        Renderer renderer{};
        AGI_EXPECT(renderer.initialize(device));

        Scene scene{};
        scene.directionalLight().castsShadows = false;
        auto cubeMesh = Primitives::createCube(device, 0.5f);
        AGI_EXPECT(cubeMesh != nullptr);

        for (int i = 0; i < 6; ++i) {
            const agi::EntityHandle eHandle = scene.createEntity("CappedCube");
            Entity& e            = *scene.get(eHandle);
            e.mesh               = cubeMesh;
            e.castsShadow        = false;
            e.transform.position = {static_cast<f32>(i) * 0.8f - 2.0f, 0.0f, 4.0f};
        }

        device.beginFrame({0.05f, 0.05f, 0.1f, 1.0f});
        renderer.renderScene(device, scene);
        device.endFrame();

        AGI_EXPECT(renderer.lastFrameStats().drawCalls == 1u);
        AGI_EXPECT(renderer.lastFrameStats().droppedDraws == 5u);

        std::vector<u32> pixels{};
        u32 outW = 0, outH = 0;
        AGI_EXPECT(device.readBackbufferRGBA8(pixels, outW, outH));
        AGI_EXPECT(outW == 160u && outH == 120u);
        device.waitIdle();
    }

    // 2. Growable multi-page upload arena: initial 2048-byte page grows seamlessly to handle 61 CBs (121 before v0.3)
    {
        GraphicsDevice device{};
        GraphicsDeviceDesc desc{};
        desc.nativeWindowHandle       = nullptr;
        desc.width                    = 160;
        desc.height                   = 120;
        desc.vsync                    = false;
        desc.frameUploadArenaBytes    = 2048;
        desc.maxFrameUploadArenaBytes = 4u * 1024u * 1024u;
        desc.allowUploadArenaGrowth   = true;

        AGI_EXPECT(device.initialize(desc));
        Renderer renderer{};
        AGI_EXPECT(renderer.initialize(device));

        Scene scene{};
        auto cubeMesh = Primitives::createCube(device, 0.35f);
        AGI_EXPECT(cubeMesh != nullptr);

        for (int i = 0; i < 60; ++i) {
            const agi::EntityHandle eHandle = scene.createEntity("GrowCube");
            Entity& e            = *scene.get(eHandle);
            e.mesh               = cubeMesh;
            e.castsShadow        = true;
            e.transform.position = {
                static_cast<f32>(i % 10) * 0.6f - 2.7f,
                static_cast<f32>(i / 10) * 0.6f - 1.2f,
                5.0f
            };
        }

        device.beginFrame({0.1f, 0.1f, 0.15f, 1.0f});
        renderer.renderScene(device, scene);
        const UploadArenaStats statsAfterGrow = device.currentUploadArenaStats();
        device.endFrame();

        AGI_EXPECT(renderer.lastFrameStats().shadowDrawCalls == 60u);
        AGI_EXPECT(renderer.lastFrameStats().drawCalls == 60u);
        AGI_EXPECT(renderer.lastFrameStats().droppedDraws == 0u);
        AGI_EXPECT(statsAfterGrow.pageCount >= 2u);
        AGI_EXPECT(statsAfterGrow.overflowCount == 0u);
        // v0.3 (ADR 0005): 1 PerFrameCB + 60 PerObjectCBs shared by shadow and forward
        // passes (v0.2 uploaded each object twice: 121 allocations).
        AGI_EXPECT(statsAfterGrow.usedBytes == (3u + 60u) * 256u); // PerFrameCB: 3 slots since the Northern Valley
        AGI_EXPECT(statsAfterGrow.allocationCount == 61u);

        const u32 pagesSlot0 = statsAfterGrow.pageCount;

        // Render two more frames so slot 0 resets and reuses its already-grown pages without reallocating
        for (int f = 0; f < 2; ++f) {
            device.beginFrame({0.1f, 0.1f, 0.15f, 1.0f});
            renderer.renderScene(device, scene);
            device.endFrame();
        }
        AGI_EXPECT(device.currentUploadArenaStats().pageCount == pagesSlot0);
        AGI_EXPECT(device.currentUploadArenaStats().overflowCount == 0u);
        device.waitIdle();
    }
}

void testGpuInFlightResourceLifetimeAndOutliveSafety() {
    using namespace agi;

    // 1. Mid-frame destruction of Mesh & Texture2D while GPU command list is still open:
    //    neither the GPU resource nor its shader-visible SRV slot may be freed or overwritten
    //    before the GPU finishes executing the frame.
    {
        GraphicsDevice device{};
        GraphicsDeviceDesc desc{};
        desc.nativeWindowHandle = nullptr;
        desc.width              = 160;
        desc.height             = 120;
        desc.vsync              = false;

        AGI_EXPECT(device.initialize(desc));
        Renderer renderer{};
        AGI_EXPECT(renderer.initialize(device));

        Scene scene{};
        scene.directionalLight().castsShadows = false;
        scene.directionalLight().intensity    = 2.2f;
        scene.directionalLight().direction    = {0.0f, 0.0f, 1.0f};
        scene.pointLight().enabled            = false;
        scene.environment().ambientIntensity  = 1.0f;
        scene.environment().skyColor          = {1.0f, 1.0f, 1.0f};
        scene.environment().groundColor       = {1.0f, 1.0f, 1.0f};
        scene.environment().fogStart          = 100.0f;
        scene.environment().fogEnd            = 200.0f;
        scene.camera().setPerspective(math::radians(60.0f), 160.0f / 120.0f, 0.1f, 100.0f);
        scene.camera().setPosition({0.0f, 0.0f, -2.2f});
        scene.camera().lookAt({0.0f, 0.0f, 0.0f});

        // Solid bright-red texture (RGBA8 little-endian: R=255, G=0, B=0, A=255 -> 0xFF0000FF)
        const u32 redPixel = 0xFF0000FFu;
        auto transientTex  = std::make_shared<Texture2D>();
        AGI_EXPECT(transientTex->createRGBA8(device, 1, 1, &redPixel));

        auto transientMesh = Primitives::createCube(device, 1.6f);
        AGI_EXPECT(transientMesh != nullptr);

        const agi::EntityHandle quadHandle = scene.createEntity("TransientRedCube");
        Entity& quad                = *scene.get(quadHandle);
        quad.mesh                   = transientMesh;
        quad.castsShadow            = false;
        quad.material.albedoTexture = transientTex;
        quad.material.baseColor     = {1.0f, 1.0f, 1.0f, 1.0f};
        quad.material.specularStrength = 0.0f;

        device.beginFrame({0.0f, 0.0f, 0.0f, 1.0f});
        renderer.renderScene(device, scene);

        // Drop all CPU references BEFORE endFrame() while command list hasn't even executed yet!
        scene.clearEntities();
        transientMesh.reset();
        transientTex.reset();

        AGI_EXPECT(device.pendingDeferredResourceCount() >= 3u);

        // Immediately allocate a bright-green texture in the SAME open frame:
        // If SRV slot had been prematurely freed, this green texture would overwrite the red SRV!
        const u32 greenPixel = 0xFF00FF00u;
        auto greenTex = std::make_shared<Texture2D>();
        AGI_EXPECT(greenTex->createRGBA8(device, 1, 1, &greenPixel));

        device.endFrame();

        std::vector<u32> pixels{};
        u32 outW = 0, outH = 0;
        AGI_EXPECT(device.readBackbufferRGBA8(pixels, outW, outH));
        AGI_EXPECT(outW == 160u && outH == 120u);

        // Center pixel must be dominantly RED, proving neither the mesh VB/IB nor the red SRV was corrupted
        const u32 centerPx = pixels[(outH / 2u) * outW + (outW / 2u)];
        const u32 r        = (centerPx >> 0u) & 0xFFu;
        const u32 g        = (centerPx >> 8u) & 0xFFu;
        const u32 b        = (centerPx >> 16u) & 0xFFu;
        AGI_EXPECT(r > 120u);
        AGI_EXPECT(r > g * 3u + 30u);
        AGI_EXPECT(r > b * 3u + 30u);

        // readBackbufferRGBA8 synchronized GPU idle, so deferred resources must now be reclaimed
        AGI_EXPECT(device.pendingDeferredResourceCount() == 0u);
    }

    // 2. Resource outliving GraphicsDevice shutdown & destruction must never dereference dangling pointers
    {
        std::shared_ptr<Mesh> outlivingMesh;
        std::shared_ptr<Texture2D> outlivingTex;
        {
            GraphicsDevice shortLivedDevice{};
            GraphicsDeviceDesc desc{};
            desc.nativeWindowHandle = nullptr;
            desc.width              = 64;
            desc.height             = 64;
            desc.vsync              = false;
            AGI_EXPECT(shortLivedDevice.initialize(desc));

            outlivingMesh = Primitives::createCube(shortLivedDevice, 1.0f);
            outlivingTex  = Texture2D::createWhite(shortLivedDevice);
            AGI_EXPECT(outlivingMesh != nullptr && outlivingTex != nullptr);

            shortLivedDevice.shutdown();
        }
        // Destructors of outlivingMesh and outlivingTex run here after GraphicsDevice is gone
        outlivingMesh.reset();
        outlivingTex.reset();
        AGI_EXPECT(outlivingMesh == nullptr && outlivingTex == nullptr);
    }
}

void testMemoryAndGraphicsResourceMetrics() {
    using namespace agi;

    // 1. CPU per-frame heap allocation tracking (unaligned & over-aligned allocations)
    MemoryTracker::beginFrame();
    {
        std::vector<u64> dynamicVec;
        dynamicVec.reserve(256);
        for (u64 i = 0; i < 256; ++i) {
            dynamicVec.push_back(i);
        }

        struct alignas(64) CacheAlignedBlock {
            u64 payload[8]{};
        };
        auto* alignedBlock = new CacheAlignedBlock{};
        alignedBlock->payload[0] = 42u;
        AGI_EXPECT(alignedBlock->payload[0] == 42u);
        delete alignedBlock;
    }
    MemoryTracker::endFrame();

    const CpuFrameMemoryStats cpuMem = MemoryTracker::lastFrameStats();
    if constexpr (MemoryTracker::isEnabled()) {
        AGI_EXPECT(cpuMem.frameAllocations >= 2u);
        AGI_EXPECT(cpuMem.frameDeallocations >= 2u);
        AGI_EXPECT(cpuMem.frameBytesAllocated >= 256u * sizeof(u64) + 64u);
        AGI_EXPECT(cpuMem.frameBytesFreed == cpuMem.frameBytesAllocated);
        AGI_EXPECT(cpuMem.peakLiveBytes >= cpuMem.liveBytes);
    } else {
        AGI_EXPECT(cpuMem.frameAllocations == 0u);
        AGI_EXPECT(cpuMem.frameBytesAllocated == 0u);
    }

    // 2. Graphics memory, upload arena utilization, descriptors, and DXGI VRAM budget
    GraphicsDevice device{};
    GraphicsDeviceDesc desc{};
    desc.nativeWindowHandle    = nullptr;
    desc.width                 = 320;
    desc.height                = 180;
    desc.vsync                 = false;
    desc.frameUploadArenaBytes = 64u * 1024u;
    AGI_EXPECT(device.initialize(desc));

    const GraphicsMemoryStats baseGpuMem = device.queryMemoryStats();
    const u32 expectedBaseBuffers = 2u + (device.isGpuProfilingActive() ? 1u : 0u);
    AGI_EXPECT(baseGpuMem.rtvUsed == 2u && baseGpuMem.rtvCapacity == 8u);
    AGI_EXPECT(baseGpuMem.dsvUsed == 1u && baseGpuMem.dsvCapacity == 8u);
    AGI_EXPECT(baseGpuMem.srvUsed == 0u && baseGpuMem.srvCapacity == 1024u);
    AGI_EXPECT(baseGpuMem.liveBufferCount == expectedBaseBuffers);
    AGI_EXPECT(baseGpuMem.liveTextureCount == 3u); // 2 offscreen RTs + 1 main depth buffer
    AGI_EXPECT((baseGpuMem.vramBudgetBytes > 0u) || (baseGpuMem.sharedMemoryBudgetBytes > 0u));

    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));

    auto cubeMesh = Primitives::createCube(device, 1.0f);
    auto texA     = Texture2D::createCheckerboard(device, 64, 4, {1, 1, 1, 1}, {0, 0, 0, 1});
    AGI_EXPECT(cubeMesh != nullptr && texA != nullptr);

    const GraphicsMemoryStats loadedGpuMem = device.queryMemoryStats();
    // Renderer adds 1 shadow map (1 DSV + 1 SRV) + 1 white texture (1 SRV); texA adds 1 SRV; cubeMesh adds VB + IB
    AGI_EXPECT(loadedGpuMem.dsvUsed == 2u);
    AGI_EXPECT(loadedGpuMem.srvUsed == 3u);
    AGI_EXPECT(loadedGpuMem.liveBufferCount == baseGpuMem.liveBufferCount + 2u);
    AGI_EXPECT(loadedGpuMem.liveTextureCount == baseGpuMem.liveTextureCount + 3u);
    AGI_EXPECT(loadedGpuMem.liveBufferPlacedBytes >= loadedGpuMem.liveBufferLogicalBytes);
    AGI_EXPECT(loadedGpuMem.liveTexturePlacedBytes >= loadedGpuMem.liveTextureLogicalBytes);

    Scene scene{};
    const agi::EntityHandle entHandle = scene.createEntity("MemTestCube");
    Entity& ent                = *scene.get(entHandle);
    ent.mesh                   = cubeMesh;
    ent.castsShadow            = true;
    ent.material.albedoTexture = texA;

    device.beginFrame({0.0f, 0.0f, 0.0f, 1.0f});
    renderer.renderScene(device, scene);
    const GraphicsMemoryStats midFrameMem = device.queryMemoryStats();
    device.endFrame();

    // v0.3: 1 PerFrameCB + 1 PerObjectCB shared by shadow and forward = 2 * 256 bytes
    // (v0.2 uploaded the object once per pass: 3 * 256).
    AGI_EXPECT(midFrameMem.activeUploadArena.usedBytes == (3u + 1u) * 256u); // PerFrameCB: 3 slots since the Northern Valley
    AGI_EXPECT(midFrameMem.activeUploadUtilization > 0.0f && midFrameMem.activeUploadUtilization < 1.0f);

    // Release texA and verify descriptor reclamation once GPU finishes
    ent.material.albedoTexture.reset();
    texA.reset();
    device.waitIdle();

    const GraphicsMemoryStats afterFreeMem = device.queryMemoryStats();
    AGI_EXPECT(afterFreeMem.srvUsed == 2u);
    AGI_EXPECT(afterFreeMem.srvPeakUsed >= 3u);
    AGI_EXPECT(afterFreeMem.liveTextureCount == baseGpuMem.liveTextureCount + 2u);
}

void testCpuProfilerZonesHierarchyAndThreads() {
    using namespace agi;

    CpuProfiler::resetHistory();

    // Execute a full simulated + headless rendered frame exercising all 11 required CPU zones
    GraphicsDevice device{};
    GraphicsDeviceDesc desc{};
    desc.nativeWindowHandle = nullptr;
    desc.width              = 160;
    desc.height             = 120;
    desc.vsync              = false;
    AGI_EXPECT(device.initialize(desc));

    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));

    Scene scene{};
    PhysicsWorld physics{};
    auto cubeMesh = Primitives::createCube(device, 1.0f);
    AGI_EXPECT(cubeMesh != nullptr);

    physics.createBody(BodyType::Static, Collider::makeBox({10.0f, 0.5f, 10.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    const agi::EntityHandle dynEntHandle = scene.createEntity("ProfCube");
    Entity& dynEnt = *scene.get(dynEntHandle);
    dynEnt.mesh    = cubeMesh;
    physics.createBody(BodyType::Dynamic, Collider::makeBox({0.5f, 0.5f, 0.5f}), PhysicsMaterial::wood(), {0.0f, 0.5f, 0.0f}, math::Quat::identity(), dynEntHandle);

    // Warm up thread-local profiler state before measuring hot-path zero-allocation invariant
    CpuProfiler::beginFrame();
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::Frame);
    }
    CpuProfiler::endFrame();

    const CpuMemorySnapshot memBeforeScope = MemoryTracker::captureSnapshot();
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::Frame);
        AGI_PROFILE_SCOPE(ProfileZoneId::SceneUpdate);
    }
    const CpuMemoryDelta scopeMemDelta = MemoryTracker::diff(memBeforeScope, MemoryTracker::captureSnapshot());
    AGI_EXPECT(scopeMemDelta.allocations == 0u);

    CpuProfiler::beginFrame();
    {
        AGI_PROFILE_SCOPE(ProfileZoneId::Frame);
        {
            AGI_PROFILE_SCOPE(ProfileZoneId::SceneUpdate);
            physics.stepFixed(1.0f / 120.0f);
            physics.syncToScene(scene);
        }
        device.beginFrame({0.1f, 0.1f, 0.15f, 1.0f});
        renderer.renderScene(device, scene);
        device.endFrame();

        // Also exercise concurrent worker thread scope aggregation (including thread exit carryover)
        std::thread worker([] {
            AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsNarrowphase);
            volatile f32 acc = 0.0f;
            for (int i = 0; i < 2000; ++i) {
                acc += static_cast<f32>(i) * 0.001f;
            }
            (void)acc;
        });
        worker.join();
    }
    CpuProfiler::endFrame();

    const CpuFrameProfile profile = CpuProfiler::lastFrameProfile();
    if constexpr (CpuProfiler::isEnabled()) {
        AGI_EXPECT(profile.frameNumber == 2u);
        AGI_EXPECT(profile.zone(ProfileZoneId::Frame).callCount == 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::SceneUpdate).callCount == 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::PhysicsBroadphase).callCount >= 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::PhysicsNarrowphase).callCount >= 2u);
        AGI_EXPECT(profile.zone(ProfileZoneId::PhysicsNarrowphase).contributingThreads >= 2u);
        AGI_EXPECT(profile.zone(ProfileZoneId::PhysicsSolver).callCount >= 2u);
        AGI_EXPECT(profile.zone(ProfileZoneId::PhysicsSync).callCount == 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::FenceWait).callCount >= 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::RenderPrep).callCount >= 2u);
        AGI_EXPECT(profile.zone(ProfileZoneId::ShadowPass).callCount == 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::ForwardPass).callCount == 1u);
        AGI_EXPECT(profile.zone(ProfileZoneId::CommandSubmission).callCount == 1u);

        // Inclusive Frame time must exceed or equal self time
        AGI_EXPECT(profile.zone(ProfileZoneId::Frame).totalUs >= profile.zone(ProfileZoneId::Frame).selfUs);
        AGI_EXPECT(profile.zone(ProfileZoneId::Frame).totalUs > 0.0);
        AGI_EXPECT(!CpuProfiler::recentHistory().empty());
    } else {
        AGI_EXPECT(profile.frameNumber == 0u);
        AGI_EXPECT(profile.zone(ProfileZoneId::Frame).callCount == 0u);
    }

    device.waitIdle();
}

void runRecursiveSolverScope(int remainingDepth) noexcept {
    if (remainingDepth <= 0) {
        return;
    }
    AGI_PROFILE_SCOPE(agi::ProfileZoneId::PhysicsSolver);
    volatile agi::u32 spin = static_cast<agi::u32>(remainingDepth);
    spin = spin * 1664525u + 1013904223u;
    (void)spin;
    runRecursiveSolverScope(remainingDepth - 1);
}

void testCpuProfilerConcurrentPublicationAndBoundaries() {
    using namespace agi;

    CpuProfiler::resetHistory();

    // 1. Frame-Synchronized Multi-Thread Contract:
    //    Workers start after beginFrame() and quiesce before endFrame() via barrier -> 100% exact per-frame counts.
    {
        constexpr usize kWorkerCount   = 4;
        constexpr u32   kFrames        = 16;
        constexpr u32   kOuterPerFrame = 40;

        std::barrier syncPoint(static_cast<std::ptrdiff_t>(kWorkerCount + 1));
        std::vector<std::thread> workers;
        workers.reserve(kWorkerCount);

        for (usize w = 0; w < kWorkerCount; ++w) {
            workers.emplace_back([&] {
                for (u32 f = 0; f < kFrames; ++f) {
                    syncPoint.arrive_and_wait(); // Wait for beginFrame()
                    for (u32 i = 0; i < kOuterPerFrame; ++i) {
                        AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsBroadphase);
                        {
                            AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsNarrowphase);
                        }
                        {
                            AGI_PROFILE_SCOPE(ProfileZoneId::PhysicsNarrowphase);
                        }
                    }
                    for (u32 r = 0; r < 10u; ++r) {
                        runRecursiveSolverScope(2); // 2 nested exits per call -> 20 calls/thread
                    }
                    CpuProfiler::publishThread();
                    syncPoint.arrive_and_wait(); // Signal completion before endFrame()
                }
            });
        }

        for (u32 f = 0; f < kFrames; ++f) {
            CpuProfiler::beginFrame();
            syncPoint.arrive_and_wait(); // Release workers into frame window
            syncPoint.arrive_and_wait(); // Wait for workers to finish before harvesting
            CpuProfiler::endFrame();

            const CpuFrameProfile prof = CpuProfiler::lastFrameProfile();
            if constexpr (CpuProfiler::isEnabled()) {
                const CpuZoneStats& broad  = prof.zone(ProfileZoneId::PhysicsBroadphase);
                const CpuZoneStats& narrow = prof.zone(ProfileZoneId::PhysicsNarrowphase);
                const CpuZoneStats& solver = prof.zone(ProfileZoneId::PhysicsSolver);

                AGI_EXPECT(broad.callCount == kWorkerCount * kOuterPerFrame);
                AGI_EXPECT(broad.contributingThreads == kWorkerCount);
                AGI_EXPECT(broad.totalUs >= broad.selfUs);
                AGI_EXPECT(broad.minUs <= broad.maxUs);

                AGI_EXPECT(narrow.callCount == kWorkerCount * kOuterPerFrame * 2u);
                AGI_EXPECT(narrow.contributingThreads == kWorkerCount);

                AGI_EXPECT(solver.callCount == kWorkerCount * 20u);
                AGI_EXPECT(solver.contributingThreads == kWorkerCount);
                AGI_EXPECT(solver.minUs <= solver.maxUs);
            } else {
                AGI_EXPECT(prof.zone(ProfileZoneId::PhysicsBroadphase).callCount == 0u);
            }
        }

        for (std::thread& t : workers) {
            t.join();
        }
    }

    // 2. Lock-Free Continuous endFrame() Harvest Conservation:
    //    Workers hammer scopes across concurrent endFrame() calls with NO barriers;
    //    zero calls may be lost or double-counted, and sentinel minTicks must never leak.
    {
        constexpr usize kWorkers         = 6;
        constexpr u32   kItersPerWorker  = 3000;
        constexpr u64   kExpectedOuter   = kWorkers * kItersPerWorker;
        constexpr u64   kExpectedChild   = kWorkers * kItersPerWorker;
        constexpr u64   kExpectedRecurse = kWorkers * kItersPerWorker * 3ULL;

        CpuProfiler::resetHistory();
        CpuProfiler::beginFrame();

        std::atomic<u32> finishedWorkers{0};
        u64 harvestedOuter   = 0;
        u64 harvestedChild   = 0;
        u64 harvestedRecurse = 0;

        auto accumulateHarvest = [&](const CpuFrameProfile& prof) {
            const CpuZoneStats& outer = prof.zone(ProfileZoneId::SceneUpdate);
            const CpuZoneStats& child = prof.zone(ProfileZoneId::RenderPrep);
            const CpuZoneStats& rec   = prof.zone(ProfileZoneId::PhysicsSolver);

            // Snapshots are cumulative for the identified epoch, including late batches.
            harvestedOuter   = outer.callCount;
            harvestedChild   = child.callCount;
            harvestedRecurse = rec.callCount;

            for (usize z = 0; z < kProfileZoneCount; ++z) {
                const CpuZoneStats& st = prof.zones[z];
                AGI_EXPECT(!std::isnan(st.totalUs) && !std::isnan(st.selfUs));
                AGI_EXPECT(st.selfUs >= 0.0);
                AGI_EXPECT(st.totalUs >= st.selfUs);
                AGI_EXPECT(st.minUs < 1.0e12); // Guards against kUnsetMinTicks sentinel leak
            }
        };

        std::vector<std::thread> workers;
        workers.reserve(kWorkers);
        for (usize w = 0; w < kWorkers; ++w) {
            workers.emplace_back([&] {
                for (u32 i = 0; i < kItersPerWorker; ++i) {
                    {
                        AGI_PROFILE_SCOPE(ProfileZoneId::SceneUpdate);
                        AGI_PROFILE_SCOPE(ProfileZoneId::RenderPrep);
                    }
                    runRecursiveSolverScope(3);
                }
                finishedWorkers.fetch_add(1u, std::memory_order_release);
            });
        }

        while (finishedWorkers.load(std::memory_order_acquire) < kWorkers) {
            CpuProfiler::endFrame();
            accumulateHarvest(CpuProfiler::lastFrameProfile());
            std::this_thread::yield();
        }

        for (std::thread& t : workers) {
            t.join();
        }

        // Final harvest after all workers have joined
        CpuProfiler::endFrame();
        accumulateHarvest(CpuProfiler::lastFrameProfile());

        if constexpr (CpuProfiler::isEnabled()) {
            AGI_EXPECT(harvestedOuter == kExpectedOuter);
            AGI_EXPECT(harvestedChild == kExpectedChild);
            AGI_EXPECT(harvestedRecurse == kExpectedRecurse);
        } else {
            AGI_EXPECT(harvestedOuter == 0u);
        }
    }

    // 3. Adversarial beginFrame() + endFrame() + Ephemeral Thread Churn + Concurrent Readers:
    //    Verifies race-free operation and uncorrupted thread-private recursion state afterwards.
    {
        std::atomic<bool> keepRunning{true};

        std::vector<std::thread> bgWorkers;
        for (int w = 0; w < 4; ++w) {
            bgWorkers.emplace_back([&] {
                while (keepRunning.load(std::memory_order_relaxed)) {
                    AGI_PROFILE_SCOPE(ProfileZoneId::Frame);
                    {
                        AGI_PROFILE_SCOPE(ProfileZoneId::ShadowPass);
                        runRecursiveSolverScope(2);
                    }
                }
            });
        }

        std::thread reader([&] {
            while (keepRunning.load(std::memory_order_relaxed)) {
                const CpuFrameProfile last = CpuProfiler::lastFrameProfile();
                AGI_EXPECT(last.zone(ProfileZoneId::Frame).selfUs >= 0.0);
                const auto hist = CpuProfiler::recentHistory();
                AGI_EXPECT(hist.size() <= CpuProfiler::kMaxHistoryFrames);
                std::this_thread::yield();
            }
        });

        std::thread churner([&] {
            for (int c = 0; c < 32 && keepRunning.load(std::memory_order_relaxed); ++c) {
                std::thread ephemeral([] {
                    AGI_PROFILE_SCOPE(ProfileZoneId::ForwardPass);
                    runRecursiveSolverScope(2);
                });
                ephemeral.join();
            }
        });

        for (int f = 0; f < 64; ++f) {
            CpuProfiler::beginFrame();
            {
                AGI_PROFILE_SCOPE(ProfileZoneId::CommandSubmission);
            }
            std::this_thread::yield();
            CpuProfiler::endFrame();
        }

        keepRunning.store(false, std::memory_order_relaxed);
        churner.join();
        reader.join();
        for (std::thread& t : bgWorkers) {
            t.join();
        }

        // Verify main thread's private recursion depth & active zone were never corrupted
        CpuProfiler::beginFrame();
        runRecursiveSolverScope(3);
        CpuProfiler::endFrame();

        if constexpr (CpuProfiler::isEnabled()) {
            const CpuFrameProfile cleanProf = CpuProfiler::lastFrameProfile();
            AGI_EXPECT(cleanProf.zone(ProfileZoneId::PhysicsSolver).callCount == 3u);
            AGI_EXPECT(cleanProf.zone(ProfileZoneId::PhysicsSolver).contributingThreads == 1u);
        }
    }
}

void testGpuTimestampProfilerAsyncReadback() {
    using namespace agi;

    GraphicsDevice device{};
    GraphicsDeviceDesc desc{};
    desc.nativeWindowHandle = nullptr;
    desc.width              = 320;
    desc.height             = 180;
    desc.vsync              = false;
    desc.enableGpuProfiling = true;
    AGI_EXPECT(device.initialize(desc));

    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));

    Scene scene{};
    scene.camera().setPerspective(math::radians(60.0f), 320.0f / 180.0f, 0.1f, 100.0f);
    scene.camera().setPosition({0.0f, 3.0f, -8.0f});
    scene.camera().lookAt({0.0f, 0.0f, 0.0f});

    auto cubeMesh = Primitives::createCube(device, 0.6f);
    AGI_EXPECT(cubeMesh != nullptr);

    for (int i = 0; i < 32; ++i) {
        const agi::EntityHandle eHandle = scene.createEntity("GpuProfCube");
        Entity& e            = *scene.get(eHandle);
        e.mesh               = cubeMesh;
        e.castsShadow        = true;
        e.transform.position = {
            static_cast<f32>(i % 8) * 1.1f - 3.85f,
            static_cast<f32>(i / 8) * 1.1f - 1.5f,
            2.0f
        };
    }

    // Submit 4 frames WITHOUT calling waitIdle(): slot 0 naturally resolves & harvests on frame 3+
    for (int f = 0; f < 4; ++f) {
        device.beginFrame({0.08f, 0.12f, 0.20f, 1.0f});
        renderer.renderScene(device, scene);
        device.endFrame();
    }

    if constexpr (kProfilingEnabled) {
        if (device.isGpuProfilingActive()) {
            const GpuFrameProfile gpuProf = device.lastCompletedGpuProfile();
            AGI_EXPECT(gpuProf.valid);
            AGI_EXPECT(gpuProf.completedFrameNumber >= 2u);
            AGI_EXPECT(gpuProf.timestampFrequencyHz > 0u);
            AGI_EXPECT(gpuProf.pass(GpuPassId::TotalFrame).active);
            AGI_EXPECT(gpuProf.pass(GpuPassId::ClearAndSetup).active);
            AGI_EXPECT(gpuProf.pass(GpuPassId::ShadowPass).active);
            AGI_EXPECT(gpuProf.pass(GpuPassId::ForwardPass).active);
            AGI_EXPECT(gpuProf.pass(GpuPassId::TotalFrame).gpuDurationUs > 0.0);
            AGI_EXPECT(gpuProf.pass(GpuPassId::ShadowPass).cpuRecordUs > 0.0);
            AGI_EXPECT(gpuProf.pass(GpuPassId::ForwardPass).cpuRecordUs > 0.0);
            AGI_EXPECT(gpuProf.pass(GpuPassId::TotalFrame).gpuDurationUs >=
                       gpuProf.pass(GpuPassId::ForwardPass).gpuDurationUs);

            // Disable shadows and run 3 more frames without global waits to verify dense query resolve
            scene.directionalLight().castsShadows = false;
            for (int f = 0; f < 3; ++f) {
                device.beginFrame({0.08f, 0.12f, 0.20f, 1.0f});
                renderer.renderScene(device, scene);
                device.endFrame();
            }

            const GpuFrameProfile noShadowProf = device.lastCompletedGpuProfile();
            AGI_EXPECT(noShadowProf.valid);
            AGI_EXPECT(noShadowProf.completedFrameNumber >= 5u);
            AGI_EXPECT(!noShadowProf.pass(GpuPassId::ShadowPass).active);
            AGI_EXPECT(noShadowProf.pass(GpuPassId::ForwardPass).active);
        }
    } else {
        AGI_EXPECT(!device.isGpuProfilingActive());
        AGI_EXPECT(!device.lastCompletedGpuProfile().valid);
    }

    device.waitIdle();
}

// v0.5.3: the shadow map follows its focus point (the player) in whole
// texels. Following it exactly moved every point of the world inside its
// texel a little each frame, so every shadow edge crawled while walking.
void testShadowProjectionFollowsTheFocusInWholeTexels() {
    using namespace agi;
    using math::Mat4;
    using math::Vec3;
    using math::Vec4;

    DirectionalLight light{};
    light.direction       = Vec3{0.42f, -0.76f, 0.49f}.normalized(); // the sun of the village scene
    light.shadowOrthoSize = 72.0f;
    light.shadowDistance  = 95.0f;
    constexpr u32 kResolution = 2048;
    constexpr f32 kHalf       = 0.5f * static_cast<f32>(kResolution);

    struct Texel {
        f32 x, y;
    };
    auto texelOf = [](const Mat4& lightViewProj, const Vec3& p) {
        const Vec4 clip = lightViewProj * Vec4{p.x, p.y, p.z, 1.0f};
        return Texel{(clip.x * 0.5f + 0.5f) * static_cast<f32>(kResolution), (-clip.y * 0.5f + 0.5f) * static_cast<f32>(kResolution)};
    };
    // How far two map coordinates are from being a whole number of texels apart.
    auto drift = [](f32 a, f32 b) {
        const f32 d = std::fabs((a - b) - std::round(a - b));
        return d;
    };

    const Vec3 start{0.0f, 0.0f, -24.0f};
    const Vec3 points[] = {{0.0f, 0.0f, 0.0f}, {5.2f, 0.35f, 2.3f}, {-14.5f, 2.0f, 34.0f}, {16.0f, 2.4f, -7.5f}, {-12.0f, 8.0f, -31.0f}};
    const Mat4 snappedStart = computeDirectionalShadowViewProj(light, start, kResolution);
    const Mat4 exactStart   = computeDirectionalShadowViewProj(light, start, 0u); // resolution 0: no snapping

    f32 worstSnapped = 0.0f;
    f32 worstExact   = 0.0f;
    f32 worstCentre  = 0.0f;
    for (int frame = 1; frame <= 400; ++frame) {
        // A player walking up a slope: under 2 cm per frame, half a texel.
        const f32 f = static_cast<f32>(frame);
        const Vec3 focus{start.x + 0.011f * f, start.y + 0.002f * f, start.z + 0.013f * f};
        const Mat4 snapped = computeDirectionalShadowViewProj(light, focus, kResolution);
        const Mat4 exact   = computeDirectionalShadowViewProj(light, focus, 0u);
        for (const Vec3& p : points) {
            const Texel s0 = texelOf(snappedStart, p), s1 = texelOf(snapped, p);
            const Texel e0 = texelOf(exactStart, p), e1 = texelOf(exact, p);
            worstSnapped   = std::max({worstSnapped, drift(s1.x, s0.x), drift(s1.y, s0.y)});
            worstExact     = std::max({worstExact, drift(e1.x, e0.x), drift(e1.y, e0.y)});
        }
        // The map stays centred on the focus, to the texel.
        const Texel centre = texelOf(snapped, focus);
        worstCentre        = std::max({worstCentre, std::fabs(centre.x - kHalf), std::fabs(centre.y - kHalf)});
    }
    AGI_EXPECT(worstSnapped < 0.02f); // a point of the world keeps its place inside its texel
    AGI_EXPECT(worstExact > 0.4f);    // it did not when the map followed the focus exactly
    AGI_EXPECT(worstCentre < 0.52f);

    // The focus is shadowDistance in front of the light, inside the depth range.
    const Vec4 clip = snappedStart * Vec4{start.x, start.y, start.z, 1.0f};
    const f32 expectedDepth = (light.shadowDistance - 1.0f) / (light.shadowDistance * 2.2f - 1.0f);
    AGI_EXPECT(std::fabs(clip.z - expectedDepth) < 1.0e-3f && std::fabs(clip.w - 1.0f) < 1.0e-6f);
}

} // namespace

int main() {    std::cout << "Running AGI Engine unit, physics & Direct3D 12 render tests...\n";

    testMathVectorsAndQuaternions();
    testMatricesAndTransforms();
    testPrimitiveWindingAndNormals();
    testPhysicsMaterialBounceAndSettle();
    testPhysicsFrictionSlidingAndRampHold();
    testMomentumConservationAndOffCenterTorque();
    testFiveCubeStackAndHighSpeedCcd();
    testRotatedCubeTumbleAndSphereRolling();
    testInputSceneAndRaycast();
    testHeadlessRenderCubeMovementAndLighting();
    testShadowProjectionFollowsTheFocusInWholeTexels();
    testUploadArenaCapacityOverflowAndGrowth();
    testGpuInFlightResourceLifetimeAndOutliveSafety();
    testMemoryAndGraphicsResourceMetrics();
    testCpuProfilerZonesHierarchyAndThreads();
    testCpuProfilerConcurrentPublicationAndBoundaries();
    testGpuTimestampProfilerAsyncReadback();

    if (g_failures == 0) {
        std::cout << "[PASS] All AGI Engine tests passed successfully!\n";
        return EXIT_SUCCESS;
    }

    std::cerr << "[FAIL] " << g_failures << " test assertion(s) failed.\n";
    return EXIT_FAILURE;
}
