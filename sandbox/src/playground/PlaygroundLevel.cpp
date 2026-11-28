#include "PlaygroundLevel.hpp"
#include <algorithm>
#include <cmath>

namespace agi::playground {

namespace {

using math::Quat;
using math::Vec3;
using math::Vec4;

// Surfaces are told apart by colour: what the character can walk on is
// green or blue, what needs a jump is yellow, what stops it is red, what
// moves by itself is cyan and what physics moves is orange.
constexpr Vec4 kFloorA{0.42f, 0.46f, 0.44f, 1.0f};
constexpr Vec4 kFloorB{0.36f, 0.40f, 0.39f, 1.0f};
constexpr Vec4 kWall{0.62f, 0.60f, 0.56f, 1.0f};
constexpr Vec4 kWallDark{0.46f, 0.45f, 0.44f, 1.0f};
constexpr Vec4 kEasy{0.30f, 0.72f, 0.38f, 1.0f};
constexpr Vec4 kMedium{0.55f, 0.76f, 0.30f, 1.0f};
constexpr Vec4 kHard{0.92f, 0.78f, 0.22f, 1.0f};
constexpr Vec4 kLimit{0.95f, 0.55f, 0.18f, 1.0f};
constexpr Vec4 kBlocked{0.86f, 0.26f, 0.22f, 1.0f};
constexpr Vec4 kStairs{0.30f, 0.52f, 0.86f, 1.0f};
constexpr Vec4 kStairsSteep{0.38f, 0.40f, 0.82f, 1.0f};
constexpr Vec4 kPlatform{0.20f, 0.80f, 0.84f, 1.0f};
constexpr Vec4 kCrusher{0.84f, 0.20f, 0.52f, 1.0f};
constexpr Vec4 kCrate{0.90f, 0.56f, 0.22f, 1.0f};
constexpr Vec4 kCrateLight{0.98f, 0.80f, 0.42f, 1.0f};
constexpr Vec4 kCrateHeavy{0.50f, 0.30f, 0.16f, 1.0f};
constexpr Vec4 kBall{0.32f, 0.60f, 0.98f, 1.0f};
constexpr Vec4 kBallRubber{0.90f, 0.30f, 0.62f, 1.0f};
constexpr Vec4 kRock{0.52f, 0.50f, 0.48f, 1.0f};
constexpr Vec4 kSpawn{0.96f, 0.92f, 0.36f, 1.0f};

// 0 -> 1 -> 0 over one period with rests at both ends, eased.
[[nodiscard]] f32 strokeFraction(f32 time, f32 period) noexcept {
    const f32 u = time / period - std::floor(time / period);
    auto ease   = [](f32 t) noexcept { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    if (u < 0.10f) return 0.0f;
    if (u < 0.45f) return ease((u - 0.10f) / 0.35f);
    if (u < 0.55f) return 1.0f;
    if (u < 0.90f) return 1.0f - ease((u - 0.55f) / 0.35f);
    return 0.0f;
}

} // namespace

f32 PlaygroundLevel::nextUnit() noexcept {
    m_rng ^= m_rng >> 12u;
    m_rng ^= m_rng << 25u;
    m_rng ^= m_rng >> 27u;
    return static_cast<f32>(((m_rng * 2685821657736338717ULL) >> 40u) & 0xFFFFFFu) / static_cast<f32>(0x1000000u);
}

BodyHandle PlaygroundLevel::addBox(PhysicsWorld& world, BodyType type, const Vec3& half, const Vec3& position, const Vec4& color,
                                   const Quat& rotation, bool spawned) {
    LevelPiece piece{};
    piece.collider = Collider::makeBox(half);
    piece.position = position;
    piece.rotation = rotation.normalized();
    piece.color    = color;
    piece.spawned  = spawned;
    const PhysicsMaterial material = (type == BodyType::Dynamic) ? PhysicsMaterial::wood()
                                    : (type == BodyType::Kinematic ? PhysicsMaterial::metal() : PhysicsMaterial::stone());
    piece.body = world.createBody(type, piece.collider, material, position, piece.rotation);
    m_pieces.push_back(piece);
    return piece.body;
}

BodyHandle PlaygroundLevel::addSphere(PhysicsWorld& world, BodyType type, f32 radius, const Vec3& position, const Vec4& color,
                                      bool spawned, bool rubber) {
    LevelPiece piece{};
    piece.collider = Collider::makeSphere(radius);
    piece.position = position;
    piece.color    = color;
    piece.spawned  = spawned;
    const PhysicsMaterial material = (type == BodyType::Static) ? PhysicsMaterial::stone()
                                    : (rubber ? PhysicsMaterial::rubber() : PhysicsMaterial::wood());
    piece.body = world.createBody(type, piece.collider, material, position);
    m_pieces.push_back(piece);
    return piece.body;
}

void PlaygroundLevel::addDecor(const Vec3& half, const Vec3& position, const Vec4& color) {
    LevelPiece piece{};
    piece.collider    = Collider::makeBox(half);
    piece.position    = position;
    piece.color       = color;
    piece.castsShadow = false;
    m_pieces.push_back(piece);
}

// A ramp rising along +Z from ground level at zStart, with a deck at the top.
void PlaygroundLevel::addRamp(PhysicsWorld& world, f32 x, f32 zStart, f32 angleDeg, f32 run, f32 halfWidth, const Vec4& color) {
    const f32 a      = math::radians(angleDeg);
    const f32 length = run / std::cos(a);
    const f32 thick  = 0.2f;
    const Vec3 along{0.0f, std::sin(a), std::cos(a)};
    const Vec3 normal{0.0f, std::cos(a), -std::sin(a)};
    const Vec3 center = Vec3{x, 0.0f, zStart} + along * (0.5f * length) - normal * thick;
    addBox(world, BodyType::Static, {halfWidth, thick, 0.5f * length}, center, color, Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, -a));
    const f32 top = run * std::tan(a);
    addBox(world, BodyType::Static, {halfWidth + 0.5f, 0.5f * top, 2.0f}, {x, 0.5f * top, zStart + run + 2.0f}, kWall);
}

// Steps rising along Z (direction +1 or -1) from zStart, then a landing.
void PlaygroundLevel::addStairs(PhysicsWorld& world, f32 x, f32 zStart, f32 rise, f32 run, u32 count, f32 halfWidth, f32 direction,
                                const Vec4& color, f32 landing) {
    for (u32 i = 0; i < count; ++i) {
        const f32 top = rise * static_cast<f32>(i + 1u);
        // Alternate two shades so each tread reads at a glance.
        const Vec4 shade = (i % 2u == 0u) ? color : Vec4{color.x * 0.82f, color.y * 0.82f, color.z * 0.82f, 1.0f};
        addBox(world, BodyType::Static, {halfWidth, 0.5f * top, 0.5f * run},
               {x, 0.5f * top, zStart + direction * run * (static_cast<f32>(i) + 0.5f)}, shade);
    }
    if (landing > 0.0f) {
        const f32 top = rise * static_cast<f32>(count);
        addBox(world, BodyType::Static, {halfWidth + 0.5f, 0.5f * top, 0.5f * landing},
               {x, 0.5f * top, zStart + direction * (run * static_cast<f32>(count) + 0.5f * landing)}, kWall);
    }
}

void PlaygroundLevel::build(PhysicsWorld& world) {
    for (const LevelPiece& piece : m_pieces) {
        if (!piece.entity.isNull()) {
            m_released.push_back(piece.entity);
        }
    }
    world.clear();
    m_pieces.clear();
    m_platforms.clear();
    m_spawnedCount = 0;
    m_rng          = 0x9E3779B97F4A7C15ULL;
    const BodyType S = BodyType::Static;
    const BodyType D = BodyType::Dynamic;
    const BodyType K = BodyType::Kinematic;

    // ---- Ground: 14 x 14 tiles of 10 m, top at y = 0 --------------------------
    for (int iz = 0; iz < 14; ++iz) {
        for (int ix = 0; ix < 14; ++ix) {
            const Vec3 center{(static_cast<f32>(ix) - 6.5f) * 10.0f, -0.5f, (static_cast<f32>(iz) - 6.5f) * 10.0f};
            addBox(world, S, {5.0f, 0.5f, 5.0f}, center, ((ix + iz) % 2 == 0) ? kFloorA : kFloorB);
            m_pieces.back().castsShadow = false;
        }
    }
    addDecor({1.2f, 0.01f, 1.2f}, {0.0f, 0.01f, 0.0f}, kSpawn); // respawn point

    // ---- Ahead: hurdles (walk over, step, jump, jump, too high) --------------
    const f32 hurdleHeights[5]   = {0.15f, 0.28f, 0.45f, 0.80f, 1.25f};
    const Vec4 hurdleColors[5]   = {kEasy, kMedium, kHard, kLimit, kBlocked};
    for (int i = 0; i < 5; ++i) {
        const f32 h = hurdleHeights[i];
        addBox(world, S, {2.0f, 0.5f * h, 0.15f}, {0.0f, 0.5f * h, 8.0f + 3.0f * static_cast<f32>(i)}, hurdleColors[i]);
    }

    // ---- East: ramps of increasing slope (the limit is 50 degrees) -----------
    const f32 rampAngles[5] = {15.0f, 25.0f, 35.0f, 45.0f, 55.0f};
    const Vec4 rampColors[5] = {kEasy, kEasy, kMedium, kHard, kBlocked};
    for (int i = 0; i < 5; ++i) {
        addRamp(world, 10.0f + 6.0f * static_cast<f32>(i), 6.0f, rampAngles[i], 6.0f, 2.0f, rampColors[i]);
    }

    // ---- West: stairs (gentle, steep, too tall to step) ----------------------
    addStairs(world, -10.0f, 6.0f, 0.15f, 0.32f, 12, 1.5f, 1.0f, kStairs, 4.0f);
    addStairs(world, -16.0f, 6.0f, 0.25f, 0.30f, 10, 1.5f, 1.0f, kStairsSteep, 4.0f);
    addStairs(world, -22.0f, 6.0f, 0.42f, 0.45f, 6, 1.5f, 1.0f, kLimit, 4.0f);

    // ---- North: corridors, crouch tunnel, low beams ---------------------------
    {
        const f32 z = 37.0f, halfLen = 5.0f, halfH = 1.3f;
        // Wall edges along x: corridors of 1.2, 0.9 and 0.74 m between them.
        const f32 edges[4][2] = {{-6.2f, -5.8f}, {-4.6f, -4.2f}, {-3.3f, -2.9f}, {-2.16f, -1.76f}};
        for (const auto& e : edges) {
            addBox(world, S, {0.5f * (e[1] - e[0]), halfH, halfLen}, {0.5f * (e[0] + e[1]), halfH, z}, kWall);
        }
        // Crouch tunnel: 1.3 m of head room (the character stands 1.8 m, crouches 1.1 m).
        addBox(world, S, {0.2f, 0.65f, halfLen}, {0.8f, 0.65f, z}, kWallDark);
        addBox(world, S, {0.2f, 0.65f, halfLen}, {3.7f, 0.65f, z}, kWallDark);
        addBox(world, S, {1.65f, 0.15f, halfLen}, {2.25f, 1.45f, z}, kHard);
        // Beams with their undersides at 1.75, 1.40 and 1.15 m.
        const f32 undersides[3] = {1.75f, 1.40f, 1.15f};
        for (int i = 0; i < 3; ++i) {
            const f32 u  = undersides[i];
            const f32 bz = 33.0f + 3.5f * static_cast<f32>(i);
            addBox(world, S, {2.0f, 0.15f, 0.15f}, {7.5f, u + 0.15f, bz}, i == 2 ? kLimit : kHard);
            addBox(world, S, {0.15f, 0.5f * (u + 0.3f), 0.15f}, {5.35f, 0.5f * (u + 0.3f), bz}, kWallDark);
            addBox(world, S, {0.15f, 0.5f * (u + 0.3f), 0.15f}, {9.65f, 0.5f * (u + 0.3f), bz}, kWallDark);
        }
    }

    // ---- South-west: corners -------------------------------------------------
    {
        // Inside corner (stand in it and push both ways).
        addBox(world, S, {4.0f, 1.5f, 0.2f}, {-14.0f, 1.5f, -10.0f}, kWall);
        addBox(world, S, {0.2f, 1.5f, 4.0f}, {-10.0f, 1.5f, -14.2f}, kWall);
        // Acute corner: two walls meeting at 45 degrees.
        addBox(world, S, {4.0f, 1.5f, 0.2f}, {-24.0f, 1.5f, -14.0f}, kWallDark);
        addBox(world, S, {4.0f, 1.5f, 0.2f}, {-22.83f, 1.5f, -16.83f}, kWallDark, Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, math::radians(135.0f)));
        // Pillars and two half-buried boulders.
        for (int iz = 0; iz < 3; ++iz) {
            for (int ix = 0; ix < 3; ++ix) {
                addBox(world, S, {0.2f, 1.5f, 0.2f}, {-30.0f + 1.6f * static_cast<f32>(ix), 1.5f, -24.0f + 1.6f * static_cast<f32>(iz)}, kWall);
            }
        }
        addSphere(world, S, 0.9f, {-25.0f, 0.3f, -22.0f}, kRock);
        addSphere(world, S, 1.4f, {-24.0f, 0.5f, -25.5f}, kRock);
        // Curved wall: ten flat segments on a 5 m arc.
        const Vec3 arcCenter{-17.0f, 0.0f, -27.0f};
        const f32 radius = 5.0f;
        const int segments = 10;
        const f32 a0 = math::radians(200.0f), a1 = math::radians(340.0f);
        const f32 step = (a1 - a0) / static_cast<f32>(segments);
        for (int i = 0; i < segments; ++i) {
            const f32 a = a0 + step * (static_cast<f32>(i) + 0.5f);
            const Vec3 pos = arcCenter + Vec3{std::cos(a) * radius, 1.5f, std::sin(a) * radius};
            // Local +X along the tangent (-sin a, 0, cos a): yaw phi with (cos phi, -sin phi) = tangent.
            const f32 yaw = std::atan2(-std::cos(a), -std::sin(a));
            addBox(world, S, {0.5f * radius * step * 1.03f, 1.5f, 0.2f}, pos, kWall, Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, yaw));
        }
    }

    // ---- South-east: jump course ----------------------------------------------
    {
        // Steps up to 1 m, then pads at the same height with growing gaps:
        // 1.5, 2.0, 2.5, 3.5 m (a running jump covers 3.6 m) and 5 m (sprint).
        addStairs(world, 14.0f, -6.0f, 0.25f, 0.35f, 4, 1.5f, -1.0f, kStairs, 0.0f);
        const f32 padCenters[6] = {-8.9f, -13.4f, -18.4f, -23.9f, -30.4f, -38.4f};
        const Vec4 padColors[6] = {kWall, kEasy, kEasy, kMedium, kHard, kLimit};
        for (int i = 0; i < 6; ++i) {
            addBox(world, S, {1.5f, 0.5f, 1.5f}, {14.0f, 0.5f, padCenters[i]}, padColors[i]);
        }
        // A ladder of heights: 0.5 m rises (a jump clears 1.15 m), then one of 1.4 m.
        const f32 tops[7] = {0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 4.4f};
        for (int i = 0; i < 7; ++i) {
            addBox(world, S, {1.25f, 0.5f * tops[i], 1.25f}, {22.0f, 0.5f * tops[i], -8.0f - 2.5f * static_cast<f32>(i)}, i == 6 ? kBlocked : (i % 2 == 0 ? kMedium : kHard));
        }
        // A narrow beam between two pads.
        addBox(world, S, {1.25f, 0.6f, 1.25f}, {29.0f, 0.6f, -8.0f}, kWall);
        addBox(world, S, {0.12f, 0.6f, 4.0f}, {29.0f, 0.6f, -13.25f}, kHard);
        addBox(world, S, {1.25f, 0.6f, 1.25f}, {29.0f, 0.6f, -18.5f}, kWall);
        addStairs(world, 29.0f, -5.55f, 0.3f, 0.3f, 4, 1.25f, -1.0f, kStairs, 0.0f); // up to the first pad (1.2 m)
    }

    // ---- North-east: moving platforms -----------------------------------------
    {
        Platform shuttle{};
        shuttle.body   = addBox(world, K, {1.5f, 0.125f, 1.5f}, {20.0f, 0.125f, 34.0f}, kPlatform);
        shuttle.motion = Motion::Shuttle;
        shuttle.origin = {20.0f, 0.125f, 34.0f};
        shuttle.travel = {5.0f, 0.0f, 0.0f};
        shuttle.period = 9.0f;
        m_platforms.push_back(shuttle);

        Platform lift{};
        lift.body   = addBox(world, K, {1.5f, 0.125f, 1.5f}, {30.0f, 0.125f, 34.0f}, kPlatform);
        lift.motion = Motion::Travel;
        lift.origin = {30.0f, 0.125f, 34.0f};
        lift.travel = {0.0f, 4.75f, 0.0f};
        lift.period = 12.0f;
        m_platforms.push_back(lift);
        addBox(world, S, {2.0f, 2.5f, 2.0f}, {33.5f, 2.5f, 34.0f}, kWall); // tower the lift serves, top at 5 m

        Platform table{};
        table.body   = addBox(world, K, {3.0f, 0.125f, 3.0f}, {20.0f, 0.125f, 44.0f}, kPlatform);
        table.motion = Motion::Spin;
        table.origin = {20.0f, 0.125f, 44.0f};
        table.spin   = 0.7f;
        m_platforms.push_back(table);

        // The crusher: a kinematic block presses crates against a wall and
        // goes through them when they cannot yield (v0.5 solver fix).
        addBox(world, S, {2.0f, 1.0f, 0.3f}, {31.0f, 1.0f, 48.3f}, kWallDark);
        Platform crusher{};
        crusher.body   = addBox(world, K, {1.5f, 0.75f, 0.4f}, {31.0f, 0.8f, 43.0f}, kCrusher);
        crusher.motion = Motion::Travel;
        crusher.origin = {31.0f, 0.8f, 43.0f};
        crusher.travel = {0.0f, 0.0f, 4.2f};
        crusher.period = 10.0f;
        m_platforms.push_back(crusher);
        addBox(world, D, {0.25f, 0.25f, 0.25f}, {30.4f, 0.25f, 45.0f}, kCrate);
        addBox(world, D, {0.25f, 0.25f, 0.25f}, {31.2f, 0.25f, 46.0f}, kCrate);
        addSphere(world, D, 0.25f, {31.6f, 0.25f, 46.8f}, kBall);
    }

    // ---- North-west: physics yard ----------------------------------------------
    {
        // Pyramid of 0.5 m crates (81 kg each).
        for (int row = 0; row < 4; ++row) {
            for (int i = 0; i < 4 - row; ++i) {
                addBox(world, D, {0.25f, 0.25f, 0.25f},
                       {-22.0f + 0.52f * (static_cast<f32>(i) + 0.5f * static_cast<f32>(row)), 0.25f + 0.5f * static_cast<f32>(row), 34.0f}, kCrate);
            }
        }
        // Wall of 0.4 m crates, six wide and four high.
        for (int row = 0; row < 4; ++row) {
            for (int i = 0; i < 6; ++i) {
                addBox(world, D, {0.2f, 0.2f, 0.2f}, {-30.0f + 0.41f * static_cast<f32>(i), 0.2f + 0.4f * static_cast<f32>(row), 40.0f}, kCrate);
            }
        }
        // Tower of six 0.6 m crates.
        for (int i = 0; i < 6; ++i) {
            addBox(world, D, {0.3f, 0.3f, 0.3f}, {-16.0f, 0.3f + 0.6f * static_cast<f32>(i), 34.0f}, kCrate);
        }
        // Balls: wood and rubber, three sizes.
        const f32 radii[3] = {0.20f, 0.30f, 0.50f};
        for (int i = 0; i < 9; ++i) {
            const f32 r = radii[i % 3];
            addSphere(world, D, r, {-15.0f + 1.3f * static_cast<f32>(i % 3), r, 40.0f + 1.6f * static_cast<f32>(i / 3)},
                      (i % 2 == 0) ? kBall : kBallRubber, false, i % 2 != 0);
        }
        // A heap of light boxes (17 kg), a heavy crate (1.1 t) and one too heavy to push (5.2 t).
        for (int i = 0; i < 16; ++i) {
            addBox(world, D, {0.15f, 0.15f, 0.15f},
                   {-24.0f + 0.34f * static_cast<f32>(i % 4), 0.15f + 0.31f * static_cast<f32>(i / 4), 46.0f + 0.05f * static_cast<f32>(i % 3)}, kCrateLight);
        }
        addBox(world, D, {0.6f, 0.6f, 0.6f}, {-32.0f, 0.6f, 46.0f}, kCrateHeavy);
        addBox(world, D, {1.0f, 1.0f, 1.0f}, {-34.0f, 1.0f, 40.0f}, kCrateHeavy);
        // A plank across two crates.
        addBox(world, D, {0.25f, 0.25f, 0.25f}, {-20.8f, 0.25f, 50.0f}, kCrate);
        addBox(world, D, {0.25f, 0.25f, 0.25f}, {-19.2f, 0.25f, 50.0f}, kCrate);
        addBox(world, D, {1.1f, 0.05f, 0.25f}, {-20.0f, 0.55f, 50.0f}, kCrateLight);
    }

    // ---- Around the spawn: rubble and boulders --------------------------------
    for (int i = 0; i < 36; ++i) {
        const Vec3 half{0.15f + 0.35f * nextUnit(), 0.04f + 0.10f * nextUnit(), 0.15f + 0.35f * nextUnit()};
        const Vec3 pos{-8.0f + 5.0f * nextUnit(), half.y * 0.7f, -8.0f + 5.0f * nextUnit()};
        addBox(world, S, half, pos, kRock, Quat::fromEuler(0.25f * (nextUnit() - 0.5f), 3.0f * nextUnit(), 0.25f * (nextUnit() - 0.5f)));
    }
    addSphere(world, S, 1.0f, {5.0f, 0.5f, -5.0f}, kRock);
    addSphere(world, S, 0.6f, {7.0f, 0.2f, -4.0f}, kRock);
    addSphere(world, S, 1.8f, {6.5f, 0.6f, -8.0f}, kRock);

    world.updateBroadphase();
}

void PlaygroundLevel::update(PhysicsWorld& world, f32 time, f32 dt) {
    if (!(dt > 0.0f)) {
        return;
    }
    for (const Platform& p : m_platforms) {
        RigidBody* body = world.getBodyMut(p.body);
        if (body == nullptr) {
            continue;
        }
        if (p.motion == Motion::Spin) {
            body->linearVelocity  = (p.origin - body->position) / dt; // holds the centre
            body->angularVelocity = {0.0f, p.spin, 0.0f};
            continue;
        }
        const f32 next = time + dt;
        const Vec3 target = (p.motion == Motion::Shuttle)
            ? p.origin + p.travel * std::sin(math::kTwoPi * next / p.period)
            : p.origin + p.travel * strokeFraction(next, p.period);
        body->linearVelocity  = (target - body->position) / dt;
        body->angularVelocity = Vec3::zero();
    }
}

void PlaygroundLevel::enforceSpawnCap(PhysicsWorld& world) {
    while (m_spawnedCount > kMaxSpawned) {
        const auto oldest = std::find_if(m_pieces.begin(), m_pieces.end(), [](const LevelPiece& p) { return p.spawned; });
        if (oldest == m_pieces.end()) {
            break;
        }
        world.removeBody(oldest->body);
        if (!oldest->entity.isNull()) {
            m_released.push_back(oldest->entity);
        }
        m_pieces.erase(oldest);
        --m_spawnedCount;
    }
}

BodyHandle PlaygroundLevel::spawnBox(PhysicsWorld& world, const Vec3& position, f32 halfSize, const Vec3& velocity) {
    const Vec4 color = halfSize >= 0.45f ? kCrateHeavy : (halfSize <= 0.16f ? kCrateLight : kCrate);
    const BodyHandle body = addBox(world, BodyType::Dynamic, {halfSize, halfSize, halfSize}, position, color, Quat::identity(), true);
    if (RigidBody* b = world.getBodyMut(body)) {
        b->linearVelocity = velocity;
    }
    ++m_spawnedCount;
    enforceSpawnCap(world);
    return body;
}

BodyHandle PlaygroundLevel::spawnBall(PhysicsWorld& world, const Vec3& position, f32 radius, const Vec3& velocity) {
    const BodyHandle body = addSphere(world, BodyType::Dynamic, radius, position, kBall, true, false);
    if (RigidBody* b = world.getBodyMut(body)) {
        b->linearVelocity = velocity;
    }
    ++m_spawnedCount;
    enforceSpawnCap(world);
    return body;
}

void PlaygroundLevel::spawnStack(PhysicsWorld& world, const Vec3& base, u32 count, f32 halfSize) {
    for (u32 i = 0; i < count; ++i) {
        spawnBox(world, base + Vec3{0.0f, halfSize + 2.0f * halfSize * static_cast<f32>(i) + 0.002f * static_cast<f32>(i), 0.0f}, halfSize);
    }
}

} // namespace agi::playground
