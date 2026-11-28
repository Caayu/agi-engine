// Headless verification of the Nordic Living Village (150 x 150 m):
// Loads the real `assets/village/nordic_village.scene` manifest into
// PhysicsWorld and walks CharacterController through the village:
// - South entrance road to the Central Village Square (well & fire pit collision)
// - North Ramp climb (y = 0 -> 2.0 m) and entry through the open South Doorway
//   into the Jarl's Great Longhouse interior (y = 2.20 m), plus wall blocking
// - East Ramp climb (y = 0 -> 2.4 m) to the Sacred Runestone Circle (Arcana area)
// - Dynamic barrel/crate pushing and v0.5.1 island sleeping at rest.

#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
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

[[nodiscard]] std::filesystem::path findVillageAssetsDir() {
    const std::filesystem::path candidates[] = {
        std::filesystem::current_path() / "assets" / "village",
        std::filesystem::current_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path().parent_path() / "assets" / "village",
    };
    for (const auto& dir : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "polyhaven", ec) || std::filesystem::exists(dir / "kenney", ec)) {
            return std::filesystem::weakly_canonical(dir, ec);
        }
    }
    return std::filesystem::current_path() / "assets" / "village";
}

struct VillageRun {
    PhysicsWorld                         world{};
    SceneManifest                        manifest{};
    std::unique_ptr<CharacterController> character;
    f32  maxPenetration{0.0f};
    f32  maxBodySpeed{0.0f};
    bool crushed{false};
    bool finite{true};

    VillageRun() {
        const std::filesystem::path assetsDir = findVillageAssetsDir();
        std::string err;
        AGI_EXPECT(village::ensureVillageAssetsOnDisk(assetsDir, &err));
        AGI_EXPECT(manifest.loadFromFile(assetsDir / "nordic_village.scene", &err));
        world.config().fixedDeltaTime = kDt;
        AGI_EXPECT(manifest.instantiatePhysicsOnly(world, &err));
        character = std::make_unique<CharacterController>(world);
    }

    void place(const Vec3& feet) {
        character->teleport(feet);
        run(CharacterInput{}, 30);
    }

    void tick(const CharacterInput& in) {
        character->update(in, kDt);
        world.stepFixed(kDt);
        const Vec3 p = character->position();
        finite &= std::isfinite(p.x + p.y + p.z);
        crushed |= character->events().crushed;
        const Capsule c = character->capsule();
        for (const RigidBody& b : world.bodies()) {
            if (b.type == BodyType::Dynamic) {
                maxBodySpeed = std::max(maxBodySpeed, b.linearVelocity.length());
            } else if (b.type == BodyType::Static) {
                maxPenetration = std::max(
                    maxPenetration,
                    c.radius - SpatialQuery::closestSegmentBody(b, c.pointA, c.pointB).distance
                );
            }
        }
    }

    void run(const CharacterInput& in, int ticks) {
        for (int i = 0; i < ticks; ++i) {
            tick(in);
        }
    }

    void walk(const Vec3& dir, int ticks, bool sprint = false) {
        CharacterInput in{};
        in.move   = dir;
        in.sprint = sprint;
        run(in, ticks);
    }

    [[nodiscard]] Vec3 pos() const noexcept { return character->position(); }
};

void testWalkSouthRoadToCentralSquare() {
    VillageRun r;
    r.place(r.manifest.spawnPosition());
    AGI_EXPECT(r.character->isGrounded());
    AGI_EXPECT(std::fabs(r.pos().y) < 0.02f);

    // Walk north along the approach road toward the central square fire pit (z = -5.8)
    r.walk({0.0f, 0.0f, 1.0f}, 480);
    // Blocked by the stone fire pit in the central square before reaching z = -4.5
    AGI_EXPECT(r.pos().z > -15.0f && r.pos().z < -6.2f);
    AGI_EXPECT(r.character->isGrounded() && r.maxPenetration < 0.005f && !r.crushed);

    // Place just north of the fire pit (0, 0.05, -3.5) and walk north into the Village Well at (0, 0, 0)
    r.place({0.0f, 0.05f, -3.5f});
    r.walk({0.0f, 0.0f, 1.0f}, 200);
    AGI_EXPECT(r.pos().z < -1.2f); // stopped by the stone well collider
    AGI_EXPECT(r.maxPenetration < 0.005f && !r.crushed);
}

void testClimbNorthRampAndEnterLonghouseInterior() {
    VillageRun r;
    // Start at the base of the North Ramp (0, 0.05, 14.0)
    r.place({0.0f, 0.05f, 14.0f});
    AGI_EXPECT(r.character->isGrounded() && std::fabs(r.pos().y) < 0.05f);

    // Walk north up the 14 m ramp onto the North Terrace (y = 2.0 m) and through
    // the open 2.2 m South Doorway of the Jarl's Great Longhouse (z = 37.7)
    r.walk({0.0f, 0.0f, 1.0f}, 750);
    AGI_EXPECT(r.character->isGrounded());
    AGI_EXPECT(r.pos().y > 2.15f && r.pos().y < 2.60f);
    AGI_EXPECT(r.pos().z > 38.2f && r.pos().z < 42.0f);

    // Inside the Longhouse, try walking East through the solid East timber wall (x = +6.8): must be stopped!
    r.place({2.0f, 2.25f, 39.5f});
    r.walk({1.0f, 0.0f, 0.0f}, 360);
    AGI_EXPECT(r.pos().x < 6.3f && r.pos().y > 2.15f);

    // Outside the Longhouse, try walking North into the solid Front Wall to the left of the doorway (x = -4.0): blocked!
    r.place({-4.0f, 2.05f, 35.0f});
    r.walk({0.0f, 0.0f, 1.0f}, 240);
    AGI_EXPECT(r.pos().z < 37.4f);
    AGI_EXPECT(r.maxPenetration < 0.005f && !r.crushed);
}

void testArcaneSanctuaryAndDynamicProps() {
    VillageRun r;
    // Start at the base of the East Sanctuary Ramp (18, 0.05, 0) and climb to the Sacred Runestone Circle (y = 2.4 m)
    r.place({18.0f, 0.05f, 0.0f});
    r.walk({1.0f, 0.0f, 0.0f}, 700);
    AGI_EXPECT(r.character->isGrounded());
    AGI_EXPECT(r.pos().y > 2.35f && r.pos().x > 38.0f);
    // Stopped by the central Runestone Altar table block around x = 44.4
    AGI_EXPECT(r.pos().x < 45.0f);

    // Let all dynamic objects fall asleep at rest (v0.5.1 island sleeping)
    r.run(CharacterInput{}, 360);
    AGI_EXPECT(r.world.lastStepStats().awakeBodies == 0u);
    AGI_EXPECT(r.world.lastStepStats().sleepingBodies >= 15u);

    // Walk into a dynamic barrel in the square (-5.2, 0.02, 2.4) and verify it wakes and moves!
    BodyHandle targetBarrel{};
    Vec3 barrelInitialPos{};
    for (usize i = 0; i < r.world.bodyCount(); ++i) {
        const RigidBody& b = r.world.bodies()[i];
        if (b.type == BodyType::Dynamic && std::hypot(b.position.x - (-5.2f), b.position.z - 2.4f) < 0.4f) {
            targetBarrel     = r.world.bodyHandleAt(i);
            barrelInitialPos = b.position;
            break;
        }
    }
    AGI_EXPECT(!targetBarrel.isNull());
    if (!targetBarrel.isNull()) {
        r.place({barrelInitialPos.x, 0.05f, barrelInitialPos.z - 1.4f});
        r.walk({0.0f, 0.0f, 1.0f}, 180);
        const RigidBody* movedBarrel = r.world.getBody(targetBarrel);
        AGI_EXPECT(movedBarrel != nullptr);
        if (movedBarrel != nullptr) {
            const f32 disp = (movedBarrel->position - barrelInitialPos).length();
            AGI_EXPECT(disp > 0.15f);
        }
    }
    AGI_EXPECT(r.finite && r.maxPenetration < 0.008f && !r.crushed);
}

} // namespace

int main() {
    testWalkSouthRoadToCentralSquare();
    testClimbNorthRampAndEnterLonghouseInterior();
    testArcaneSanctuaryAndDynamicProps();

    if (g_failures != 0) {
        std::cerr << g_failures << " village level test failure(s)\n";
        return 1;
    }
    std::cout << "All Nordic village level tests passed.\n";
    return 0;
}
