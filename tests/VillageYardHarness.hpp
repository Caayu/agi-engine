#pragma once

// The village as the tests play it (v0.6, shared since v0.6.1): the real
// `assets/village/nordic_village.scene`, the CharacterController and the same
// ArcanaGame the executable runs, driven in the executable's order per fixed
// tick: ArcanaGame::tick, CharacterController::update, PhysicsWorld::stepFixed.
// Included by one test file each (everything here has internal linkage).

#include "../sandbox/src/arcana/ArcanaGame.hpp"
#include "../sandbox/src/playground/PlaygroundLevel.hpp"
#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::arcana;
using namespace agi::sandbox;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

constexpr f32 kDt = 1.0f / 120.0f;

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }
bool near(const Vec3& a, const Vec3& b, f32 eps) { return (a - b).length() <= eps; }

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

// Where the scripted scenes of the executable stand too.
constexpr Vec3 kByTheCrates{38.4f, 2.45f, -1.9f};
constexpr Vec3 kInTheLane{43.9f, 2.45f, -21.0f};
constexpr Vec3 kInTheSealedLane{50.9f, 2.45f, -21.0f};
constexpr Vec3 kElementsYard{41.0f, 2.45f, 29.0f}; // v0.6.2: where key 5 puts the player
constexpr Vec3 kProgressBench{57.6f, 2.45f, 0.0f}; // v0.6.3: where key U puts the player, in front of the four stations

struct Yard {
    PhysicsWorld                         world{};
    SceneManifest                        manifest{};
    std::vector<SceneBodyInfo>           bodies;
    std::unique_ptr<CharacterController> character;
    ArcanaGame                           game{world};
    Vec3                                 lookDir{0.0f, 0.0f, 1.0f};
    f32                                  dt{kDt}; // the fixed tick of this yard
    bool                                 ok{false};

    Yard() {
        const std::filesystem::path assetsDir = findVillageAssetsDir();
        std::string err;
        ok = village::ensureVillageAssetsOnDisk(assetsDir, &err) && manifest.loadFromFile(assetsDir / "nordic_village.scene", &err);
        AGI_EXPECT(ok);
        world.config().fixedDeltaTime = kDt;
        load();
    }

    // What the executable does to load, and to reload, the scene.
    void load() {
        character.reset();
        bodies.clear();
        world.clear();
        std::string err;
        ok = ok && manifest.instantiatePhysicsOnly(world, &err, &bodies);
        AGI_EXPECT(ok);
        character = std::make_unique<CharacterController>(world);
        // Where the executable puts the player (until v0.6.7C-R1 the harness left
        // it at the origin of the world, which is inside the village well: it was
        // pushed out onto the box the well then was).
        character->teleport(manifest.spawnPosition());
        game.bind(bodies, manifest.waters());
    }

    [[nodiscard]] BodyHandle find(std::string_view name) const {
        for (const SceneBodyInfo& info : bodies) {
            if (info.name == name) {
                return info.body;
            }
        }
        return {};
    }
    [[nodiscard]] const RigidBody& body(BodyHandle handle) const { return *world.getBody(handle); }
    [[nodiscard]] const RigidBody& body(std::string_view name) const { return *world.getBody(find(name)); }
    [[nodiscard]] Vec3 eye() const { return character->position() + character->up() * (character->height() - 0.16f); }

    void stand(const Vec3& feet) {
        character->teleport(feet);
        run(0.25f);
    }
    void look(const Vec3& direction) { lookDir = direction.normalized(); }
    void lookAt(const Vec3& point) { lookDir = (point - eye()).normalized(); }

    [[nodiscard]] AimFrame aim() const {
        AimFrame a{};
        a.eye       = eye();
        a.direction = lookDir;
        a.up        = character->up();
        a.yaw       = std::atan2(lookDir.x, lookDir.z);
        return a;
    }

    void tick(const PlayerCommands& commands = {}, const CharacterInput& input = {}) {
        game.tick(commands, aim(), *character, dt);
        character->update(input, dt);
        world.stepFixed(dt);
        game.lateTick(*character, dt);
    }
    // `held`: the levels kept down for the whole time (guard, rotation).
    void run(f32 seconds, const PlayerCommands& held = {}, const CharacterInput& input = {}) {
        const int ticks = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < ticks; ++i) tick(held, input);
    }
    // One press: a command that is true for exactly one tick.
    void press(bool PlayerCommands::*command, const PlayerCommands& held = {}) {
        PlayerCommands c = held;
        c.*command       = true;
        tick(c);
    }
    // A scenario that needs more than one bar of mana or stamina asks the
    // bench for it, by the command the executable has for that.
    void rest() { press(&PlayerCommands::benchRestore); }
    void select(Ability ability) {
        for (u32 i = 0; i < kAbilityTotal && game.ability() != ability; ++i) press(&PlayerCommands::nextAbility);
    }
    void select(FieldVariant variant) {
        for (u32 i = 0; i < kFieldVariantCount && game.fieldVariant() != variant; ++i) press(&PlayerCommands::nextVariant);
    }
    void select(Sword sword) {
        for (u32 i = 0; i < kSwordCount && game.sword() != sword; ++i) press(&PlayerCommands::nextSword);
    }
    [[nodiscard]] const TrainingTarget* target(std::string_view name) const {
        for (const TrainingTarget& t : game.targets()) {
            if (t.name == name) return &t;
        }
        return nullptr;
    }
    [[nodiscard]] u32 active(ManifestationKind kind) const { return game.arcana().stats().active[static_cast<usize>(kind)]; }
    [[nodiscard]] u32 overrides() const {
        u32 n = 0;
        for (const RigidBody& b : world.bodies()) n += b.hasGravityOverride ? 1u : 0u;
        return n;
    }
};

} // namespace
