// Headless verification of the Nordic Living Village (150 x 150 m):
// Loads the real `assets/village/nordic_village.scene` manifest into
// PhysicsWorld and walks CharacterController through the village:
// - South entrance road to the Central Village Square (well collision)
// - North Ramp climb (y = 0 -> 2.0 m) and entry through the open South Doorway
//   into the Jarl's Great Longhouse interior (y = 2.20 m), plus wall blocking
// - East Ramp climb (y = 0 -> 2.4 m) to the Sacred Runestone Circle (Arcana area)
// - Dynamic barrel/crate pushing and v0.5.1 island sleeping at rest.
// - v0.5.3: routes through every accessible area, in and out of the
//   Longhouse, and across the places where the playtest met obstacles nobody
//   could see (the south slopes, the corners between ramps, the boundary).
//   A route that fails names the collider that stopped the character.

#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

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
    std::vector<SceneBodyInfo>           bodies;
    std::unique_ptr<CharacterController> character;
    std::string                          lastBlocker; // name of the last collider that stopped the character
    f32  maxPenetration{0.0f};
    f32  maxBodySpeed{0.0f};
    f32  lowestY{0.0f};
    bool crushed{false};
    bool finite{true};

    VillageRun() {
        const std::filesystem::path assetsDir = findVillageAssetsDir();
        std::string err;
        AGI_EXPECT(village::ensureVillageAssetsOnDisk(assetsDir, &err));
        AGI_EXPECT(manifest.loadFromFile(assetsDir / "nordic_village.scene", &err));
        world.config().fixedDeltaTime = kDt;
        AGI_EXPECT(manifest.instantiatePhysicsOnly(world, &err, &bodies));
        character = std::make_unique<CharacterController>(world);
    }

    void place(const Vec3& feet) {
        character->teleport(feet);
        run(CharacterInput{}, 30);
        lastBlocker.clear();
        lowestY = pos().y;
    }

    [[nodiscard]] std::string nameOf(BodyHandle body) const {
        for (const SceneBodyInfo& info : bodies) {
            if (info.body == body) {
                return info.name;
            }
        }
        return "unnamed body";
    }

    void tick(const CharacterInput& in) {
        character->update(in, kDt);
        const CharacterDebugInfo& debug = character->debugInfo();
        for (u32 i = 0; i < debug.contactCount; ++i) {
            const CharacterContact& contact = debug.contacts[i];
            if (contact.kind == CharacterContact::Kind::Wall || contact.kind == CharacterContact::Kind::Steep ||
                contact.kind == CharacterContact::Kind::Ceiling) {
                lastBlocker = nameOf(contact.body);
            }
        }
        world.stepFixed(kDt);
        const Vec3 p = character->position();
        finite &= std::isfinite(p.x + p.y + p.z);
        lowestY = std::min(lowestY, p.y);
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

    // Walks straight at (x, z) until it is within 0.4 m, as a player holding
    // the stick would. False when something is in the way for too long.
    [[nodiscard]] bool walkTo(f32 x, f32 z) {
        const f32 start = std::hypot(x - pos().x, z - pos().z);
        const int limit = static_cast<int>(start / 1.5f / kDt) + 240; // a slow 1.5 m/s, plus 2 s
        for (int i = 0; i < limit; ++i) {
            const Vec3 to{x - pos().x, 0.0f, z - pos().z};
            const f32 left = to.length();
            if (left < 0.4f) {
                return true;
            }
            CharacterInput in{};
            in.move = to / left;
            tick(in);
        }
        return false;
    }

    [[nodiscard]] Vec3 pos() const noexcept { return character->position(); }
};

struct Waypoint {
    f32 x, z;
    f32 above{0.0f}; // height over the terrain: a floor or a step the waypoint is on
};

// Walks the route and checks, at every waypoint, that the character arrived,
// stands on the ground and is at the height of the ground drawn where it
// stopped (sampleVillageTerrainHeight is what nordic_terrain.glb is built from).
void walkRoute(const char* name, const Vec3& start, std::initializer_list<Waypoint> route) {
    VillageRun r;
    r.place(start);
    AGI_EXPECT(r.character->isGrounded());
    for (const Waypoint& w : route) {
        const bool arrived = r.walkTo(w.x, w.z);
        const Vec3 p       = r.pos();
        const f32 expected = village::sampleVillageTerrainHeight(p.x, p.z) + w.above;
        if (!arrived || !r.character->isGrounded() || std::fabs(p.y - expected) > 0.03f) {
            std::cerr << std::format("[FAIL] route '{}' to ({:.1f}, {:.1f}): at ({:.2f}, {:.2f}, {:.2f}), expected height {:.2f}, {}, {}\n",
                                     name, w.x, w.z, p.x, p.y, p.z, expected,
                                     r.character->isGrounded() ? "grounded" : "in the air",
                                     r.lastBlocker.empty() ? std::string("nothing in the way") : "stopped by '" + r.lastBlocker + "'");
            ++g_failures;
            return;
        }
    }
    // Never under the ground on the way (a hole), never crushed, never inside a collider.
    AGI_EXPECT(r.lowestY > -0.05f);
    AGI_EXPECT(r.finite && !r.crushed && r.maxPenetration < 0.008f);
}

void testWalkSouthRoadToCentralSquare() {
    VillageRun r;
    r.place(r.manifest.spawnPosition());
    AGI_EXPECT(r.character->isGrounded());
    AGI_EXPECT(std::fabs(r.pos().y) < 0.02f);

    // Walk north along the approach road into the square. The fire pit in the
    // middle is a ring of stones a hand high: it is walked over, not around
    // (until v0.5.3 a 0.8 m box nobody could see stood on it).
    AGI_EXPECT(r.walkTo(0.0f, -9.5f));
    AGI_EXPECT(r.character->isGrounded() && std::fabs(r.pos().y) < 0.02f);
    AGI_EXPECT(r.maxPenetration < 0.005f && !r.crushed);

    // Place just north of the fire pit (0, 0.05, -3.5) and walk north into the Village Well at (0, 0, 0)
    r.place({0.0f, 0.05f, -3.5f});
    r.walk({0.0f, 0.0f, 1.0f}, 200);
    AGI_EXPECT(r.pos().z < -1.2f); // stopped by the stone well collider
    AGI_EXPECT(r.lastBlocker == "village_well");
    AGI_EXPECT(r.maxPenetration < 0.005f && !r.crushed);
}

void testClimbNorthRampAndEnterLonghouseInterior() {
    VillageRun r;
    // Start at the base of the North Ramp (0, 0.05, 14.0)
    r.place({0.0f, 0.05f, 14.0f});
    AGI_EXPECT(r.character->isGrounded() && std::fabs(r.pos().y) < 0.05f);

    // Walk north up the 14 m ramp onto the North Terrace (y = 2.0 m) and through
    // the open 2.2 m South Doorway of the Jarl's Great Longhouse (z = 37.7)
    AGI_EXPECT(r.walkTo(0.0f, 36.0f));
    AGI_EXPECT(r.character->isGrounded() && std::fabs(r.pos().y - 2.0f) < 0.05f);
    AGI_EXPECT(r.walkTo(0.0f, 40.0f));
    AGI_EXPECT(r.character->isGrounded());
    AGI_EXPECT(r.pos().y > 2.15f && r.pos().y < 2.30f); // on the plank floor

    // Inside the Longhouse, try walking East through the solid East timber wall (x = +6.8): must be stopped!
    r.place({2.0f, 2.25f, 39.5f});
    r.walk({1.0f, 0.0f, 0.0f}, 360);
    AGI_EXPECT(r.pos().x < 6.3f && r.pos().y > 2.15f);
    AGI_EXPECT(r.lastBlocker == "jarl_longhouse");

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
    AGI_EXPECT(r.lastBlocker == "arcane_altar");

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

// v0.5.3: the accessible areas, walked.
void testRoutesThroughTheVillage() {
    // South gate, across the square, up the north ramp, into the Longhouse
    // (plank floor 0.2 m over the terrace), around inside it and out again.
    walkRoute("gate to longhouse and back", {0.0f, 0.05f, -24.0f}, {
        {0.0f, -9.0f}, {4.0f, -9.0f}, {4.0f, 8.0f}, {0.0f, 12.0f}, {0.0f, 30.0f}, {0.0f, 36.0f},
        {0.0f, 39.6f, 0.2f}, {-5.5f, 39.6f, 0.2f}, {5.5f, 39.6f, 0.2f}, {0.0f, 39.6f, 0.2f},
        {0.0f, 36.0f}, {0.0f, 31.0f}, {0.0f, 12.0f}});

    // West road, up the west ramp, under the sails of the mill and around its tower.
    walkRoute("west road to the mill", {-4.0f, 0.05f, -9.5f}, {
        {-10.0f, 0.0f}, {-19.0f, 0.0f}, {-32.0f, 0.0f}, {-36.0f, -4.0f}, {-39.0f, -4.0f}, {-38.5f, -8.5f},
        {-46.0f, -9.0f}, {-46.0f, 1.0f}, {-36.0f, 0.0f}, {-20.0f, 0.0f}});

    // East road, up the east ramp, onto the first step of the altar (0.22 m),
    // then around the south of the stone circle.
    walkRoute("east road to the stone circle", {6.0f, 0.05f, -2.0f}, {
        {19.0f, 0.0f}, {34.0f, 0.0f}, {41.2f, 0.0f}, {43.4f, 0.0f, 0.22f}, {41.2f, 0.0f},
        {36.6f, -12.0f}, {46.0f, -13.0f}, {56.0f, -13.0f}});

    // Where the playtest could not pass. South of z = -20 the ground rises
    // gently east and west of the road; the colliders used to be 2 m cliffs
    // at x = +-20 there.
    walkRoute("south-west slope", {-16.0f, 0.05f, -45.0f}, {{-26.0f, -45.0f}, {-36.0f, -45.0f}, {-36.0f, -24.0f}});
    walkRoute("south-east slope", {16.0f, 0.05f, -45.0f}, {{27.0f, -45.0f}, {38.0f, -45.0f}, {38.0f, -24.0f}});
    // The corners between the side ramps and the north ramp had no floor at
    // all (x = 20..24, z = 20..30, and the same on the west).
    walkRoute("north-east corner", {26.0f, 1.1f, 12.0f}, {{22.0f, 25.0f}, {22.0f, 33.0f}, {27.0f, 33.0f}});
    walkRoute("north-west corner", {-26.0f, 1.05f, 12.0f}, {{-22.0f, 25.0f}, {-22.0f, 33.0f}, {-28.0f, 33.0f}});
    // South of z = -65 the road had no floor either.
    walkRoute("south end of the road", {0.0f, 0.05f, -50.0f}, {{0.0f, -73.0f}, {12.0f, -73.0f}});
}
// What must stop the character is what the player sees there.
void testObstaclesAreTheOnesThatAreDrawn() {
    {   // The boundary: an unseen wall by design, at the edge of the valley.
        VillageRun r;
        r.place({0.0f, 0.05f, -70.0f});
        r.walk({0.0f, 0.0f, -1.0f}, 480);
        AGI_EXPECT(r.character->isGrounded() && std::fabs(r.pos().y) < 0.02f);
        AGI_EXPECT(r.pos().z < -74.4f && r.pos().z > -74.8f);
        AGI_EXPECT(r.lastBlocker == "boundary_south");
    }
    {   // The mill tower, from the east, under the sails: the sails are out of reach.
        VillageRun r;
        r.place({-37.0f, 2.05f, -4.0f});
        r.walk({-1.0f, 0.0f, 0.0f}, 360);
        // The wall of the tower, not the sails 1 m before it. The tower is
        // drawn 2.30 m wide at the ground and since v0.6.7C-R1 that is where
        // it is solid (it was an octagon 1.94 m across the flats: the
        // character stopped 0.3 m inside the wall that is drawn).
        AGI_EXPECT(r.pos().x < -39.15f && r.pos().x > -39.55f);
        AGI_EXPECT(r.lastBlocker == "west_mill_tower");
    }
    {   // A market stall is 1.65 m wide: 2.5 m beside it the way is free
        // (its collider used to reach 1.7 m from its centre).
        VillageRun r;
        r.place({-7.5f, 0.05f, 1.0f});
        AGI_EXPECT(r.walkTo(-7.5f, 2.4f)); // up to the counter
        r.place({-10.2f, 0.05f, 1.0f});
        AGI_EXPECT(r.walkTo(-10.2f, 8.0f)); // past its side
        AGI_EXPECT(r.lastBlocker.empty());
        if (!r.lastBlocker.empty()) std::cerr << "   beside the stall, stopped by " << r.lastBlocker << '\n';
    }
    {   // A crate is 0.37 m tall, about the radius of the capsule: leaning on
        // it used to leave the character "in the air" on the paving stones.
        VillageRun r;
        r.place({9.2f, 0.05f, 3.4f});
        int airTicks = 0;
        for (int i = 0; i < 360; ++i) {
            CharacterInput in{};
            in.move   = (i < 240) ? Vec3{0.0f, 0.0f, 1.0f} : Vec3{}; // run north into it, then stand
            in.sprint = true;
            r.tick(in);
            airTicks += r.character->isGrounded() ? 0 : 1;
        }
        AGI_EXPECT(airTicks == 0);
        // It slides along the crate into the corner the crate makes with the stall.
        AGI_EXPECT(r.lastBlocker == "sq_static_crate_1" || r.lastBlocker == "market_stall_east");
        AGI_EXPECT(std::fabs(r.pos().y) < 0.01f && r.pos().z < 5.2f);
    }}

} // namespace

int main() {
    testWalkSouthRoadToCentralSquare();
    testClimbNorthRampAndEnterLonghouseInterior();
    testArcaneSanctuaryAndDynamicProps();
    testRoutesThroughTheVillage();
    testObstaclesAreTheOnesThatAreDrawn();

    if (g_failures != 0) {
        std::cerr << g_failures << " village level test failure(s)\n";
        return 1;
    }
    std::cout << "All Nordic village level tests passed.\n";
    return 0;
}
