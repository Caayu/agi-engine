// v0.5: the character walked through the real AGI Playground level without a
// window. The level source is the one the executable uses
// (sandbox/src/playground/PlaygroundLevel.cpp); each course is checked for
// what its colour promises: walkable, needs a jump, or blocked.
#include "../sandbox/src/playground/PlaygroundLevel.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>

namespace {

using namespace agi;
using math::Vec3;

int g_failures = 0;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kDt = 1.0f / 120.0f;

struct Run {
    PhysicsWorld                         world{};
    playground::PlaygroundLevel          level{};
    std::unique_ptr<CharacterController> character;
    f32 time{0.0f};
    f32 maxHeight{-1.0e9f};
    f32 maxPenetration{0.0f};
    f32 maxBodySpeed{0.0f};
    u32 maxCcd{0};
    u32 airTicks{0};
    bool crushed{false};
    bool finite{true};

    Run() {
        world.config().fixedDeltaTime = kDt;
        character = std::make_unique<CharacterController>(world);
        level.build(world);
    }
    void place(const Vec3& feet) {
        character->teleport(feet);
        run(CharacterInput{}, 30);
        maxHeight = character->position().y;
        airTicks  = 0;
    }
    void tick(const CharacterInput& in) {
        level.update(world, time, kDt);
        character->update(in, kDt);
        world.stepFixed(kDt);
        time += kDt;
        const Vec3 p = character->position();
        finite &= std::isfinite(p.x + p.y + p.z);
        maxHeight = std::max(maxHeight, p.y);
        airTicks += character->isGrounded() ? 0u : 1u;
        crushed |= character->events().crushed;
        maxCcd = std::max(maxCcd, world.lastStepStats().ccdSubSteps);
        const Capsule c = character->capsule();
        for (const RigidBody& b : world.bodies()) {
            if (b.type == BodyType::Dynamic) {
                maxBodySpeed = std::max(maxBodySpeed, b.linearVelocity.length());
            } else if (b.type == BodyType::Static) {
                maxPenetration = std::max(maxPenetration, c.radius - SpatialQuery::closestSegmentBody(b, c.pointA, c.pointB).distance);
            }
        }
    }
    void run(const CharacterInput& in, int ticks) {
        for (int i = 0; i < ticks; ++i) tick(in);
    }
    // The kinematic body closest to `point` within `radius` (null if none).
    [[nodiscard]] BodyHandle kinematicNear(const Vec3& point, f32 radius) const {
        BodyHandle best{};
        f32 bestDist = radius;
        for (usize i = 0; i < world.bodyCount(); ++i) {
            const RigidBody& b = world.bodies()[i];
            const f32 d = (b.position - point).length();
            if (b.type == BodyType::Kinematic && b.filter.categoryBits != kCharacterCollisionCategory && d < bestDist) {
                bestDist = d;
                best     = world.bodyHandleAt(i);
            }
        }
        return best;
    }
    void walk(const Vec3& direction, int ticks, bool sprint = false, bool crouch = false) {
        CharacterInput in{};
        in.move   = direction;
        in.sprint = sprint;
        in.crouch = crouch;
        run(in, ticks);
    }
    [[nodiscard]] Vec3 pos() const { return character->position(); }
};

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

void testSpawnAndHurdles() {
    Run r;
    r.place(r.level.spawnPoint());
    AGI_EXPECT(r.character->isGrounded() && near(r.pos().y, 0.0f, 0.003f));
    const Vec3 rest = r.pos();
    r.run(CharacterInput{}, 240);
    AGI_EXPECT((r.pos() - rest).length() < 1.0e-4f);
    // Straight ahead: over the 15 cm and 28 cm hurdles, stopped by the 45 cm one.
    r.walk({0.0f, 0.0f, 1.0f}, 600);
    AGI_EXPECT(r.pos().z > 11.3f && r.pos().z < 14.0f - 0.15f - r.character->radius() + 0.01f);
    AGI_EXPECT(near(r.pos().y, 0.0f, 0.01f) && r.maxHeight < 0.30f);
    // A jump clears it and the 80 cm one; the 1.25 m one does not go.
    CharacterInput in{};
    in.move     = {0.0f, 0.0f, 1.0f};
    in.jumpHeld = true;
    for (int i = 0; i < 1200; ++i) {
        in.jumpPressed = r.character->isGrounded() && (i % 30 == 0); // keeps trying
        r.tick(in);
    }
    AGI_EXPECT(r.pos().z > 17.5f && r.pos().z < 20.0f);
    AGI_EXPECT(r.maxPenetration < 0.005f && !r.crushed);
    std::cout << "hurdles: stopped at z = " << r.pos().z << '\n';
}

void testRampsAndStairs() {
    const f32 angles[5] = {15.0f, 25.0f, 35.0f, 45.0f, 55.0f};
    for (int i = 0; i < 5; ++i) {
        Run r;
        const f32 x = 10.0f + 6.0f * static_cast<f32>(i);
        r.place({x, 0.0f, 3.0f});
        r.walk({0.0f, 0.0f, 1.0f}, 300); // 11 m: up the 6 m ramp and onto the 4 m deck
        const f32 deck = 6.0f * std::tan(math::radians(angles[i]));
        if (angles[i] <= 45.0f) {
            AGI_EXPECT(near(r.pos().y, deck, 0.02f) && r.pos().z > 12.0f); // on the deck at the top
            AGI_EXPECT(r.airTicks <= 6u);
        } else {
            AGI_EXPECT(r.maxHeight < 0.5f && r.pos().z < 6.6f);            // 55 degrees: not climbed
        }
        AGI_EXPECT(r.maxPenetration < 0.005f);
    }
    struct Flight { f32 x; f32 top; bool climbable; };
    const Flight flights[3] = {{-10.0f, 1.8f, true}, {-16.0f, 2.5f, true}, {-22.0f, 2.52f, false}};
    for (const Flight& f : flights) {
        Run r;
        r.place({f.x, 0.0f, 3.0f});
        r.walk({0.0f, 0.0f, 1.0f}, 250); // up the flight and onto its landing
        if (f.climbable) {
            AGI_EXPECT(near(r.pos().y, f.top, 0.02f));
            AGI_EXPECT(r.maxHeight < f.top + 0.05f);
            // And back down without leaving the steps.
            r.airTicks = 0;
            r.walk({0.0f, 0.0f, -1.0f}, 300);
            AGI_EXPECT(near(r.pos().y, 0.0f, 0.02f) && r.airTicks <= 8u);
        } else {
            AGI_EXPECT(r.maxHeight < 0.2f && r.pos().z < 6.0f); // 42 cm risers need a jump each
        }
        AGI_EXPECT(r.maxPenetration < 0.005f);
    }
}

void testCorridorsAndTunnel() {
    const f32 centers[3] = {-5.2f, -3.75f, -2.53f}; // 1.2 m, 0.9 m and 0.74 m wide
    for (const f32 x : centers) {
        Run r;
        r.place({x, 0.0f, 29.0f});
        r.walk({0.0f, 0.0f, 1.0f}, 420);
        AGI_EXPECT(r.pos().z > 42.5f);
        AGI_EXPECT(r.maxPenetration < 0.005f && r.airTicks == 0u);
    }
    // Entering the narrowest one off-centre still works: the wall end deflects the capsule in.
    {
        Run r;
        r.place({-2.53f + 0.25f, 0.0f, 29.0f});
        r.walk(Vec3{-0.12f, 0.0f, 1.0f}.normalized(), 480);
        AGI_EXPECT(r.pos().z > 42.5f && r.maxPenetration < 0.005f);
    }
    // Tunnel with 1.3 m of head room.
    Run r;
    r.place({2.25f, 0.0f, 29.0f});
    r.walk({0.0f, 0.0f, 1.0f}, 300);
    AGI_EXPECT(r.pos().z < 32.0f); // standing: blocked at the mouth
    r.walk({0.0f, 0.0f, 1.0f}, 240, false, true);
    AGI_EXPECT(r.pos().z > 33.0f && r.pos().z < 41.5f && r.character->isCrouching());
    r.walk({0.0f, 0.0f, 0.0f}, 60); // crouch released inside: stays down
    AGI_EXPECT(r.character->isCrouching());
    r.walk({0.0f, 0.0f, 1.0f}, 600);
    AGI_EXPECT(r.pos().z > 42.6f && !r.character->isCrouching());
    AGI_EXPECT(r.maxPenetration < 0.005f && !r.crushed);
    // Beams at 1.75 and 1.40 m pass crouched; the 1.15 m one too (5 cm to spare).
    Run beams;
    beams.place({7.5f, 0.0f, 30.0f});
    beams.walk({0.0f, 0.0f, 1.0f}, 300);
    AGI_EXPECT(beams.pos().z < 33.0f);
    beams.walk({0.0f, 0.0f, 1.0f}, 900, false, true);
    AGI_EXPECT(beams.pos().z > 41.0f && beams.maxPenetration < 0.005f);
}

void testMovingPlatforms() {
    // Shuttle: stepped onto from the ground, ridden for ten seconds.
    {
        Run r;
        const BodyHandle shuttle = r.kinematicNear({20.0f, 0.125f, 34.0f}, 6.0f);
        AGI_EXPECT(!shuttle.isNull());
        r.place(r.world.getBody(shuttle)->position + Vec3{-2.2f, -0.125f, 0.0f}); // on the ground beside it
        // The platform is 25 cm high: stepped onto from the ground while it moves.
        // Chased and boarded while it moves, then walked to its middle.
        for (int i = 0; i < 600; ++i) {
            const Vec3 to = r.world.getBody(shuttle)->position - r.pos();
            if (std::hypot(to.x, to.z) < 0.3f) break;
            r.walk(Vec3{to.x, 0.0f, to.z}.normalized(), 1);
        }
        const BodyHandle platform = r.character->groundBody();
        AGI_EXPECT(platform == shuttle && near(r.pos().y, 0.25f, 0.01f));
        r.run(CharacterInput{}, 30);
        const Vec3 offset = r.pos() - r.world.getBody(platform)->position;
        f32 worst = 0.0f;
        r.airTicks = 0;
        for (int i = 0; i < 1200; ++i) {
            r.tick(CharacterInput{});
            worst = std::max(worst, ((r.pos() - r.world.getBody(platform)->position) - offset).length());
        }
        AGI_EXPECT(worst < 0.005f && r.airTicks == 0u);
        std::cout << "shuttle: worst slip " << worst << " m in 10 s\n";
    }
    // Elevator: ridden to the top and left onto the tower.
    {
        Run r;
        r.place({30.0f, 0.0f, 31.0f});
        r.walk({0.0f, 0.0f, 1.0f}, 80);
        AGI_EXPECT(near(r.pos().y, 0.25f, 0.02f));
        r.airTicks = 0;
        bool reachedTop = false;
        for (int i = 0; i < 1500 && !reachedTop; ++i) {
            r.tick(CharacterInput{});
            reachedTop = r.pos().y > 4.99f;
        }
        AGI_EXPECT(reachedTop && r.airTicks == 0u);
        r.walk({1.0f, 0.0f, 0.0f}, 100);
        AGI_EXPECT(r.pos().x > 32.0f && near(r.pos().y, 5.0f, 0.02f)); // on the tower
        const BodyHandle ground = r.character->groundBody();
        AGI_EXPECT(r.world.getBody(ground) != nullptr && r.world.getBody(ground)->type == BodyType::Static);
        AGI_EXPECT(!r.crushed && r.maxPenetration < 0.005f);
    }
    // Turntable: carried round without drifting outwards.
    {
        Run r;
        r.place({22.0f, 0.3f, 44.0f});
        r.run(CharacterInput{}, 60);
        AGI_EXPECT(near(r.pos().y, 0.25f, 0.01f));
        const f32 radius0 = std::hypot(r.pos().x - 20.0f, r.pos().z - 44.0f);
        f32 yaw = 0.0f;
        r.airTicks = 0;
        for (int i = 0; i < 1200; ++i) {
            r.tick(CharacterInput{});
            yaw += r.character->groundYawDelta();
        }
        AGI_EXPECT(near(std::hypot(r.pos().x - 20.0f, r.pos().z - 44.0f), radius0, 0.01f));
        AGI_EXPECT(near(yaw, 0.7f * 10.0f, 0.02f) && r.airTicks == 0u);
    }
}

// The crusher runs for three strokes with the level left alone, then the
// whole level is walked at random for a while: nothing may blow up.
void testCrusherAndSoak() {
    Run r;
    r.place(r.level.spawnPoint());
    r.run(CharacterInput{}, 3600);
    std::cout << "level at rest for 30 s: fastest body " << r.maxBodySpeed << " m/s, max ccd " << r.maxCcd << '\n';
    AGI_EXPECT(r.maxBodySpeed < 25.0f && r.maxCcd <= 4u);

    u64 rng = 0x5EED5EEDULL;
    auto unit = [&rng]() {
        rng ^= rng >> 12u; rng ^= rng << 25u; rng ^= rng >> 27u;
        return static_cast<f32>(((rng * 2685821657736338717ULL) >> 40u) & 0xFFFFFFu) / static_cast<f32>(0x1000000u);
    };
    const Vec3 starts[5] = {{0.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 38.0f}, {24.0f, 0.0f, 38.0f}, {-16.0f, 0.0f, -16.0f}, {18.0f, 0.0f, -12.0f}};
    for (const Vec3& start : starts) {
        r.character->teleport(start + Vec3{0.0f, 0.5f, 0.0f});
        CharacterInput in{};
        for (int i = 0; i < 2400; ++i) {
            if (i % 45 == 0) {
                const f32 a  = unit() * math::kTwoPi;
                in.move      = {std::sin(a), 0.0f, std::cos(a)};
                in.sprint    = unit() < 0.5f;
                in.crouch    = unit() < 0.15f;
                in.jumpHeld  = unit() < 0.6f;
            }
            in.jumpPressed = (i % 45 == 0) && unit() < 0.5f;
            if (i % 600 == 300) {
                r.level.spawnBox(r.world, r.pos() + Vec3{0.3f, 3.0f, 0.2f}, 0.25f); // things fall on it too
                r.level.spawnBall(r.world, r.pos() + Vec3{2.0f, 1.0f, 0.0f}, 0.2f, {-9.0f, 1.0f, 0.0f});
            }
            r.tick(in);
        }
    }
    std::cout << "soak: max static penetration " << r.maxPenetration << " m, fastest body " << r.maxBodySpeed
              << " m/s, max ccd " << r.maxCcd << ", crushed " << r.crushed << '\n';
    AGI_EXPECT(r.finite);
    AGI_EXPECT(r.maxPenetration < 0.01f);
    AGI_EXPECT(r.maxBodySpeed < 40.0f && r.maxCcd <= 8u);
    AGI_EXPECT(r.pos().y > -1.0f && std::fabs(r.pos().x) < 80.0f && std::fabs(r.pos().z) < 80.0f);
    AGI_EXPECT(r.level.spawnedCount() == 40u);

    // Reset: the level is rebuilt from scratch and the controller recovers.
    const usize pieces = r.level.pieces().size();
    r.level.build(r.world);
    AGI_EXPECT(r.level.spawnedCount() == 0u && r.level.pieces().size() == pieces - 40u);
    r.time = 0.0f;
    r.place(r.level.spawnPoint());
    AGI_EXPECT(r.character->isGrounded() && near(r.pos().y, 0.0f, 0.003f));
    // The spawn cap removes the oldest test bodies.
    for (usize i = 0; i < playground::PlaygroundLevel::kMaxSpawned + 25u; ++i) {
        r.level.spawnBox(r.world, {40.0f + 0.01f * static_cast<f32>(i), 30.0f, -40.0f}, 0.1f);
    }
    AGI_EXPECT(r.level.spawnedCount() == playground::PlaygroundLevel::kMaxSpawned);
    AGI_EXPECT(r.level.pieces().size() == pieces - 40u + playground::PlaygroundLevel::kMaxSpawned);
}

} // namespace

int main() {
    testSpawnAndHurdles();
    testRampsAndStairs();
    testCorridorsAndTunnel();
    testMovingPlatforms();
    testCrusherAndSoak();
    if (g_failures != 0) {
        std::cerr << g_failures << " playground level test failure(s)\n";
        return 1;
    }
    std::cout << "All playground level tests passed.\n";
    return 0;
}
