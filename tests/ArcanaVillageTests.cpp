// v0.6 — Arcana and sword combat played in the real village, without a window.
//
// Loads `assets/village/nordic_village.scene`, the CharacterController and the
// same ArcanaGame the executable runs (sandbox/src/arcana/ArcanaGame.cpp), and
// gives it the commands a player would, in the executable's order per fixed
// tick: ArcanaGame::tick, CharacterController::update, PhysicsWorld::stepFixed.
//
//   yard          the fixtures the scene declares are found by name
//   telekinesis   pick, lift, farther and closer, sideways, turn, hold, throw
//                 at the stack; a barrel too heavy to lift is only dragged
//   gravity       a field cast on the props, each kind, ending and restoring
//   sword         light and heavy attack on a target, guard, a stool sent off
//   slash         projected from the blade, once per command, hits the stack
//   enhancement   speed, jump and blows scaled, and back
//   artifacts     nullifier on the levitated crate, on a field and on its
//                 wielder; reflector and absorber in the emitter lanes
//   reset         "reset the experiment", a scene reload and a Playground
//                 rebuild leave nothing magical behind
//   idle          with nobody casting, the character moves exactly as without it
//
// `--report` prints the measurements.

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

struct Yard {
    PhysicsWorld                         world{};
    SceneManifest                        manifest{};
    std::vector<SceneBodyInfo>           bodies;
    std::unique_ptr<CharacterController> character;
    ArcanaGame                           game{world};
    Vec3                                 lookDir{0.0f, 0.0f, 1.0f};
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
        game.bind(bodies);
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
        game.tick(commands, aim(), *character, kDt);
        character->update(input, kDt);
        world.stepFixed(kDt);
    }
    // `held`: the levels kept down for the whole time (guard, rotation).
    void run(f32 seconds, const PlayerCommands& held = {}, const CharacterInput& input = {}) {
        const int ticks = static_cast<int>(std::lround(seconds / kDt));
        for (int i = 0; i < ticks; ++i) tick(held, input);
    }
    // One press: a command that is true for exactly one tick.
    void press(bool PlayerCommands::*command, const PlayerCommands& held = {}) {
        PlayerCommands c = held;
        c.*command       = true;
        tick(c);
    }
    void select(Ability ability) {
        for (u32 i = 0; i < kAbilityCount && game.ability() != ability; ++i) press(&PlayerCommands::nextAbility);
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

// ---------------------------------------------------------------------------
void testYardIsFound() {
    Yard y;
    AGI_EXPECT(y.target("arcana_target_1") != nullptr && y.target("arcana_target_2") != nullptr &&
               y.target("arcana_target_3") != nullptr && y.target("arcana_target_stool") != nullptr);
    AGI_EXPECT(y.game.emitters().size() == 2u);
    u32 sealed = 0;
    for (const Emitter& e : y.game.emitters()) {
        sealed += e.sealed ? 1u : 0u;
        AGI_EXPECT(near(e.forward, {0.0f, 0.0f, 1.0f}, 1.0e-4f)); // the lanes run north
        AGI_EXPECT(y.target(e.name) != nullptr);                  // an emitter counts what comes back to it
    }
    AGI_EXPECT(sealed == 1u);
    AGI_EXPECT(y.game.levitators().size() == 1u && y.game.levitators()[0].prop == y.find("arcana_levitated_1"));
    AGI_EXPECT(y.game.propCount() == 16u);
    report(std::format("\n== Yard: {} targets, {} emitters, {} levitator, {} props ==", y.game.targets().size(), y.game.emitters().size(),
                       y.game.levitators().size(), y.game.propCount()));
    // A selection that goes round comes back to where it started.
    for (u32 i = 0; i < kAbilityCount; ++i) y.press(&PlayerCommands::nextAbility);
    for (u32 i = 0; i < kFieldVariantCount; ++i) y.press(&PlayerCommands::nextVariant);
    for (u32 i = 0; i < kSwordCount; ++i) y.press(&PlayerCommands::nextSword);
    AGI_EXPECT(y.game.ability() == Ability::Telekinesis && y.game.fieldVariant() == FieldVariant::Light && y.game.sword() == Sword::Steel);
}

void testTelekinesisInTheYard() {
    report("\n== Telekinesis in the yard ==");
    Yard y;
    y.run(1.0f);
    const BodyHandle crate = y.find("arcana_light_crate_1");
    const BodyHandle top   = y.find("arcana_stack_a3");
    const Vec3 topStart    = y.body(top).position;
    y.stand(kByTheCrates);
    y.lookAt(y.body(crate).position);
    y.run(0.1f);
    AGI_EXPECT(y.game.aimedBody() == crate); // what would be taken is known before taking it
    AGI_EXPECT(!y.game.isHolding());

    // Aiming at nothing that moves takes nothing.
    y.look({0.0f, 0.6f, -1.0f});
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(!y.game.isHolding() && y.active(ManifestationKind::Telekinesis) <= 1u);

    y.lookAt(y.body(crate).position);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.isHolding());
    const Manifestation* link = y.game.arcana().get(y.game.hold());
    AGI_EXPECT(link != nullptr && link->target == crate && link->owner == kPlayerCaster);
    const f32 mass = y.body(crate).mass;

    // Lift: the aim goes up and the crate follows it.
    auto holdPoint = [&]() { return y.eye() + y.lookDir * y.game.holdDistance(); };
    y.look({1.0f, 0.25f, 0.0f});
    y.run(1.5f);
    AGI_EXPECT(near(y.body(crate).position, holdPoint(), 0.05f));
    AGI_EXPECT(y.body(crate).position.y > 2.4f + 0.9f);
    const f32 lifted = y.body(crate).position.y;

    // Farther and closer.
    const f32 d0 = y.game.holdDistance();
    PlayerCommands away{};
    away.distanceDelta = 2.0f;
    y.tick(away);
    y.run(1.5f);
    AGI_EXPECT(near(y.game.holdDistance(), d0 + 2.0f, 1.0e-3f));
    AGI_EXPECT(near((y.body(crate).position - y.eye()).length(), d0 + 2.0f, 0.06f));
    PlayerCommands closer{};
    closer.distanceDelta = -100.0f; // more than there is: stops at the nearest distance
    y.tick(closer);
    y.run(1.5f);
    AGI_EXPECT(near(y.game.holdDistance(), y.game.config().holdMinDistance, 1.0e-3f));
    AGI_EXPECT(near((y.body(crate).position - y.eye()).length(), y.game.config().holdMinDistance, 0.06f));

    // Sideways: the player turns, the crate goes with the aim.
    PlayerCommands out{};
    out.distanceDelta = 2.4f;
    y.tick(out);
    y.look({0.75f, 0.2f, -0.65f});
    y.run(1.5f);
    AGI_EXPECT(near(y.body(crate).position, holdPoint(), 0.05f));

    // Turned by the player: about the vertical, at rotateSpeed.
    y.look({1.0f, 0.2f, 0.0f});
    y.run(1.5f);
    const Vec3 facingBefore = y.body(crate).rotation.rotate({1.0f, 0.0f, 0.0f});
    PlayerCommands turn{};
    turn.rotateYaw = 1.0f;
    y.run(0.5f, turn);
    y.run(1.0f);
    const Vec3 facingAfter = y.body(crate).rotation.rotate({1.0f, 0.0f, 0.0f});
    const f32 turned       = std::acos(std::clamp(Vec3::dot(facingBefore, facingAfter), -1.0f, 1.0f));
    AGI_EXPECT(near(turned, y.game.config().rotateSpeed * 0.5f, 0.08f));

    // Kept in the air: three seconds later it is where it is held, at rest.
    y.run(3.0f);
    AGI_EXPECT(near(y.body(crate).position, holdPoint(), 0.02f) && y.body(crate).linearVelocity.length() < 0.02f);
    AGI_EXPECT(y.game.isHolding() && !y.body(crate).isSleeping);
    report(std::format("small crate ({:.1f} kg): lifted to y = {:.2f}, turned {:.1f} degrees in 0.5 s, held at {:.1f} m", mass, lifted,
                       math::degrees(turned), y.game.holdDistance()));

    // Thrown at the stack of crates: it leaves fast and the stack takes the blow.
    PlayerCommands near2{};
    near2.distanceDelta = -100.0f;
    y.tick(near2);
    y.lookAt(y.body(top).position);
    y.run(1.2f);
    y.press(&PlayerCommands::throwObject);
    AGI_EXPECT(!y.game.isHolding());
    const f32 speed = y.body(crate).linearVelocity.length();
    AGI_EXPECT(speed > 15.0f);
    y.run(1.5f);
    const f32 pushed = (y.body(top).position - topStart).length();
    report(std::format("thrown at {:.1f} m/s; the top crate of the stack ended {:.2f} m from where it was", speed, pushed));
    AGI_EXPECT(pushed > 0.3f);
    AGI_EXPECT(y.overrides() == 0u);

    // A press with nothing held throws nothing; casting again takes, casting once more lets go.
    y.press(&PlayerCommands::throwObject);
    y.lookAt(y.body("arcana_light_crate_2").position);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.isHolding());
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(!y.game.isHolding());
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.isHolding());
    y.press(&PlayerCommands::endEffect); // "end the effect" lets go too
    AGI_EXPECT(!y.game.isHolding());
}

void testTooHeavyToLift() {
    Yard y;
    y.run(1.0f);
    const BodyHandle barrel = y.find("arcana_heavy_barrel");
    const Vec3 start        = y.body(barrel).position;
    y.stand({47.6f, 2.45f, -5.0f});
    y.lookAt(start);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.isHolding());
    // Asked to rise: it does not, and the hold says it is at its limit.
    y.look({1.0f, 0.6f, 0.0f});
    y.run(3.0f);
    const Manifestation* link = y.game.arcana().get(y.game.hold());
    AGI_EXPECT(link != nullptr && link->load > 1.0f);
    AGI_EXPECT(y.body(barrel).position.y - start.y < 0.03f);
    // Asked to come along the ground: it is dragged.
    y.lookAt(start + Vec3{0.0f, 0.0f, 3.0f});
    y.run(4.0f);
    const Vec3 moved = y.body(barrel).position - start;
    report(std::format("\n== Barrel of {:.0f} kg: rose {:.3f} m, dragged {:.2f} m along the ground, load {:.2f} ==", y.body(barrel).mass,
                       moved.y, std::hypot(moved.x, moved.z), link != nullptr ? y.game.arcana().get(y.game.hold())->load : 0.0f));
    AGI_EXPECT(std::hypot(moved.x, moved.z) > 0.5f);
    AGI_EXPECT(moved.y < 0.25f);
    f32 fastest = 0.0f;
    for (const RigidBody& b : y.world.bodies()) fastest = std::max(fastest, b.linearVelocity.length());
    AGI_EXPECT(fastest < 12.0f);
}

void testGravityFieldsInTheYard() {
    report("\n== Gravity fields in the yard ==");
    Yard y;
    y.run(1.5f);
    y.stand(kByTheCrates);
    const char* names[] = {"arcana_light_crate_1", "arcana_light_crate_2", "arcana_light_crate_3"};
    f32 startY[3]{};
    for (int i = 0; i < 3; ++i) startY[i] = y.body(names[i]).position.y;
    y.select(Ability::GravityField);
    y.select(FieldVariant::Inverted);
    y.lookAt({42.4f, 2.4f, -2.7f}); // the ground among the small crates
    Vec3 preview{};
    f32 radius = 0.0f;
    y.run(0.05f);
    AGI_EXPECT(y.game.fieldPreview(preview, radius) && near(preview, {42.4f, 3.4f, -2.7f}, 0.15f)); // shown before it is cast
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 1u);
    y.run(0.6f);
    f32 rise = 0.0f;
    for (int i = 0; i < 3; ++i) {
        AGI_EXPECT(y.body(names[i]).hasGravityOverride);
        AGI_EXPECT(y.body(names[i]).position.y > startY[i] + 0.3f); // falling upwards
        rise = std::max(rise, y.body(names[i]).position.y - startY[i]);
    }
    const u32 under = y.game.arcana().stats().bodiesUnderFields;
    AGI_EXPECT(under >= 3u);
    // The barrels on the far side of the altar are outside it.
    AGI_EXPECT(!y.body("arcane_dyn_barrel_1").hasGravityOverride && y.body("arcane_dyn_barrel_1").isSleeping);
    report(std::format("inverted field: {} bodies under it, highest rise after 0.6 s: {:.2f} m", under, rise));

    // Ended by its caster: gravity is back at once, and the crates come down and rest.
    y.press(&PlayerCommands::endEffect);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u && y.overrides() == 0u);
    y.run(6.0f);
    for (int i = 0; i < 3; ++i) {
        AGI_EXPECT(y.body(names[i]).position.y < 3.2f && y.body(names[i]).isSleeping);
    }

    // Every kind the player can cast does what its name says at a point inside it.
    const Vec3 g = y.world.config().gravity;
    for (u32 v = 0; v < kFieldVariantCount; ++v) {
        const FieldVariant variant = static_cast<FieldVariant>(v);
        y.select(variant);
        y.lookAt({40.5f, 2.4f, 1.5f});
        y.press(&PlayerCommands::cast);
        const ManifestationHandle field = y.game.arcana().find(kPlayerCaster, ManifestationKind::GravityField);
        const Manifestation* f         = y.game.arcana().get(field);
        AGI_EXPECT(f != nullptr);
        if (f == nullptr) continue;
        const Vec3 probe = f->center + Vec3{1.5f, 0.0f, 0.0f};
        Vec3 inside{};
        AGI_EXPECT(y.game.arcana().fieldGravityAt(probe, g, inside));
        const ArcanaGameConfig& cfg = y.game.config();
        switch (variant) {
            case FieldVariant::Light:      AGI_EXPECT(near(inside, g * cfg.lightScale, 1.0e-4f)); break;
            case FieldVariant::Heavy:      AGI_EXPECT(near(inside, g * cfg.heavyScale, 1.0e-4f)); break;
            case FieldVariant::Weightless: AGI_EXPECT(near(inside, Vec3::zero(), 0.0f)); break;
            case FieldVariant::Inverted:   AGI_EXPECT(near(inside, g * cfg.invertedScale, 1.0e-4f) && inside.y > 0.0f); break;
            case FieldVariant::Sideways:   AGI_EXPECT(std::fabs(inside.y) < 1.0e-3f && near(inside.length(), g.length(), 1.0e-3f)); break;
            case FieldVariant::Attract:    AGI_EXPECT(near(inside, g + Vec3{-cfg.attractStrength, 0.0f, 0.0f}, 1.0e-3f)); break;
            case FieldVariant::Repel:      AGI_EXPECT(near(inside, g + Vec3{cfg.repelStrength, 0.0f, 0.0f}, 1.0e-3f)); break;
        }
        report(std::format("{:24s} gravity 1.5 m east of the centre: ({:6.2f}, {:6.2f}, {:6.2f})", fieldVariantName(variant), inside.x,
                           inside.y, inside.z));
        AGI_EXPECT(y.game.arcana().endAll(kPlayerCaster, ManifestationKind::GravityField, EndReason::Released) == 1u);
    }
    // No more than the limit at once, however many are cast.
    for (int i = 0; i < 8; ++i) y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == y.game.arcana().config().maxFieldsPerCaster);

    // The player inside a field of reduced gravity jumps higher there.
    y.press(&PlayerCommands::endEffect);
    y.stand({36.5f, 2.45f, 12.0f});
    auto jumpApex = [&]() {
        const f32 ground = y.character->position().y;
        CharacterInput jump{};
        jump.jumpPressed = jump.jumpHeld = true;
        y.tick({}, jump);
        jump.jumpPressed = false;
        f32 top = 0.0f;
        for (int i = 0; i < 900 && (i < 10 || !y.character->isGrounded()); ++i) {
            y.tick({}, jump);
            top = std::max(top, y.character->position().y - ground);
        }
        return top;
    };
    const f32 plain = jumpApex();
    y.select(FieldVariant::Light);
    y.lookAt(y.character->position() + Vec3{0.3f, 0.0f, 0.3f});
    y.press(&PlayerCommands::cast);
    y.run(0.1f);
    const f32 light = jumpApex();
    report(std::format("jump: {:.2f} m, inside a field of reduced gravity: {:.2f} m", plain, light));
    AGI_EXPECT(light > 2.0f * plain); // limited by the top of the field, not by the legs
    y.run(2.0f);
    AGI_EXPECT(y.character->isGrounded());
    y.press(&PlayerCommands::endEffect);
    y.run(0.1f);
    AGI_EXPECT(near(y.character->gravity(), g * y.character->config().gravityScale, 0.0f));
}

void testSwordInTheYard() {
    report("\n== Sword in the yard ==");
    Yard y;
    y.run(1.0f);
    const BodyHandle stone = y.find("arcana_target_2");
    y.stand({46.0f, 2.45f, 4.55f});
    y.lookAt(y.body(stone).position + Vec3{0.0f, 0.4f, 0.0f});
    const combat::SwordConfig& cfg = y.game.fighter().config();

    y.press(&PlayerCommands::lightAttack);
    AGI_EXPECT(y.game.fighter().phase() == combat::SwordPhase::Windup); // the command is taken in its tick
    AGI_EXPECT(y.target("arcana_target_2")->hits == 0u);                // preparing: nothing is hit yet
    y.run(cfg.light.windup + cfg.light.active + 0.02f);
    AGI_EXPECT(y.target("arcana_target_2")->hits == 1u);
    AGI_EXPECT(near(y.target("arcana_target_2")->lastImpulse, cfg.light.impulse, 1.0e-3f));
    AGI_EXPECT(y.game.fighter().phase() == combat::SwordPhase::Recovery);
    y.run(cfg.light.recovery + 0.05f);
    AGI_EXPECT(y.game.fighter().phase() == combat::SwordPhase::Idle);

    y.press(&PlayerCommands::heavyAttack);
    y.run(cfg.heavy.windup + cfg.heavy.active + cfg.heavy.recovery + 0.05f);
    AGI_EXPECT(y.target("arcana_target_2")->hits == 2u); // once per attack, though the blade was inside it for the whole window
    AGI_EXPECT(near(y.target("arcana_target_2")->lastImpulse, cfg.heavy.impulse, 1.0e-3f));
    AGI_EXPECT(y.target("arcana_target_1")->hits == 0u && y.target("arcana_target_3")->hits == 0u);

    // Guard: held, it holds; let go, it is lowered.
    PlayerCommands guard{};
    guard.guardHeld = true;
    y.run(0.2f, guard);
    AGI_EXPECT(y.game.fighter().isGuarding());
    y.run(0.05f);
    AGI_EXPECT(!y.game.fighter().isGuarding() && y.game.fighter().phase() == combat::SwordPhase::Idle);

    // A stool is a target that moves: the blow sends it off.
    const BodyHandle stool = y.find("arcana_target_stool");
    y.stand({43.5f, 2.45f, 4.3f});
    y.lookAt(y.body(stool).position + Vec3{0.0f, 0.2f, 0.0f});
    y.press(&PlayerCommands::heavyAttack);
    f32 fastest = 0.0f;
    for (int i = 0; i < 120; ++i) {
        y.tick();
        fastest = std::max(fastest, y.body(stool).linearVelocity.length());
    }
    const f32 expected = cfg.heavy.impulse / y.body(stool).mass;
    report(std::format("target hit by a light ({:.0f} N*s) and a heavy ({:.0f} N*s) attack; stool of {:.0f} kg sent off at {:.2f} m/s (impulse / mass = {:.2f})",
                       cfg.light.impulse, cfg.heavy.impulse, y.body(stool).mass, fastest, expected));
    AGI_EXPECT(y.target("arcana_target_stool")->hits == 1u);
    AGI_EXPECT(fastest > 0.7f * expected && fastest < 1.1f * expected);
}

void testEnergySlashFromTheBlade() {
    Yard y;
    y.run(1.0f);
    const BodyHandle crate = y.find("arcana_stack_a2");
    const Vec3 start       = y.body(crate).position;
    y.stand(kByTheCrates);
    y.lookAt(start);
    y.select(Ability::EnergySlash);
    const u32 castBefore = y.game.arcana().stats().castTotal;
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.game.fighter().attack() == combat::AttackKind::Arcane);
    AGI_EXPECT(y.active(ManifestationKind::EnergySlash) == 0u); // it leaves the blade when the swing opens
    f32 released = -1.0f;
    for (int i = 0; i < 40 && released < 0.0f; ++i) {
        y.tick();
        if (y.active(ManifestationKind::EnergySlash) == 1u) released = static_cast<f32>(i + 2) * kDt; // the tick of the press counts
    }
    const combat::AttackConfig& arcane = y.game.fighter().config().arcane;
    AGI_EXPECT(released >= arcane.windup - 1.0e-4f && released <= arcane.windup + 2.0f * kDt);
    const Manifestation* slash = y.game.arcana().get(y.game.arcana().find(kPlayerCaster, ManifestationKind::EnergySlash));
    AGI_EXPECT(slash != nullptr && near(slash->direction, y.lookDir, 1.0e-4f) && slash->owner == kPlayerCaster);
    y.run(0.6f);
    AGI_EXPECT(y.active(ManifestationKind::EnergySlash) == 0u);
    AGI_EXPECT(y.game.arcana().stats().castTotal == castBefore + 1u); // one command, one cut
    y.run(1.0f);
    const f32 moved = (y.body(crate).position - start).length();
    report(std::format("\n== Energy slash: left the blade {:.3f} s after the command, pushed a crate of the stack {:.2f} m ==", released, moved));
    AGI_EXPECT(moved > 0.05f);
}

void testEnhancementInTheYard() {
    Yard y;
    y.run(1.0f);
    y.stand({36.5f, 2.45f, 12.0f});
    CharacterInput forward{};
    forward.move = {0.0f, 0.0f, 1.0f};
    y.run(1.0f, {}, forward);
    const f32 walk = y.character->velocity().length();
    y.select(Ability::Enhancement);
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u);
    y.run(1.0f, {}, forward);
    const f32 fast = y.character->velocity().length();
    const EnhancementDesc& desc = y.game.config().enhancement;
    report(std::format("\n== Enhancement: walk {:.2f} m/s -> {:.2f} m/s, blows x{:.2f} ==", walk, fast, y.game.strength()));
    AGI_EXPECT(near(fast, walk * desc.speedScale, 0.03f));
    AGI_EXPECT(near(y.game.strength(), desc.strengthScale, 1.0e-5f));
    // Cast again while running: refreshed, never stacked.
    y.press(&PlayerCommands::cast);
    y.press(&PlayerCommands::cast);
    y.run(0.5f, {}, forward);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u && near(y.character->velocity().length(), walk * desc.speedScale, 0.03f));
    // Ended by its caster: back to what it was.
    y.press(&PlayerCommands::endEffect);
    y.run(1.0f, {}, forward);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u);
    AGI_EXPECT(near(y.character->velocity().length(), walk, 0.01f) && near(y.game.strength(), 1.0f, 0.0f));
    AGI_EXPECT(y.character->modifiers() == CharacterModifiers{});

    // The blows are stronger while it lasts: the same stool, the same attack.
    f32 speed[2]{};
    for (int enhanced = 0; enhanced < 2; ++enhanced) {
        Yard duel;
        duel.run(1.0f);
        const BodyHandle stool = duel.find("arcana_target_stool");
        duel.stand({43.5f, 2.45f, 4.3f});
        duel.lookAt(duel.body(stool).position + Vec3{0.0f, 0.2f, 0.0f});
        if (enhanced == 1) {
            duel.select(Ability::Enhancement);
            duel.press(&PlayerCommands::cast);
        }
        duel.press(&PlayerCommands::lightAttack);
        for (int i = 0; i < 90; ++i) {
            duel.tick();
            speed[enhanced] = std::max(speed[enhanced], duel.body(stool).linearVelocity.length());
        }
    }
    report(std::format("light attack on the stool: {:.2f} m/s, enhanced {:.2f} m/s", speed[0], speed[1]));
    AGI_EXPECT(speed[1] > 1.6f * speed[0] && speed[1] < 2.0f * speed[0]);
}

void testNullifyingSword() {
    report("\n== Nullifying sword ==");
    Yard y;
    const BodyHandle crate = y.find("arcana_levitated_1");
    const f32 ground       = y.body(crate).position.y;
    y.stand({50.6f, 2.45f, 5.15f});
    y.look({0.0f, std::sin(math::radians(12.0f)), std::cos(math::radians(12.0f))});
    y.run(2.4f);
    const Levitator& levitator = y.game.levitators()[0];
    AGI_EXPECT(y.game.arcana().isActive(levitator.link));          // the fixture holds its crate in the air
    AGI_EXPECT(y.body(crate).position.y > ground + 2.0f);
    const f32 held = y.body(crate).position.y;

    // Plain steel through it: a blow, and the crate is still held.
    y.press(&PlayerCommands::heavyAttack);
    y.run(1.0f);
    AGI_EXPECT(y.game.arcana().isActive(levitator.link));
    y.run(1.5f);
    AGI_EXPECT(y.body(crate).position.y > ground + 1.9f);

    // The nullifier through it (a light cut, aimed at the crate): the hold
    // ends, the crate falls and stays where it falls.
    y.select(Sword::Nullifier);
    y.lookAt(y.body(crate).position);
    y.press(&PlayerCommands::lightAttack);
    y.run(0.6f);
    AGI_EXPECT(!y.game.arcana().isActive(levitator.link));
    AGI_EXPECT(y.game.message().find("anula") != std::string::npos);
    // The blow that ended the hold was also a blow: the crate is knocked away as it falls.
    y.run(2.5f);
    report(std::format("levitated crate: held at y = {:.2f}; 3.1 s after the nullifier at ({:.2f}, {:.2f}, {:.2f}), {:.2f} m/s", held,
                       y.body(crate).position.x, y.body(crate).position.y, y.body(crate).position.z, y.body(crate).linearVelocity.length()));
    AGI_EXPECT(y.body(crate).position.y < held - 1.5f);
    // The fixture takes it up again later: ending a manifestation is not breaking the world.
    // (Knocked more than 14 m away by a heavier blow it would be out of the fixture's reach.)
    y.run(y.game.config().levitatorRecast + 2.0f);
    AGI_EXPECT(y.game.arcana().isActive(levitator.link) && y.body(crate).position.y > ground + 1.5f);

    // A gravity field of the player's own, struck at its core.
    y.stand({36.5f, 2.45f, 12.0f});
    y.select(Ability::GravityField);
    y.select(FieldVariant::Weightless);
    y.lookAt(y.character->position() + Vec3{0.0f, 0.0f, 1.5f}); // the ground a step ahead: the core is at chest height
    y.press(&PlayerCommands::cast);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 1u);
    y.look({0.0f, 0.0f, 1.0f});
    y.select(Sword::Steel);
    y.press(&PlayerCommands::lightAttack);
    y.run(0.6f);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 1u); // steel passes through magic
    y.select(Sword::Nullifier);
    y.press(&PlayerCommands::lightAttack);
    y.run(0.6f);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u && y.overrides() == 0u);
    y.run(0.5f);
    AGI_EXPECT(near(y.character->gravity(), y.world.config().gravity * y.character->config().gravityScale, 0.0f));

    // Its wielder's enhancement, by raising it in guard.
    y.select(Ability::Enhancement);
    y.press(&PlayerCommands::cast);
    y.run(0.2f);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 1u && !(y.character->modifiers() == CharacterModifiers{}));
    PlayerCommands guard{};
    guard.guardHeld = true;
    y.run(0.3f, guard);
    AGI_EXPECT(y.active(ManifestationKind::Enhancement) == 0u && y.character->modifiers() == CharacterModifiers{});
}

void testReflectingSword() {
    report("\n== Reflecting sword ==");
    Yard y;
    y.run(1.0f);
    y.character->teleport(kInTheLane);
    y.tick();
    const Emitter* emitter = nullptr;
    for (const Emitter& e : y.game.emitters()) {
        if (!e.sealed) emitter = &e;
    }
    AGI_EXPECT(emitter != nullptr);
    y.lookAt(emitter->muzzle);
    y.select(Sword::Reflector);
    PlayerCommands guard{};
    guard.guardHeld = true;
    y.run(0.3f, guard); // settled on the ground of the lane
    const Vec3 feet = y.character->position();
    usize mostSlashes = 0;
    for (int i = 0; i < 324; ++i) { // 3 s in the lane: one shot goes out and comes back
        y.tick(guard);
        mostSlashes = std::max<usize>(mostSlashes, y.active(ManifestationKind::EnergySlash));
    }
    const TrainingTarget* stone = y.target(emitter->name);
    AGI_EXPECT(emitter->active && emitter->fired == 1u);
    AGI_EXPECT(stone != nullptr && stone->hits == 1u && stone->lastBy == "corte refletido"); // sent back to where it came from
    AGI_EXPECT(mostSlashes == 1u);                                                          // one slash throughout: redirected, not copied
    AGI_EXPECT((y.character->position() - feet).length() < 0.02f);                          // and the wielder took nothing
    report(std::format("emitter fired {}, the reflected slash hit it {} time(s); the wielder moved {:.3f} m", emitter->fired,
                       stone != nullptr ? stone->hits : 0u, (y.character->position() - feet).length()));

    // Without the guard the same slash hits.
    y.run(1.5f);
    AGI_EXPECT((y.character->position() - feet).length() > 0.2f);

    // The sealed emitter's slashes are not eligible: the reflector only parries them.
    Yard sealedLane;
    sealedLane.run(1.0f);
    sealedLane.character->teleport(kInTheSealedLane);
    sealedLane.tick();
    const Emitter* sealed = nullptr;
    for (const Emitter& e : sealedLane.game.emitters()) {
        if (e.sealed) sealed = &e;
    }
    AGI_EXPECT(sealed != nullptr);
    sealedLane.lookAt(sealed->muzzle);
    sealedLane.select(Sword::Reflector);
    sealedLane.run(0.3f, guard);
    const Vec3 start = sealedLane.character->position();
    sealedLane.run(2.7f, guard);
    AGI_EXPECT(sealed->fired == 1u && sealedLane.target(sealed->name)->hits == 0u);
    AGI_EXPECT(sealedLane.game.message().find("aparado") != std::string::npos);
    const f32 parried = (sealedLane.character->position() - start).length();
    report(std::format("sealed slash: not reflected, parried; the wielder was pushed {:.3f} m", parried));
    AGI_EXPECT(parried > 0.002f && parried < 0.5f); // a quarter of the push, stopped by the ground within a step
}

void testAbsorbingSword() {
    report("\n== Absorbing sword ==");
    Yard y;
    y.run(1.0f);
    y.character->teleport(kInTheLane);
    y.tick();
    const Emitter* emitter = nullptr;
    for (const Emitter& e : y.game.emitters()) {
        if (!e.sealed) emitter = &e;
    }
    y.lookAt(emitter->muzzle);
    y.select(Sword::Absorber);
    PlayerCommands guard{};
    guard.guardHeld = true;
    const f32 capacity = y.game.config().absorberCapacity;
    const f32 each     = y.game.arcana().config().slashEnergy;
    // Four shots fit; the charge is counted, never above the capacity.
    f32 mostCharge = 0.0f;
    y.run(0.3f, guard); // settled on the ground of the lane
    const Vec3 feet = y.character->position();
    for (int i = 0; i < static_cast<int>(9.7f / kDt); ++i) {
        y.tick(guard);
        mostCharge = std::max(mostCharge, y.game.charge());
    }
    AGI_EXPECT(emitter->fired == 4u);
    AGI_EXPECT(near(y.game.charge(), 4.0f * each, 1.0e-3f) && near(y.game.charge(), capacity, 1.0e-3f));
    AGI_EXPECT((y.character->position() - feet).length() < 0.02f); // absorbed: nothing reached the wielder
    // The fifth does not: it is refused, said so, and the guard only parries it.
    y.run(1.6f, guard);
    AGI_EXPECT(emitter->fired == 5u);
    AGI_EXPECT(mostCharge <= capacity + 1.0e-3f && near(y.game.charge(), capacity, 1.0e-3f));
    AGI_EXPECT(y.game.message().find("aparado") != std::string::npos);
    const f32 pushed = (y.character->position() - feet).length();
    AGI_EXPECT(pushed > 0.002f);
    report(std::format("five shots: charge {:.0f}/{:.0f} after four, the fifth refused and parried (pushed {:.3f} m)", y.game.charge(), capacity, pushed));

    // Experimental: a heavy attack releases the whole charge as one stronger slash.
    y.character->teleport({47.0f, 2.45f, -12.0f}); // out of the lane
    y.look({0.0f, 0.0f, -1.0f});
    y.run(0.3f);
    y.press(&PlayerCommands::heavyAttack);
    y.run(y.game.fighter().config().heavy.windup + 0.03f);
    const Manifestation* discharge = y.game.arcana().get(y.game.arcana().find(kPlayerCaster, ManifestationKind::EnergySlash));
    AGI_EXPECT(discharge != nullptr && near(discharge->intensity, 3.0f, 1.0e-4f));
    AGI_EXPECT(y.game.charge() == 0.0f);
    y.run(2.5f);
    // Empty again: a heavy attack is only a heavy attack.
    const u32 cast = y.game.arcana().stats().castTotal;
    y.press(&PlayerCommands::heavyAttack);
    y.run(1.2f);
    u32 mine = 0;
    for (const Manifestation& m : y.game.arcana().manifestations()) mine += (m.kind == ManifestationKind::EnergySlash && m.source == kPlayerCaster) ? 1u : 0u;
    AGI_EXPECT(mine == 0u && y.game.arcana().stats().castTotal <= cast + 1u);

    // A field struck at its core is absorbed too, and counted.
    y.stand({36.5f, 2.45f, 12.0f});
    y.select(Ability::GravityField);
    y.lookAt(y.character->position() + Vec3{0.0f, 0.0f, 1.5f});
    y.press(&PlayerCommands::cast);
    y.look({0.0f, 0.0f, 1.0f});
    y.press(&PlayerCommands::lightAttack);
    y.run(0.6f);
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u);
    AGI_EXPECT(near(y.game.charge(), y.game.arcana().config().fieldEnergy, 1.0e-3f));
}

void testResetAndReload() {
    report("\n== Reset and reload ==");
    Yard y;
    y.run(1.0f);
    struct Start {
        std::string name;
        Vec3        position;
        Quat        rotation;
    };
    std::vector<Start> props;
    for (const SceneBodyInfo& info : y.bodies) {
        if (info.role == SceneObjectRole::Dynamic && (info.name.rfind("arcana_", 0) == 0 || info.name.rfind("arcane_", 0) == 0)) {
            props.push_back({info.name, y.body(info.body).position, y.body(info.body).rotation});
        }
    }
    AGI_EXPECT(props.size() == 16u);
    const usize sceneBodies = y.bodies.size();
    const usize bodyCount   = y.world.bodyCount(); // the scene's and the character's four proxies

    // Make a mess: a crate thrown into the stack, a field over the props, an
    // enhancement, a target struck, a slash in flight, the absorber charged.
    auto mess = [](Yard& yard) {
        yard.stand(kByTheCrates);
        yard.lookAt(yard.body("arcana_light_crate_1").position);
        yard.press(&PlayerCommands::cast);
        yard.lookAt(yard.body("arcana_stack_a3").position);
        yard.run(1.0f);
        yard.press(&PlayerCommands::throwObject);
        yard.run(0.5f);
        yard.select(Ability::GravityField);
        yard.select(FieldVariant::Inverted);
        yard.lookAt({42.4f, 2.4f, -2.7f});
        yard.press(&PlayerCommands::cast);
        yard.select(Ability::Enhancement);
        yard.press(&PlayerCommands::cast);
        yard.select(Sword::Absorber);
        yard.game.arcana().castGravityField(kPlayerCaster, GravityFieldDesc{.center = yard.eye() + Vec3{1.2f, -0.2f, 0.0f}, .radius = 2.0f});
        yard.look({1.0f, 0.0f, 0.0f});
        yard.press(&PlayerCommands::lightAttack);
        yard.run(0.5f);
        yard.select(Ability::EnergySlash);
        yard.look({0.0f, 0.3f, -1.0f});
        yard.press(&PlayerCommands::cast);
        yard.select(Ability::Telekinesis);
        yard.lookAt(yard.body("arcana_light_crate_2").position);
        yard.press(&PlayerCommands::cast);
        yard.run(0.3f);
    };
    mess(y);
    AGI_EXPECT(y.game.arcana().count() >= 4u && y.game.charge() > 0.0f && y.overrides() > 0u);
    f32 scattered = 0.0f;
    for (const Start& p : props) scattered = std::max(scattered, (y.body(p.name).position - p.position).length());
    AGI_EXPECT(scattered > 0.5f);

    // "Reset the experiment": no manifestation, no charge, nothing held, every
    // prop back where the scene put it, at rest; the player where it stood.
    const Vec3 feet = y.character->position();
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(y.game.arcana().count() == 0u || y.game.arcana().count() == y.active(ManifestationKind::Telekinesis));
    AGI_EXPECT(y.active(ManifestationKind::GravityField) == 0u && y.active(ManifestationKind::EnergySlash) == 0u &&
               y.active(ManifestationKind::Enhancement) == 0u);
    AGI_EXPECT(!y.game.isHolding() && y.game.charge() == 0.0f && y.overrides() == 0u);
    AGI_EXPECT(y.character->modifiers() == CharacterModifiers{});
    AGI_EXPECT(y.game.fighter().phase() == combat::SwordPhase::Idle);
    for (const TrainingTarget& t : y.game.targets()) AGI_EXPECT(t.hits == 0u);
    AGI_EXPECT(near(y.character->position(), feet, 0.02f));
    y.run(0.5f);
    f32 worst = 0.0f;
    for (const Start& p : props) {
        if (p.name == "arcana_levitated_1") continue; // the fixture takes it up again a second later
        worst = std::max(worst, (y.body(p.name).position - p.position).length());
        AGI_EXPECT(Vec3::dot(y.body(p.name).rotation.rotate({0.0f, 1.0f, 0.0f}), p.rotation.rotate({0.0f, 1.0f, 0.0f})) > 0.999f);
    }
    report(std::format("after the mess the props were up to {:.2f} m away; after the reset, {:.4f} m", scattered, worst));
    AGI_EXPECT(worst < 0.03f); // the few millimetres they settle by
    y.run(4.0f);
    u32 awake = 0;
    for (const Start& p : props) awake += (p.name != "arcana_levitated_1" && !y.body(p.name).isSleeping) ? 1u : 0u;
    AGI_EXPECT(awake == 0u);
    AGI_EXPECT(near(y.character->gravity(), y.world.config().gravity * y.character->config().gravityScale, 0.0f));

    // A scene reload with everything active, several times over.
    for (int reload = 0; reload < 3; ++reload) {
        mess(y);
        const ManifestationHandle held = y.game.hold();
        const BodyHandle oldCrate      = y.find("arcana_light_crate_2");
        AGI_EXPECT(y.game.arcana().isActive(held));
        y.load();
        y.tick();
        AGI_EXPECT(y.bodies.size() == sceneBodies && y.world.bodyCount() == bodyCount);
        AGI_EXPECT(y.game.arcana().count() == 0u && !y.game.arcana().isActive(held) && !y.game.isHolding());
        AGI_EXPECT(!y.world.isAlive(oldCrate));              // handles of the scene before are stale
        AGI_EXPECT(y.game.charge() == 0.0f && y.overrides() == 0u);
        AGI_EXPECT(y.game.targets().size() == 6u && y.game.emitters().size() == 2u && y.game.propCount() == 16u);
        y.run(0.5f);
        AGI_EXPECT(y.character->modifiers() == CharacterModifiers{});
        AGI_EXPECT(near(y.character->gravity(), y.world.config().gravity * y.character->config().gravityScale, 0.0f));
        for (const Start& p : props) {
            if (p.name == "arcana_levitated_1") continue;
            AGI_EXPECT(near(y.body(p.name).position, p.position, 0.03f)); // the scene as it loads, not as it was left
        }
    }
    y.run(5.0f);
    u32 awakeAfter = 0;
    for (const RigidBody& b : y.world.bodies()) awakeAfter += (b.type == BodyType::Dynamic && !b.isSleeping) ? 1u : 0u;
    AGI_EXPECT(awakeAfter == 1u); // only the crate the levitator holds
}

void testPlaygroundRebuild() {
    // The Playground has no yard: Arcana works there on what the level has,
    // and a level rebuild (its reset) leaves nothing of it behind.
    PhysicsWorld world{};
    world.config().fixedDeltaTime = kDt;
    playground::PlaygroundLevel level{};
    level.build(world);
    auto character = std::make_unique<CharacterController>(world);
    ArcanaGame game{world};
    game.bind({});
    AGI_EXPECT(game.targets().empty() && game.emitters().empty() && game.propCount() == 0u);

    f32 time = 0.0f;
    AimFrame aim{};
    auto tick = [&](const PlayerCommands& commands = {}) {
        aim.eye = character->position() + character->up() * (character->height() - 0.16f);
        aim.up  = character->up();
        level.update(world, time, kDt);
        game.tick(commands, aim, *character, kDt);
        character->update(CharacterInput{}, kDt);
        world.stepFixed(kDt);
        time += kDt;
    };
    auto press = [&](bool PlayerCommands::*command) {
        PlayerCommands c{};
        c.*command = true;
        tick(c);
    };
    character->teleport(level.spawnPoint());
    for (int i = 0; i < 60; ++i) tick();
    const BodyHandle box = level.spawnBox(world, character->position() + Vec3{0.0f, 0.6f, 2.5f}, 0.25f);
    for (int i = 0; i < 90; ++i) tick();
    aim.direction = (world.getBody(box)->position - aim.eye).normalized();
    press(&PlayerCommands::cast);
    AGI_EXPECT(game.isHolding());
    aim.direction = Vec3{0.0f, 0.3f, 1.0f}.normalized();
    for (int i = 0; i < 120; ++i) tick();
    AGI_EXPECT(world.getBody(box)->position.y > 1.0f);
    press(&PlayerCommands::nextAbility);
    press(&PlayerCommands::cast); // a gravity field
    press(&PlayerCommands::nextAbility);
    press(&PlayerCommands::nextAbility);
    press(&PlayerCommands::cast); // an enhancement
    for (int i = 0; i < 30; ++i) tick();
    AGI_EXPECT(game.arcana().count() == 3u);
    const ManifestationHandle held = game.hold();

    // Rebuild without telling Arcana first: the hold notices its body is gone.
    character.reset();
    level.build(world);
    character = std::make_unique<CharacterController>(world);
    character->teleport(level.spawnPoint());
    tick();
    AGI_EXPECT(!game.arcana().isActive(held) && !game.isHolding());
    // Told (as the village does on reload): nothing at all is left.
    game.bind({});
    AGI_EXPECT(game.arcana().count() == 0u);
    for (int i = 0; i < 240; ++i) tick();
    u32 overrides = 0;
    bool finite   = true;
    for (const RigidBody& b : world.bodies()) {
        overrides += b.hasGravityOverride ? 1u : 0u;
        finite    &= std::isfinite(b.position.x + b.position.y + b.position.z);
    }
    AGI_EXPECT(overrides == 0u && finite);
    AGI_EXPECT(character->modifiers() == CharacterModifiers{} && character->isGrounded());
    AGI_EXPECT(near(character->gravity(), world.config().gravity * character->config().gravityScale, 0.0f));
}

// With nobody casting, the game layer must not change how the character moves:
// the same walk with and without it ends in the same place, bit for bit.
void testIdleArcanaChangesNothing() {
    Yard with;
    PhysicsWorld plain{};
    plain.config().fixedDeltaTime = kDt;
    std::string err;
    AGI_EXPECT(with.manifest.instantiatePhysicsOnly(plain, &err));
    CharacterController walker{plain};
    with.character->teleport({30.0f, 1.8f, 12.0f});
    walker.teleport({30.0f, 1.8f, 12.0f});
    CharacterInput in{};
    bool same = true;
    for (int i = 0; i < 1200; ++i) {
        in.move        = (i < 500) ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.3f, 0.0f, 1.0f}.normalized();
        in.sprint      = i > 300 && i < 800;
        in.jumpPressed = (i == 200 || i == 700);
        in.jumpHeld    = (i >= 200 && i < 240);
        with.tick({}, in);
        walker.update(in, kDt);
        plain.stepFixed(kDt);
        const Vec3 a = with.character->position();
        const Vec3 b = walker.position();
        same &= a.x == b.x && a.y == b.y && a.z == b.z;
    }
    const Vec3 a = with.character->velocity();
    const Vec3 b = walker.velocity();
    AGI_EXPECT(same && a.x == b.x && a.y == b.y && a.z == b.z);
    AGI_EXPECT(with.character->position().x > 38.0f); // it did walk through the yard
    AGI_EXPECT(with.game.arcana().stats().castTotal == 1u); // only the levitator did anything
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
    }
    testYardIsFound();
    testTelekinesisInTheYard();
    testTooHeavyToLift();
    testGravityFieldsInTheYard();
    testSwordInTheYard();
    testEnergySlashFromTheBlade();
    testEnhancementInTheYard();
    testNullifyingSword();
    testReflectingSword();
    testAbsorbingSword();
    testResetAndReload();
    testPlaygroundRebuild();
    testIdleArcanaChangesNothing();
    if (g_failures != 0) {
        std::cerr << g_failures << " arcana village test failure(s)\n";
        return 1;
    }
    std::cout << "All arcana village tests passed.\n";
    return 0;
}
