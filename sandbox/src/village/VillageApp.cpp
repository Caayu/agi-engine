#include "VillageApp.hpp"

#include "../social/SocialBench.hpp"
#include "agi/core/StartupTrace.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <format>
#include <thread>

namespace agi::village {

namespace {

using math::Quat;
using math::Vec2;
using math::Vec3;
using math::Vec4;
using Clock = std::chrono::steady_clock;

constexpr f32 kFixedDt       = 1.0f / 120.0f;
constexpr u32 kMaxTicksFrame = 8;

enum Action : u16 {
    Jump, Sprint, SprintToggle, CrouchHold, CrouchToggle,
    ToggleView, SwapShoulder,
    Push, SpawnBarrel, SpawnCrate, SpawnStool,
    TeleportGate, TeleportSquare, TeleportLonghouse, TeleportArcane,
    Respawn, ReloadScene,
    ToggleOverlay, ToggleCulling, ToggleColliders, CycleGravity, Launch, SlowMotion, Pause,
    FovUp, FovDown, SensitivityUp, SensitivityDown, InvertY, ToggleBob,
    CycleFrameCap, ToggleVsync, Release,
    // v0.6 Arcana and sword combat
    LightAttack, HeavyAttack, Guard, CastArcana, EndArcana, NextAbility, NextVariant, NextSword, ResetArcana,
    // v0.6.1 RPG test bench: not gameplay
    BenchHeal, BenchRestore, BenchDrain, BenchBuild, BenchEffect,
    // v0.6.2 Elements
    TeleportElements, NextElement, BenchEmitter,
    // v0.6.3 Organic Progression
    UseStation, TeleportProgress, BenchProfile, SaveProgress, LoadProgress,
    // v0.6.7B the player's own gravity (bench): towards the aimed surface, the world's back, strength, follow the ground
    GravityAim, GravityRelease, GravityStrength, GravitySurface,
    // v0.6.7D the dodge
    Dodge,
    ActionCount
};

enum Axis : u16 { MoveX, MoveY, LookX, LookY, PadLookX, PadLookY, Zoom, RotateYaw, RotatePitch, AxisCount };

// A press waits this long for the next fixed tick to take it (as the jump does).
constexpr f32 kPressWindow = 0.15f;

[[nodiscard]] f64 elapsedUs(Clock::time_point t0) {
    return std::chrono::duration<f64, std::micro>(Clock::now() - t0).count();
}

struct GravityMode {
    f32         gravity;
    const char* name;
};
constexpr GravityMode kGravityModes[3] = {
    {-9.81f, "normal (9,81 m/s²)"},
    {-1.62f, "lunar (1,62 m/s²)"},
    { 0.0f,  "zero"}
};

constexpr Vec4 kColorBody{0.78f, 0.82f, 0.88f, 1.0f};
constexpr Vec4 kColorVisor{0.12f, 0.16f, 0.22f, 1.0f};

// ---- Scripted Arcana scenes (--arcana-demo NAME) ---------------------------
// Each one stands the player in the yard and gives commands through the real
// input path (keys and buttons into InputSystem) at simulated times, so the
// run exercises what a person's hands would: bindings, presses consumed per
// tick, the game logic and the effects. Times are seconds of simulation.
struct DemoStep {
    enum class Type : u8 { Stand, Look, Aim, Tap, KeyDown, KeyUp, Click, ButtonDown, ButtonUp, Wheel, End };
    f32         time{0.0f};
    Type        type{Type::End};
    Key         key{Key::Unknown};
    MouseButton button{MouseButton::Left};
    Vec3        position{};   // Stand: feet. Aim: the point to look at
    f32         yaw{0.0f};    // Stand, Look: degrees
    f32         pitch{0.0f};
    f32         amount{0.0f}; // Wheel: notches
};

[[nodiscard]] DemoStep stand(f32 t, const Vec3& feet, f32 yaw, f32 pitch) {
    DemoStep s{};
    s.time = t; s.type = DemoStep::Type::Stand; s.position = feet; s.yaw = yaw; s.pitch = pitch;
    return s;
}
[[nodiscard]] DemoStep look(f32 t, f32 yaw, f32 pitch) {
    DemoStep s{};
    s.time = t; s.type = DemoStep::Type::Look; s.yaw = yaw; s.pitch = pitch;
    return s;
}
// Look at a point of the world from wherever the character's eye is then (v0.6.2).
[[nodiscard]] DemoStep aimAt(f32 t, const Vec3& point) {
    DemoStep s{};
    s.time = t; s.type = DemoStep::Type::Aim; s.position = point;
    return s;
}
[[nodiscard]] DemoStep keyStep(f32 t, DemoStep::Type type, Key key) {
    DemoStep s{};
    s.time = t; s.type = type; s.key = key;
    return s;
}
[[nodiscard]] DemoStep buttonStep(f32 t, DemoStep::Type type, MouseButton button) {
    DemoStep s{};
    s.time = t; s.type = type; s.button = button;
    return s;
}
[[nodiscard]] DemoStep wheel(f32 t, f32 notches) {
    DemoStep s{};
    s.time = t; s.type = DemoStep::Type::Wheel; s.amount = notches;
    return s;
}
[[nodiscard]] DemoStep finish(f32 t) {
    DemoStep s{};
    s.time = t; s.type = DemoStep::Type::End;
    return s;
}

[[nodiscard]] std::vector<DemoStep> buildDemo(std::string_view name) {
    using T = DemoStep::Type;
    const Vec3 byTheCrates{38.4f, 2.45f, -1.9f}; // west of the small crates, the stack beyond them
    const Vec3 inTheLane{43.9f, 2.45f, -21.0f};  // 9 m in front of the first emitter
    if (name == "telekinesis") {
        return {stand(0.0f, byTheCrates, 90.0f, 26.0f),
                keyStep(0.5f, T::Tap, Key::F),                                           // take the small crate ahead
                look(1.0f, 90.0f, 6.0f),                                                 // raise it
                wheel(1.5f, 3.0f),                                                       // farther
                keyStep(2.0f, T::KeyDown, Key::Right), keyStep(2.7f, T::KeyUp, Key::Right), // turn it
                look(3.0f, 116.0f, 9.0f),                                                // towards the stack of crates
                keyStep(4.0f, T::Tap, Key::E),                                           // throw
                finish(4.45f)};
    }
    if (name == "gravity") {
        return {stand(0.0f, byTheCrates, 100.0f, 18.0f),
                keyStep(0.4f, T::Tap, Key::Tab),                                         // gravity field
                keyStep(0.7f, T::Tap, Key::Z), keyStep(1.0f, T::Tap, Key::Z), keyStep(1.3f, T::Tap, Key::Z), // inverted
                keyStep(1.7f, T::Tap, Key::F),
                finish(2.35f)};                                                          // the crates on their way up
    }
    if (name == "combat") {
        return {stand(0.0f, {46.0f, 2.45f, 4.55f}, 0.0f, 4.0f),                          // in front of the middle target
                buttonStep(0.5f, T::Click, MouseButton::Left),
                buttonStep(1.3f, T::Click, MouseButton::Middle),
                finish(1.69f)};                                                          // inside the heavy blow
    }
    if (name == "slash") {
        return {stand(0.0f, byTheCrates, 116.0f, 8.0f),
                keyStep(0.4f, T::Tap, Key::Tab), keyStep(0.7f, T::Tap, Key::Tab),        // energy slash
                keyStep(1.1f, T::Tap, Key::F),
                finish(1.30f)};                                                          // the cut in flight
    }
    if (name == "enhance") {
        return {stand(0.0f, {36.0f, 2.45f, 0.0f}, 90.0f, 2.0f),
                keyStep(0.3f, T::Tap, Key::Tab), keyStep(0.6f, T::Tap, Key::Tab), keyStep(0.9f, T::Tap, Key::Tab),
                keyStep(1.2f, T::Tap, Key::F),
                keyStep(1.4f, T::KeyDown, Key::W),
                finish(2.4f)};
    }
    if (name == "nullify") {
        return {stand(0.0f, {50.6f, 2.45f, 5.15f}, 0.0f, -12.0f),                        // under the crate the levitator holds
                keyStep(0.4f, T::Tap, Key::X),                                           // nullifying sword
                buttonStep(2.9f, T::Click, MouseButton::Middle),                         // overhead blow through the crate
                finish(3.40f)};
    }
    if (name == "reflect") {
        return {stand(0.0f, inTheLane, 185.7f, 0.0f),
                keyStep(0.2f, T::Tap, Key::X), keyStep(0.5f, T::Tap, Key::X),            // reflecting sword
                buttonStep(0.7f, T::ButtonDown, MouseButton::Right),                     // guard
                finish(1.50f)};                                                          // the slash on its way back
    }
    if (name == "absorb") {
        return {stand(0.0f, inTheLane, 185.7f, 0.0f),
                keyStep(0.2f, T::Tap, Key::X), keyStep(0.5f, T::Tap, Key::X), keyStep(0.8f, T::Tap, Key::X), // absorbing sword
                buttonStep(1.0f, T::ButtonDown, MouseButton::Right),                     // guard through five shots: four fit
                finish(11.4f)};
    }
    // ---- v0.6.1: the RPG core, through the same input path -------------------
    const Vec3 atTheCommonTarget{46.0f, 2.45f, 4.55f}; // in front of the middle target
    const Vec3 nearTheEmitter{43.2f, 2.45f, -26.0f};   // 4 m in front of the first emitter: pushed along the lane, not out of it
    if (name == "rpg-attack") {
        return {stand(0.0f, atTheCommonTarget, 0.0f, 4.0f),
                buttonStep(0.5f, T::Click, MouseButton::Left), buttonStep(0.82f, T::Click, MouseButton::Left),
                buttonStep(1.14f, T::Click, MouseButton::Left),                          // three light attacks in a chain
                buttonStep(1.7f, T::Click, MouseButton::Middle),                         // heavy
                buttonStep(2.7f, T::Click, MouseButton::Middle),                         // heavy
                buttonStep(3.7f, T::Click, MouseButton::Middle),                         // refused: the stamina is not back yet
                buttonStep(5.2f, T::Click, MouseButton::Middle),                         // heavy: the target is defeated
                finish(5.75f)};
    }
    if (name == "rpg-guard") {
        return {stand(0.0f, inTheLane, 185.7f, 0.0f),
                buttonStep(0.4f, T::ButtonDown, MouseButton::Right),                     // plain steel through three shots
                keyStep(7.0f, T::Tap, Key::F9),                                          // bench: stamina gone
                finish(9.0f)};                                                           // the fourth breaks the guard
    }
    if (name == "rpg-defeat") {
        return {stand(0.0f, nearTheEmitter, 180.0f, 0.0f),                               // unguarded until defeated
                keyStep(16.0f, T::Tap, Key::Num0),                                       // reset the experiment
                finish(16.6f)};
    }
    if (name == "rpg-mana") {
        return {stand(0.0f, byTheCrates, 270.0f, 20.0f),                                 // facing away from the crates
                keyStep(0.3f, T::Tap, Key::Tab),                                         // gravity field
                keyStep(0.6f, T::Tap, Key::F), keyStep(0.9f, T::Tap, Key::F), keyStep(1.2f, T::Tap, Key::F), // three: 75 mana
                keyStep(1.5f, T::Tap, Key::Tab), keyStep(1.8f, T::Tap, Key::Tab), keyStep(2.1f, T::Tap, Key::Tab), // telekinesis again
                look(2.4f, 90.0f, 26.0f),
                keyStep(2.9f, T::Tap, Key::F),                                           // take the small crate with what is left
                look(3.4f, 90.0f, 6.0f),                                                 // and hold it up until the mana ends
                finish(13.5f)};
    }
    if (name == "rpg-throw") {
        return {stand(0.0f, byTheCrates, 90.0f, 26.0f),
                keyStep(0.5f, T::Tap, Key::F),                                           // take the small crate ahead
                look(1.2f, 18.8f, 0.5f),                                                 // swing it towards the nearest target, 9 m away
                keyStep(2.8f, T::Tap, Key::E),                                           // throw: blunt damage by impact
                finish(3.6f)};
    }
    // ---- v0.6.2: Elements, in the yard north of the circle ------------------------
    // I goes to the elemental abilities (fire first) and then round them: fire,
    // frost, lightning, water, wind.
    if (name == "elements-a") { // fire melts ice; the water stays; a pulse follows the water
        const Vec3 ice{47.0f, 2.6f, 27.0f};
        const Vec3 wetStone{47.9f, 2.41f, 27.5f};
        return {stand(0.0f, {44.0f, 2.45f, 27.0f}, 90.0f, 10.0f),
                aimAt(0.3f, ice),
                keyStep(0.4f, T::Tap, Key::I),                                           // fire
                keyStep(0.8f, T::Tap, Key::F),
                aimAt(5.8f, {47.0f, 2.55f, 27.0f}), keyStep(6.0f, T::Tap, Key::F),
                aimAt(11.0f, {47.0f, 2.5f, 27.0f}), keyStep(11.2f, T::Tap, Key::F),
                aimAt(16.4f, wetStone),                                                  // the stone between ice, iron and target: wet now
                keyStep(16.6f, T::Tap, Key::I), keyStep(16.9f, T::Tap, Key::I),          // frost, lightning
                keyStep(17.3f, T::Tap, Key::F),
                finish(17.62f)};                                                         // the arcs
    }
    if (name == "elements-b") { // water on stone, frozen, walked on, thawed
        const Vec3 from{42.5f, 2.45f, 25.7f};
        const Vec3 spot{45.6f, 2.41f, 25.7f};
        return {stand(0.0f, from, 90.0f, 20.0f),
                aimAt(0.2f, spot),
                keyStep(0.3f, T::Tap, Key::I), keyStep(0.5f, T::Tap, Key::I), keyStep(0.7f, T::Tap, Key::I), keyStep(0.9f, T::Tap, Key::I), // water
                keyStep(1.2f, T::Tap, Key::F),
                keyStep(2.0f, T::Tap, Key::I), keyStep(2.2f, T::Tap, Key::I), keyStep(2.4f, T::Tap, Key::I), // wind, fire, frost
                keyStep(2.7f, T::Tap, Key::F),
                keyStep(7.2f, T::KeyDown, Key::W), keyStep(7.9f, T::KeyUp, Key::W),      // onto the ice, and let go
                stand(10.5f, from, 90.0f, 20.0f),
                aimAt(10.6f, spot),
                keyStep(10.7f, T::Tap, Key::I), keyStep(10.9f, T::Tap, Key::I), keyStep(11.1f, T::Tap, Key::I), keyStep(11.3f, T::Tap, Key::I), // fire
                keyStep(11.6f, T::Tap, Key::F),
                finish(14.0f)};
    }
    if (name == "elements-c") { // one cast of fire each on wood, stone and iron
        return {stand(0.0f, {46.0f, 2.45f, 19.0f}, 0.0f, 10.0f),
                aimAt(0.2f, {46.0f, 2.6f, 22.0f}),
                keyStep(0.3f, T::Tap, Key::I),                                           // fire
                keyStep(0.6f, T::Tap, Key::F),
                stand(1.2f, {48.5f, 2.45f, 19.0f}, 0.0f, 10.0f), aimAt(1.3f, {48.5f, 2.6f, 22.0f}), keyStep(1.6f, T::Tap, Key::F),
                stand(2.2f, {51.0f, 2.45f, 19.0f}, 0.0f, 10.0f), aimAt(2.3f, {51.0f, 2.55f, 22.0f}), keyStep(2.6f, T::Tap, Key::F),
                stand(3.4f, {48.5f, 2.45f, 17.2f}, 0.0f, 9.0f),                          // back, to see the three
                finish(12.0f)};                                                          // the magic ended five seconds ago
    }
    if (name == "elements-d") { // one gust on four masses
        return {stand(0.0f, {42.0f, 2.45f, 37.6f}, 90.0f, 15.0f),
                aimAt(0.2f, {46.0f, 2.65f, 37.6f}),
                keyStep(0.3f, T::Tap, Key::I), keyStep(0.5f, T::Tap, Key::I), keyStep(0.7f, T::Tap, Key::I), keyStep(0.9f, T::Tap, Key::I),
                keyStep(1.1f, T::Tap, Key::I),                                           // wind
                keyStep(1.4f, T::Tap, Key::F),
                finish(5.0f)};
    }
    if (name == "elements-e") { // everything at once on the mineral pool and the two targets in it
        const Vec3 between{46.1f, 2.41f, 32.5f};
        return {stand(0.0f, {42.6f, 2.45f, 32.0f}, 90.0f, 12.0f),
                aimAt(0.2f, between),
                keyStep(0.3f, T::Tap, Key::I), keyStep(0.6f, T::Tap, Key::F),            // fire
                keyStep(0.9f, T::Tap, Key::I), keyStep(1.2f, T::Tap, Key::F),            // frost
                keyStep(1.5f, T::Tap, Key::I), keyStep(1.8f, T::Tap, Key::F),            // lightning
                keyStep(2.1f, T::Tap, Key::I), keyStep(2.4f, T::Tap, Key::F),            // water
                keyStep(2.7f, T::Tap, Key::I), keyStep(3.0f, T::Tap, Key::F),            // wind
                keyStep(3.2f, T::Tap, Key::F8),                                          // bench: mana back
                keyStep(3.4f, T::Tap, Key::I), keyStep(3.6f, T::Tap, Key::I), keyStep(3.8f, T::Tap, Key::I), // fire, frost, lightning
                keyStep(4.1f, T::Tap, Key::F), keyStep(4.6f, T::Tap, Key::F),            // two more pulses
                finish(5.0f)};
    }
    if (name == "elements-reflect") { // the emitters fire bolts of fire; the reflecting sword sends one back
        return {stand(0.0f, inTheLane, 185.7f, 0.0f),
                keyStep(0.1f, T::Tap, Key::K),                                           // emitters: fire
                keyStep(0.3f, T::Tap, Key::X), keyStep(0.6f, T::Tap, Key::X),            // reflecting sword
                buttonStep(0.8f, T::ButtonDown, MouseButton::Right),                     // guard
                finish(5.5f)};                                                           // the emitter in the blaze of its own bolt
    }
    if (name == "elements-nullify") { // a crate set alight; the nullifying blade through the zone; the fire is the crate's own
        return {stand(0.0f, {46.0f, 2.45f, 19.8f}, 0.0f, 12.0f),
                aimAt(0.2f, {46.0f, 2.6f, 22.0f}),
                keyStep(0.3f, T::Tap, Key::I), keyStep(0.6f, T::Tap, Key::F),            // fire on the wooden crate
                keyStep(0.9f, T::Tap, Key::X),                                           // nullifying sword
                keyStep(1.2f, T::KeyDown, Key::W), keyStep(1.42f, T::KeyUp, Key::W),     // a step towards the blaze
                aimAt(2.9f, {46.0f, 2.9f, 21.8f}),
                buttonStep(3.0f, T::Click, MouseButton::Left),                           // the blade through the heart of the zone
                buttonStep(3.5f, T::Click, MouseButton::Left),
                finish(8.0f)};                                                           // no zone; the crate burns on
    }
    // ---- v0.6.3: Organic Progression, the seven experiments -------------------------
    // U goes to the four stations east of the circle, J uses the one under the
    // crosshair, O is the next profile of the bench, comma and period save
    // and load the progression. Tab goes round what is known.
    const Vec3 atTheBench{57.6f, 2.45f, 0.0f};
    const Vec3 knowledgeStone{61.0f, 3.2f, -3.0f};
    const Vec3 trainingStone{61.0f, 3.2f, -1.0f};
    const Vec3 capacityStone{61.0f, 3.2f, 1.0f};
    const Vec3 uniqueStone{61.0f, 3.2f, 3.0f};
    const Vec3 crateWall{43.6f, 2.4f, -4.6f};
    const Vec3 inTheElementsYard{41.0f, 2.45f, 29.0f};
    const Vec3 livingTarget{48.5f, 3.3f, 27.9f};
    if (name == "progress-a") { // meaningful practice: the 318 kg barrel held up, again and again, until telekinesis goes up
        std::vector<DemoStep> steps{stand(0.0f, {52.7f, 2.45f, -2.0f}, 270.0f, 10.0f)};
        for (int hold = 0; hold < 6; ++hold) {
            const f32 t = 0.4f + 13.0f * static_cast<f32>(hold);
            steps.push_back(aimAt(t, {49.9f, 2.9f, -2.0f}));
            steps.push_back(keyStep(t + 0.3f, T::Tap, Key::F));       // take it
            steps.push_back(look(t + 0.8f, 270.0f, -8.0f));           // raise it
            steps.push_back(keyStep(t + 11.3f, T::Tap, Key::F));      // let go
            steps.push_back(keyStep(t + 11.9f, T::Tap, Key::Num0));   // the barrel back, the player rested
        }
        steps.push_back(aimAt(78.6f, {49.9f, 2.9f, -2.0f}));
        steps.push_back(keyStep(78.9f, T::Tap, Key::F));              // the same hold, after the practice
        steps.push_back(look(79.4f, 270.0f, -8.0f));
        steps.push_back(finish(83.0f));
        return steps;
    }
    if (name == "progress-b") { // twelve casts of fire on bare rock, then three on a living target
        std::vector<DemoStep> steps{stand(0.0f, {36.0f, 2.45f, 0.0f}, 90.0f, 20.0f), aimAt(0.2f, {38.2f, 2.41f, 0.6f}),
                                    keyStep(0.3f, T::Tap, Key::I)}; // fire
        for (int i = 0; i < 12; ++i) {
            const f32 t = 0.7f + 0.8f * static_cast<f32>(i);
            steps.push_back(keyStep(t, T::Tap, Key::F));
            steps.push_back(keyStep(t + 0.4f, T::Tap, Key::F8)); // bench: mana back
        }
        steps.push_back(stand(11.0f, inTheElementsYard, 90.0f, 4.0f));
        steps.push_back(aimAt(11.2f, livingTarget));
        for (int i = 0; i < 3; ++i) {
            steps.push_back(keyStep(11.6f + 1.5f * static_cast<f32>(i), T::Tap, Key::F));
        }
        steps.push_back(finish(17.0f));
        return steps;
    }
    if (name == "progress-c") { // a technique learned; refused for want of control, then of capacity; then cast
        std::vector<DemoStep> steps{stand(0.0f, atTheBench, 90.0f, 2.0f), aimAt(0.3f, knowledgeStone),
                                    keyStep(0.6f, T::Tap, Key::J)}; // the lesson of the singularity
        f32 t = 1.2f;
        for (int i = 0; i < 9; ++i, t += 0.25f) {
            steps.push_back(keyStep(t, T::Tap, Key::Tab)); // round to the singularity
        }
        steps.push_back(stand(t, byTheCrates, 100.0f, 18.0f));
        steps.push_back(aimAt(t + 0.3f, crateWall));
        steps.push_back(keyStep(t + 0.6f, T::Tap, Key::F)); // refused: no control of gravity yet
        t += 1.4f;
        steps.push_back(keyStep(t, T::Tap, Key::Tab)); // telekinesis
        steps.push_back(keyStep(t + 0.25f, T::Tap, Key::Tab)); // gravity field
        for (int i = 0; i < 3; ++i) {
            steps.push_back(keyStep(t + 0.5f + 0.25f * static_cast<f32>(i), T::Tap, Key::Z)); // inverted
        }
        t += 1.5f;
        for (int i = 0; i < 7; ++i, t += 4.4f) { // practice: fields under the wall of crates
            steps.push_back(keyStep(t, T::Tap, Key::Num0));
            steps.push_back(keyStep(t + 0.4f, T::Tap, Key::F));
        }
        steps.push_back(keyStep(t, T::Tap, Key::Num0));
        for (int i = 0; i < 8; ++i) {
            steps.push_back(keyStep(t + 0.4f + 0.25f * static_cast<f32>(i), T::Tap, Key::Tab)); // round to the singularity again
        }
        steps.push_back(keyStep(t + 2.8f, T::Tap, Key::F)); // refused: more than the reserve holds
        t += 3.8f;
        steps.push_back(stand(t, atTheBench, 90.0f, 2.0f));
        steps.push_back(aimAt(t + 0.3f, capacityStone));
        for (int i = 0; i < 3; ++i) {
            steps.push_back(keyStep(t + 0.6f + 0.5f * static_cast<f32>(i), T::Tap, Key::J)); // three parcels of capacity
        }
        steps.push_back(keyStep(t + 2.3f, T::Tap, Key::F8)); // rested
        steps.push_back(stand(t + 2.8f, byTheCrates, 100.0f, 18.0f));
        steps.push_back(aimAt(t + 3.1f, crateWall));
        steps.push_back(keyStep(t + 3.5f, T::Tap, Key::F)); // cast
        steps.push_back(finish(t + 4.7f));               // the crates pulled into the air
        return steps;
    }
    if (name == "progress-d") { // capacity and training that stay, with a temporary effect on top
        std::vector<DemoStep> steps{stand(0.0f, atTheBench, 90.0f, 2.0f), aimAt(0.3f, capacityStone),
                                    keyStep(0.5f, T::Tap, Key::F9)}; // bench: the reserve emptied
        for (int i = 0; i < 4; ++i) {
            steps.push_back(keyStep(0.9f + 0.4f * static_cast<f32>(i), T::Tap, Key::J)); // three parcels, and a fourth that is not there
        }
        steps.push_back(aimAt(2.8f, trainingStone));
        steps.push_back(keyStep(3.1f, T::Tap, Key::J)); // refused: no practice yet
        steps.push_back(stand(4.0f, inTheElementsYard, 90.0f, 4.0f));
        steps.push_back(aimAt(4.2f, livingTarget));
        steps.push_back(keyStep(4.3f, T::Tap, Key::I)); // fire
        for (int i = 0; i < 8; ++i) {                   // practice that hurts a target
            const f32 t = 4.7f + 1.3f * static_cast<f32>(i);
            steps.push_back(keyStep(t, T::Tap, Key::F8));
            steps.push_back(keyStep(t + 0.3f, T::Tap, Key::F));
        }
        steps.push_back(stand(16.0f, atTheBench, 90.0f, 2.0f));
        steps.push_back(aimAt(16.3f, trainingStone));
        steps.push_back(keyStep(16.6f, T::Tap, Key::J)); // granted
        steps.push_back(keyStep(17.2f, T::Tap, Key::M)); // a temporary effect on top: Strength +8 for 20 s
        steps.push_back(finish(18.0f));
        return steps;
    }
    if (name == "progress-e") { // a unique capability: once, not twice, not after the scene is reloaded
        return {stand(0.0f, atTheBench, 90.0f, 2.0f), aimAt(0.3f, uniqueStone),
                keyStep(0.6f, T::Tap, Key::J),                                           // acquired
                keyStep(1.2f, T::Tap, Key::J), keyStep(1.8f, T::Tap, Key::J),            // nothing more
                keyStep(2.4f, T::Tap, Key::F5),                                          // the scene reloaded: another stone, the same source
                keyStep(3.0f, T::Tap, Key::U), aimAt(3.4f, uniqueStone),
                keyStep(3.8f, T::Tap, Key::J),                                           // still nothing more
                finish(4.6f)};
    }
    if (name == "progress-f") { // the same bolt of fire, by the bench character and by the experienced one
        return {stand(0.0f, inTheElementsYard, 90.0f, -30.0f),                           // into the sky
                keyStep(0.3f, T::Tap, Key::I), keyStep(0.7f, T::Tap, Key::F),            // 14 mana, intensity 1.00
                keyStep(1.5f, T::Tap, Key::O), keyStep(1.9f, T::Tap, Key::O),            // the experienced profile (by way of the novice, who knows no fire)
                keyStep(2.3f, T::Tap, Key::I),                                           // fire again
                keyStep(2.8f, T::Tap, Key::F),                                           // 12.3 mana, intensity 1.16
                finish(3.2f)};
    }
    if (name == "progress-g") { // saved, changed, restored
        return {stand(0.0f, atTheBench, 90.0f, 2.0f),
                keyStep(0.3f, T::Tap, Key::O), keyStep(0.6f, T::Tap, Key::O),            // the experienced profile
                aimAt(0.9f, uniqueStone), keyStep(1.2f, T::Tap, Key::J),                 // with the unique capability
                keyStep(1.8f, T::Tap, Key::Comma),                                       // saved
                keyStep(2.4f, T::Tap, Key::O),                                           // changed: the bench character
                keyStep(3.0f, T::Tap, Key::Period),                                      // restored
                finish(3.6f)};
    }
    return {};
}

} // namespace

VillageApp::VillageApp(const VillageOptions& options)
    : Application(ApplicationConfig{
          .title     = std::format("AGI v{} - Nordic Living Village", kEngineVersion),
          .width     = options.width,
          .height    = options.height,
          .vsync     = options.vsync,
          .resizable = true}),
      m_options(options) {}

std::filesystem::path VillageApp::locateVillageAssetsDir() const {
    const std::filesystem::path candidates[] = {
        std::filesystem::current_path() / "assets" / "village",
        std::filesystem::current_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path().parent_path() / "assets" / "village",
    };
    for (const std::filesystem::path& dir : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "polyhaven", ec) || std::filesystem::exists(dir / "kenney", ec)) {
            return std::filesystem::weakly_canonical(dir, ec);
        }
    }
    return std::filesystem::current_path() / "assets" / "village";
}

void VillageApp::setupInput() {
    m_input = InputMap{ActionCount, AxisCount};
    auto key   = [this](Action a, Key k) { m_input.bindAction(a, ButtonBinding::key(k)); };
    auto pad   = [this](Action a, GamepadButton b) { m_input.bindAction(a, ButtonBinding::pad(b)); };
    auto mouse = [this](Action a, MouseButton b) { m_input.bindAction(a, ButtonBinding::mouse(b)); };

    m_input.bindAxis(MoveX, AxisBinding::keys(Key::A, Key::D));
    m_input.bindAxis(MoveX, AxisBinding::padAxis(GamepadAxis::LeftX));
    m_input.bindAxis(MoveY, AxisBinding::keys(Key::S, Key::W));
    m_input.bindAxis(MoveY, AxisBinding::padAxis(GamepadAxis::LeftY));
    m_input.bindAxis(LookX, AxisBinding::mouseX());
    m_input.bindAxis(LookY, AxisBinding::mouseY());
    m_input.bindAxis(PadLookX, AxisBinding::padAxis(GamepadAxis::RightX));
    m_input.bindAxis(PadLookY, AxisBinding::padAxis(GamepadAxis::RightY));
    m_input.bindAxis(Zoom, AxisBinding::mouseWheel());

    key(Jump, Key::Space);            pad(Jump, GamepadButton::A);
    key(Sprint, Key::Shift);          pad(SprintToggle, GamepadButton::LeftThumb);
    key(CrouchHold, Key::Control);
    key(CrouchToggle, Key::C);        pad(CrouchToggle, GamepadButton::B);
    key(ToggleView, Key::V);          pad(ToggleView, GamepadButton::Y);
    key(SwapShoulder, Key::Q);        pad(SwapShoulder, GamepadButton::RightThumb);
    key(Dodge, Key::Alt);             // v0.6.7D: under the thumb, beside the jump (the window keeps Alt from the system menu)

    // v0.6: the mouse buttons are the sword. Pushing stays on E (and throws a
    // body held by telekinesis), spawning a barrel on 1.
    key(Push, Key::E);                pad(Push, GamepadButton::X);
    key(SpawnBarrel, Key::Num1);      pad(SpawnBarrel, GamepadButton::LeftShoulder);
    key(SpawnCrate, Key::Num2);       pad(SpawnCrate, GamepadButton::RightShoulder);
    key(SpawnStool, Key::Num3);

    key(TeleportGate, Key::Num6);
    key(TeleportSquare, Key::Num7);
    key(TeleportLonghouse, Key::Num8);
    key(TeleportArcane, Key::Num9);

    key(Respawn, Key::R);             pad(Respawn, GamepadButton::Start);
    key(ReloadScene, Key::Backspace); key(ReloadScene, Key::F5); pad(ReloadScene, GamepadButton::Back);

    key(ToggleOverlay, Key::F1);      pad(ToggleOverlay, GamepadButton::DpadUp);
    key(ToggleCulling, Key::F2);      pad(ToggleCulling, GamepadButton::DpadDown);
    key(CycleGravity, Key::G);        pad(CycleGravity, GamepadButton::DpadLeft);
    key(Launch, Key::L);              pad(Launch, GamepadButton::DpadRight); // F casts since v0.6
    key(SlowMotion, Key::T);
    key(Pause, Key::P);
    key(FovUp, Key::PageUp);
    key(FovDown, Key::PageDown);
    key(SensitivityUp, Key::Equals);
    key(SensitivityDown, Key::Minus);
    key(InvertY, Key::Y);
    key(ToggleBob, Key::B);
    key(ToggleColliders, Key::F3);
    key(CycleFrameCap, Key::F6);
    key(ToggleVsync, Key::F4);
    key(Release, Key::Escape);

    // v0.6 Arcana and sword combat. The pad has the two triggers only: the
    // rest of this set is keyboard and mouse for now.
    mouse(LightAttack, MouseButton::Left);
    m_input.bindAction(LightAttack, ButtonBinding::padAxis(GamepadAxis::RightTrigger));
    mouse(HeavyAttack, MouseButton::Middle);  key(HeavyAttack, Key::Num4);
    mouse(Guard, MouseButton::Right);
    m_input.bindAction(Guard, ButtonBinding::padAxis(GamepadAxis::LeftTrigger));
    key(CastArcana, Key::F);
    key(EndArcana, Key::H);
    key(NextAbility, Key::Tab);
    key(NextVariant, Key::Z);
    key(NextSword, Key::X);
    key(ResetArcana, Key::Num0);
    // v0.6.1 test bench of the RPG core: function keys and two letters nothing else uses.
    key(BenchHeal, Key::F7);
    key(BenchRestore, Key::F8);
    key(BenchDrain, Key::F9);
    key(BenchBuild, Key::N);
    key(BenchEffect, Key::M);
    // v0.6.2 Elements: 5 was the one digit left, I and K two letters nothing used.
    key(TeleportElements, Key::Num5);
    key(NextElement, Key::I);
    key(BenchEmitter, Key::K);
    // v0.6.3 Organic Progression: J, O and U were the letters left, and the
    // two keys of < and > make a pair for saving and loading.
    key(UseStation, Key::J);
    key(TeleportProgress, Key::U);
    key(BenchProfile, Key::O);
    key(SaveProgress, Key::Comma);
    key(LoadProgress, Key::Period);
    m_input.bindAxis(RotateYaw, AxisBinding::keys(Key::Left, Key::Right));
    m_input.bindAxis(RotatePitch, AxisBinding::keys(Key::Down, Key::Up));
    // Historical demos explicitly retain their original physical bindings.
    if (m_options.arcanaDemo.empty()) {
        for (Action a : {SpawnBarrel,SpawnCrate,SpawnStool,TeleportGate,TeleportSquare,TeleportLonghouse,TeleportArcane,
                         Respawn,ReloadScene,CycleGravity,Launch,SlowMotion,Pause,Release,NextAbility,NextVariant,NextSword,
                         ResetArcana,BenchHeal,BenchRestore,BenchDrain,BenchBuild,BenchEffect,TeleportElements,NextElement,
                         BenchEmitter,TeleportProgress,BenchProfile,SaveProgress,LoadProgress,SwapShoulder}) m_input.clearAction(a);
        m_input.clearAction(EndArcana); key(EndArcana,Key::R);
        m_input.clearAction(HeavyAttack); mouse(HeavyAttack,MouseButton::Middle);
        m_input.clearAction(UseStation); key(UseStation,Key::E); pad(UseStation,GamepadButton::X);
        m_input.clearAction(Push);
        pad(CastArcana,GamepadButton::RightShoulder);
        // v0.6.7B: the player's own gravity. Four letters the normal game left free.
        key(GravityAim,Key::G); key(GravityRelease,Key::H); key(GravityStrength,Key::N); key(GravitySurface,Key::J);
        for (Action a : {ToggleOverlay,ToggleCulling,ToggleColliders}) m_input.clearAction(a);
        key(ToggleOverlay,Key::F1); key(ToggleCulling,Key::F2); key(ToggleColliders,Key::F3);
        // The Northern Valley: the bench gravity keys, the diagnostics and the reload are the
        // laboratory's (--lab), not the game's.
        if (!m_options.lab) {
            for (Action a : {GravityAim,GravityRelease,GravityStrength,GravitySurface,ToggleOverlay,ToggleCulling,ToggleColliders,ReloadScene})
                m_input.clearAction(a);
        }
    }
}

void VillageApp::setupPlayerVisuals() {
    m_bodyEntity = m_scene.createEntity("player-body");
    if (Entity* e = m_scene.get(m_bodyEntity)) {
        e->mesh                      = m_capsuleMesh;
        e->material.baseColor        = kColorBody;
        e->material.specularStrength = 0.22f;
        e->visible                   = false;
    }
    m_reticleEntity = m_scene.createEntity("reticle");
    if (Entity* e = m_scene.get(m_reticleEntity)) {
        e->mesh                      = m_cubeMesh;
        e->material.baseColor        = {1.0f, 1.0f, 1.0f, 1.0f};
        e->material.specularStrength = 0.0f;
        e->castsShadow               = false;
        e->visible                   = false;
    }
    m_visorEntity = m_scene.createEntity("player-visor");
    if (Entity* e = m_scene.get(m_visorEntity)) {
        e->mesh                      = m_cubeMesh;
        e->material.baseColor        = kColorVisor;
        e->material.specularStrength = 0.5f;
        e->castsShadow               = false;
        e->visible                   = false;
    }
}

namespace {
// The steps of loadingScreen, in the order onInit and reloadVillageScene run them.
constexpr std::array<std::string_view, 7> kLoadingSteps{
    "Lendo o cenário",
    "Lendo modelos e decodificando texturas",
    "Enviando malhas e texturas à GPU",
    "Terreno e colisores do chão",
    "Objetos do mundo e seus corpos",
    "Bancadas, regras do jogo e conversas",
    "Som ambiente",
};
} // namespace

void VillageApp::loadingScreen(u32 step) {
    if (!m_loadingActive) {
        return;
    }
    (void)pumpWindowMessages(); // a close asked for now is seen by the main loop right after the load
    const auto now     = std::chrono::steady_clock::now();
    const bool changed = step != m_loadingStep;
    m_loadingStep      = std::min<u32>(step, static_cast<u32>(kLoadingSteps.size()) - 1u);
    // A new step is shown at once; while one step runs, a few times a second is enough.
    if ((!changed && now - m_loadingDrawn < std::chrono::milliseconds(100)) || window().isMinimized() ||
        window().shouldClose() || device().width() == 0u || device().height() == 0u) {
        return;
    }
    m_loadingDrawn = now;
    const f32 w     = static_cast<f32>(device().width());
    const f32 h     = static_cast<f32>(device().height());
    const f32 scale = std::min(w / 1280.f, h / 720.f);
    m_uiCanvas.begin(w, h, scale);
    const f32 cw = m_uiCanvas.width();
    const f32 ch = m_uiCanvas.height();
    const math::Vec4 title{0.92f, 0.90f, 0.84f, 1.0f};
    const math::Vec4 done{0.55f, 0.62f, 0.55f, 1.0f};
    const math::Vec4 current{0.98f, 0.93f, 0.78f, 1.0f};
    const math::Vec4 waiting{0.40f, 0.42f, 0.45f, 1.0f};
    const f32 x = cw * 0.5f - 230.0f;
    f32 y       = ch * 0.5f - 150.0f;
    m_uiCanvas.text(x, y, m_options.lab ? "Laboratório" : "The Northern Valley", 34.0f, title);
    y += 64.0f;
    for (u32 i = 0; i < kLoadingSteps.size(); ++i) {
        const bool isDone = i < m_loadingStep;
        const bool isNow  = i == m_loadingStep;
        m_uiCanvas.text(x, y, isDone ? "feito" : isNow ? "agora" : "", 16.0f, isDone ? done : current);
        m_uiCanvas.text(x + 70.0f, y, kLoadingSteps[i], 18.0f, isDone ? done : isNow ? current : waiting);
        y += 28.0f;
    }
    const f64 seconds = std::chrono::duration<f64>(now - m_loadingStart).count();
    m_uiCanvas.text(x, y + 18.0f, std::format("{:.1f} s", seconds), 16.0f, waiting);
    if (!device().beginFrame({0.035f, 0.040f, 0.050f, 1.0f})) {
        return;
    }
    (void)m_uiRenderer.render(device(), m_uiCanvas);
    (void)device().endFrame();
}

bool VillageApp::onInit() {
    m_cubeMesh    = Primitives::createCube(device(), 1.0f);
    m_capsuleMesh = Primitives::createCapsule(device(), 0.35f, 0.55f);
    m_sphereMesh  = Primitives::createSphere(device(), 0.5f);
    if (!m_cubeMesh || !m_capsuleMesh || !m_sphereMesh) {
        AGI_LOG_ERROR("Failed to create player primitive meshes.");
        return false;
    }

    m_assetsDir = locateVillageAssetsDir();
    std::string err;
    if (!ensureVillageAssetsOnDisk(m_assetsDir, &err)) {
        AGI_LOG_ERROR("Village asset preparation failed: {}", err);
        return false;
    }
    StartupTrace::mark("village: player primitives uploaded");

    m_sceneFilePath = !m_options.scenePath.empty() ? m_options.scenePath
        : m_options.lab ? (m_assetsDir / "nordic_village.scene")
                        : (m_assetsDir.parent_path() / "valley" / "northern_valley.scene");
    m_playerUi.setGameMode(!m_options.lab);
    if (!m_options.lab) {
        m_status.clear(); // the game opens on the world, not on a list of keys
        // A traveller walks with the sword at the belt, not in the fist: X draws it (the steel
        // sword is still the first of the weapons menu). The scene's bind reads the hand again.
        (void)m_arcanaGame.inventory().unequip(sandbox::kPlayerHolder, inventory::EquipSlot::MainHand);
    }

    m_physics.config().fixedDeltaTime = kFixedDt;
    renderer().setFrustumCullingEnabled(true);
    m_collisionView.initialize(m_cubeMesh);
    m_collisionView.setEnabled(m_options.collisionDebug);
    m_arcanaVisuals.initialize(m_cubeMesh);
    {   // First Playable: the sword as a model of its own dimensions (boxes if it is missing).
        std::string swordError;
        auto sword = m_assetCache.loadModel(device(), m_assetsDir / "art" / "sword.gltf", &swordError);
        if (!sword) AGI_LOG_WARN("Modelo da espada indisponível ({}): desenhada em caixas.", swordError);
        m_arcanaVisuals.setSwordModel(std::move(sword));
    }
    setupInput();
    // An item the player drops gets the model its definition names, by the scene's own path.
    m_arcanaGame.setItemSpawner([this](const sandbox::ItemDrop& drop) { return spawnDroppedItem(drop); });
    // A scripted run is its own keyboard and mouse.
    window().setDeviceInputEnabled(m_options.smokeFrames == 0u);
    // The keys the HUD names are the ones bound: the historical demos keep
    // theirs, so there the HUD names none.
    m_playerUi.setKeyHints(m_options.arcanaDemo.empty());
    if (!m_options.arcanaDemo.empty()) {
        m_status = "roteiro --arcana-demo: bindings históricos da v0.6.3 (Tab, Z, I, J, dígitos)";
    }
    if (!m_uiRenderer.initialize(device(),m_uiCanvas)) return false;
    StartupTrace::mark("village: sword model, input and UI renderer ready");
    if (!m_options.uiCheck && m_options.smokeFrames==0) (void)m_playerUi.load(m_options.uiConfigPath);
    if (m_options.uiScale != 1.f) m_playerUi.setScale(m_options.uiScale);
    m_character = std::make_unique<CharacterController>(m_physics);
    if (m_options.thirdPerson) {
        m_camera.setView(CameraView::ThirdPerson);
    }

    // The world is loaded with the window answering and its steps on screen; the cache's
    // worker threads decode while this thread keeps the window alive.
    m_loadingActive = true;
    m_loadingStart  = std::chrono::steady_clock::now();
    m_assetCache.setBackgroundWait([this] { loadingScreen(m_loadingStep); });
    const bool loaded = reloadVillageScene(true);
    m_assetCache.setBackgroundWait({});
    m_loadingActive = false;
    if (!loaded) {
        return false;
    }
    if (m_options.reloadChecks > 0u && !checkReloads(m_options.reloadChecks)) {
        return false;
    }

    if (!m_options.scriptPath.empty()) {
        std::string scriptError;
        if (!m_probe.load(m_options.scriptPath, &scriptError)) {
            AGI_LOG_ERROR("{}", scriptError);
            return false;
        }
        if (m_probe.hasPose()) {
            m_options.hasPose          = true;
            m_options.posePosition     = m_probe.posePosition();
            m_options.poseYawDegrees   = m_probe.poseYaw();
            m_options.posePitchDegrees = m_probe.posePitch();
        }
    }
    if (m_options.hasPose) {
        respawnAt(m_options.posePosition, m_options.poseYawDegrees, m_options.posePitchDegrees, true);
        // A still for a capture. With a person at the keyboard, or a capture
        // that plays a script, the pose is only where the game starts.
        m_paused = m_options.smokeFrames > 0u && !uiCaptureScripted() && !m_probe.active();
    }

    if (m_options.smokeFrames == 0u) {
        if (!m_overlay.create(window().nativeHandle(), 1180, 290)) {
            AGI_LOG_WARN("Overlay unavailable; metrics go to the window title only.");
        }
        resizeOverlay();
        window().setCursorCaptured(true);
    }


    m_overlay.setVisible(false);
    if (!m_options.uiPage.empty()) {
        if (m_options.uiPage=="magic") m_playerUi.open(sandbox::UiPage::Magic);
        if (m_options.uiPage=="gravity") { m_playerUi.open(sandbox::UiPage::Magic); m_playerUi.setCategory(2); }
        if (m_options.uiPage=="favorites") {
            for (usize i : {usize{0},usize{4},usize{10}}) m_playerUi.toggleFavorite(sandbox::magicOptions()[i].id);
            m_playerUi.assign(0,sandbox::magicOptions()[4].id); m_playerUi.open(sandbox::UiPage::Favorites);
        }
        if (m_options.uiPage=="equipment" || m_options.uiPage=="absorber") m_playerUi.open(sandbox::UiPage::Equipment);
        if (m_options.uiPage=="lab") m_playerUi.open(sandbox::UiPage::Laboratory);
        // First Playable: dialogue-<person>[-pocao][-N...]: a conversation opened by the real
        // UI and answered N (1-based) in order; "pocao" puts a healing potion in the bag first.
        if (m_options.uiPage.rfind("dialogue-",0)==0) {
            std::string_view rest=std::string_view{m_options.uiPage}.substr(9);
            std::vector<std::string_view> parts;
            while (!rest.empty()) { const usize dash=rest.find('-'); parts.push_back(rest.substr(0,dash)); rest=dash==std::string_view::npos?std::string_view{}:rest.substr(dash+1); }
            const sandbox::DialogueSpeaker* speaker=parts.empty()?nullptr:m_arcanaGame.dialogue().book().find(parts[0]);
            for (usize i=1;i<parts.size();++i) if (parts[i]=="pocao") (void)m_arcanaGame.inventory().add(sandbox::kPlayerHolder, sandbox::item::HealthPotion);
            if (speaker!=nullptr && m_playerUi.openDialogue(m_arcanaGame,speaker->id)) {
                for (usize i=1;i<parts.size();++i) {
                    u32 n=0; std::from_chars(parts[i].data(),parts[i].data()+parts[i].size(),n);
                    if (n>0) (void)m_arcanaGame.chooseDialogue(n-1);
                }
                if (!m_arcanaGame.dialogue().session().isOpen()) (void)m_playerUi.openDialogue(m_arcanaGame,speaker->id);
            }
            AGI_LOG_INFO("VILLAGE DIALOGUE: {} open={} line='{}'", parts.empty()?std::string_view{}:parts[0],
                         m_arcanaGame.dialogue().session().isOpen(), m_arcanaGame.dialogue().session().line().substr(0,80));
        }
        if (m_options.uiPage=="pause") m_playerUi.open(sandbox::UiPage::Pause);
        if (m_options.uiPage=="inventory" || m_options.uiPage=="armor" || m_options.uiPage=="legacy") {
            // The bench kit in the bag, some of it on, and for the object with a history a few things found out.
            m_arcanaGame.giveBenchKit();
            for (const inventory::DefId def : {sandbox::item::IronHelm, sandbox::item::IronCuirass, sandbox::item::LeatherBoots}) {
                if (const inventory::CarriedItem* carried = m_arcanaGame.inventory().firstOf(sandbox::kPlayerHolder, def)) {
                    (void)m_arcanaGame.activateItem(carried->id);
                }
            }
            m_playerUi.open(sandbox::UiPage::Inventory);
            if (m_options.uiPage=="armor") m_playerUi.setItemCategory(2);
            if (m_options.uiPage=="legacy") {
                for (int i = 0; i < 5; ++i) (void)m_arcanaGame.studyLegacy();
                m_playerUi.setItemCategory(1);
                m_playerUi.setFocus(7); // the old sword: the eighth weapon carried
            }
        }
    }
    const AssetCacheStats& cs = m_assetCache.stats();
    AGI_LOG_INFO("=== AGI v{} — Nordic Living Village ===", kEngineVersion);
    AGI_LOG_INFO("  Scene file: {}", m_sceneFilePath.string());
    AGI_LOG_INFO("  Loaded {} unique glTF/GLB models ({} GPU meshes, {} GPU textures) across {} instances ({} entities, {} physics bodies)",
                 cs.gpuModelsLoaded, cs.uniqueMeshesUploaded, cs.uniqueTexturesUploaded,
                 cs.instancesSpawned, m_scene.entityCount(), m_physics.bodyCount());
    AGI_LOG_INFO("  Controls: WASD move | Mouse look | Space jump | Shift sprint | Ctrl/C crouch | V 1st/3rd person | Esc pause");
    AGI_LOG_INFO("  Sword: LMB light attack | MMB heavy attack | RMB guard | X weapons and artefacts (steel, nullifier, reflector, absorber)");
    AGI_LOG_INFO("  Arcana: M magic menu | Q favourites | 1-8 shortcuts | F cast | R end | wheel/arrows/E distance, turn, throw the held body");
    AGI_LOG_INFO("  Laboratory (F10): places, stations, resources, reset, profiles, attributes, effects, emitters, reload, save/load, props, camera, render");
    AGI_LOG_INFO("  Elements: fire, frost, lightning, water and wind are entries of the magic menu");
    AGI_LOG_INFO("  Elements yard: {} puddles and sheets of ice, {} bodies bound as matter, substances by material (wood, stone, metal, ice, flesh)",
                 m_arcanaGame.elements().patches().size(), m_arcanaGame.elements().objects().size());
    AGI_LOG_INFO("  Progression: E uses the station under the crosshair; places, profiles, save and load are in the laboratory");
    AGI_LOG_INFO("  Progression bench: {} stations east of the Runestone Circle; {} skills, {} things to know, {} sources defined",
                 m_arcanaGame.stations().size(), m_arcanaGame.progression().catalog().skills().size(),
                 m_arcanaGame.progression().catalog().knowledge().size(), m_arcanaGame.progression().catalog().sources().size());
    AGI_LOG_INFO("  Interact: E uses a station, throws the held body, picks up the item under the crosshair, pushes otherwise");
    AGI_LOG_INFO("  Inventory: I everything carried | X weapons | in the menu Enter/E equips, takes off or uses, R drops | {} items lying in the scene",
                 m_arcanaGame.inventory().looseItems().size());
    AGI_LOG_INFO("  Arcana yard: {} targets, {} emitters, {} levitators, {} props around the Runestone Circle",
                 m_arcanaGame.targets().size(), m_arcanaGame.emitters().size(), m_arcanaGame.levitators().size(),
                 m_arcanaGame.propCount());
    AGI_LOG_INFO("  Debug: F1 diagnostics | F3 collision view (colliders, capsule, aimed and blocking collider) | F2 frustum culling | F4 VSync | F6 FPS cap");
    AGI_LOG_INFO("  --arcana-demo keeps the bindings of v0.6.3 (Tab, Z, I, J, digits, F7 to F9) for the scripted scenes: {}",
                 m_options.arcanaDemo.empty() ? "off" : "on");
    if (!m_options.perfCsv.empty()) {
        m_perfFrames.reserve(kPerfCapacity);
        m_perfGpu.reserve(kPerfCapacity+8);
        m_perfMemory.reserve(128);
        const auto diagnostics=device().diagnostics();
        AGI_LOG_INFO("PERF: {} seconds, {}, {}x{}, vsync={}, cap=0, culling={}, profiling={}, debug={}, GBV={}, collector reserved={} bytes",
            m_options.perfSeconds,m_options.perfScenario,device().width(),device().height(),m_options.vsync,
            renderer().isFrustumCullingEnabled(),CpuProfiler::isEnabled(),diagnostics.debugLayer,diagnostics.gpuValidation,
            kPerfCapacity*sizeof(PerfFrame)+(kPerfCapacity+8)*sizeof(GpuFrameProfile)+128*sizeof(PerfMemory));
    }
    m_frameStart = Clock::now();
    return true;
}

void VillageApp::onShutdown() {
    if (!m_options.perfCsv.empty()) perfExport();
    if (m_options.smokeFrames==0 && !m_playerUi.save(m_options.uiConfigPath)) AGI_LOG_WARN("UI preferences could not be saved");
    m_uiRenderer.shutdown(); // before the device: its resources retire by fence
    m_overlay.destroy();
    m_character.reset();
    m_arcanaVisuals.setSwordModel(nullptr); // its meshes go with the cache, before the device
    m_assetCache.clear();
}

void VillageApp::onResize(u32 width, u32 height) {
    if (height > 0) {
        m_scene.camera().setAspectRatio(static_cast<f32>(width) / static_cast<f32>(height));
    }
}

bool VillageApp::reloadVillageScene(bool resetLook) {
    std::string err;
    loadingScreen(0);
    SceneManifest loadedManifest{};
    if (!loadedManifest.loadFromFile(m_sceneFilePath, &err)) {
        AGI_LOG_ERROR("Failed to load scene '{}': {}", m_sceneFilePath.string(), err);
        return false;
    }

    StartupTrace::markOnce("scene: parsed");
    m_manifest = std::move(loadedManifest);
    m_scene.clearEntities();
    m_physics.clear();
    m_dynamicLinks.clear();
    m_bodyInfos.clear();
    m_collisionView.reset(); // its line entities went with the scene
    m_arcanaVisuals.reset(); // and so did the shapes of the effects
    m_previousPoses.clear();
    m_runtimeSpawnCount = 0;

    Camera& cam = m_scene.camera();
    // The valley is seen to its mountains (sky dome at 1500 m).
    cam.setPerspective(m_camera.config().firstPersonFov, window().aspectRatio(), 0.06f, m_options.lab ? 650.0f : 1800.0f);

    const auto onStep = [this](SceneManifest::LoadStep s) { loadingScreen(1u + static_cast<u32>(s)); };
    if (!m_manifest.instantiate(device(), m_scene, m_physics, m_assetCache, m_dynamicLinks, &err, &m_bodyInfos, onStep)) {
        AGI_LOG_ERROR("Failed to instantiate scene '{}': {}", m_sceneFilePath.string(), err);
        return false;
    }
    StartupTrace::markOnce("scene: instantiated (models, uploads, bodies, entities)");
    loadingScreen(5);
    // The benches exist in both modes (nothing of the engine is taken away); in the game's
    // world they stand 2.4 km under the valley, beyond the far plane and out of every path.
    buildCollisionLab(); // v0.6.6: on its own platform, away from everything of the scene
    buildBladeLab();     // v0.6.7A: and the blade bench on another
    buildGravityLab();   // v0.6.7B: and the gravity bench on a third
    StartupTrace::markOnce("scene: benches built");
    m_collisionView.setBodyInfos(m_bodyInfos);

    setupPlayerVisuals();
    m_character = std::make_unique<CharacterController>(m_physics);
    // Nothing magical survives a reload: every manifestation ends, the sword
    // is back at rest, and the yard's fixtures are found again in the new scene.
    // Nor does any state of matter: the world it described was cleared.
    m_arcanaGame.bind(m_bodyInfos, m_manifest.waters());
    StartupTrace::markOnce("scene: game bound to the bodies");
    // First Playable: the conversations are data next to the scene; a reload re-reads them too.
    {
        std::string dialogueError;
        if (!m_arcanaGame.dialogue().load(m_assetsDir, &dialogueError)) AGI_LOG_WARN("Conversas do vilarejo: {}", dialogueError);
        else AGI_LOG_INFO("Conversas do vilarejo: {} pessoas.", m_arcanaGame.dialogue().book().speakers().size());
    }
    StartupTrace::markOnce("scene: dialogue loaded");
    loadingScreen(6);
    m_holdWheel = 0.0f;
    m_simTime   = 0.0f;
    m_skyDome   = m_scene.findHandleByName("sky_dome");
    // The valley's sounds start with its first load (silent in the laboratory, and when there is no device).
    static bool ambienceTried = false;
    if (!m_options.lab && !ambienceTried) {
        ambienceTried = true;
        (void)m_ambience.start(m_sceneFilePath.parent_path() / "sound", m_manifest);
    }
    StartupTrace::markOnce("scene: audio started");
    respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), resetLook);
    return true;
}

// Reloads the scene count times, with props moved and extra ones spawned in
// between, and compares what is left with the first load: a reload must not
// leave a body, an entity or a GPU resource behind, nor create any twice.
bool VillageApp::checkReloads(u32 count) {
    const usize entities = m_scene.entityCount();
    const usize bodies   = m_physics.bodyCount();
    const usize links    = m_dynamicLinks.size();
    const u32 meshes     = m_assetCache.stats().uniqueMeshesUploaded;
    const u32 textures   = m_assetCache.stats().uniqueTexturesUploaded;
    // v0.6.3: progression is the character's, not the scene's. Something is
    // acquired once before the reloads; every reload makes a new combatant,
    // and each must have exactly what the character has, given once.
    progression::ProgressionWorld& progress = m_arcanaGame.progression();
    const progression::AcquireStatus parcel = progress.acquire(sandbox::kPlayerCharacter, sandbox::source::ParcelA).status;
    progress.setPoints(sandbox::kPlayerCharacter, sandbox::skill::Gravity, progress.pointsForLevel(2));
    const f32 manaMax = m_arcanaGame.rpg().resourceMax(m_arcanaGame.player(), rpg::Resource::Mana);
    for (u32 i = 0; i < count; ++i) {
        spawnDynamicArchetypeAtAim("crate");
        spawnDynamicArchetypeAtAim("barrel");
        // v0.6: magic left running when the scene goes away. A field over the
        // yard, an enhancement on the player and whatever the fixtures cast.
        arcana::GravityFieldDesc field{};
        field.center = {42.0f, 3.2f, -2.5f};
        field.scale  = -0.6f;
        m_arcanaGame.arcana().castGravityField(m_arcanaGame.playerCaster(), field);
        m_arcanaGame.arcana().castEnhancement(m_arcanaGame.playerCaster(), arcana::EnhancementDesc{});
        // v0.6.2: matter left out of equilibrium too. A blaze over the wood of
        // the Elements yard, a cold over its puddle, a gust, water on the
        // ground and a pulse: fire, ice (a body of its own), wet and hot things.
        arcana::ElementZoneDesc blaze{};
        blaze.center = {54.4f, 2.8f, 22.0f};
        m_arcanaGame.arcana().castElementZone(m_arcanaGame.playerCaster(), blaze);
        arcana::ElementZoneDesc cold{};
        cold.element = arcana::Element::Frost;
        cold.center  = {46.0f, 2.6f, 32.0f};
        m_arcanaGame.arcana().castElementZone(m_arcanaGame.playerCaster(), cold);
        arcana::WindGustDesc gust{};
        gust.origin    = {42.0f, 2.9f, 37.0f};
        gust.direction = {1.0f, 0.0f, 0.0f};
        m_arcanaGame.arcana().castWindGust(m_arcanaGame.playerCaster(), gust);
        m_arcanaGame.elements().addWater({48.0f, 3.0f, 24.0f}, 1.0f, 6.0f, 0.5f);
        for (int step = 0; step < 600; ++step) {
            tick(kFixedDt);
        }
        const usize castBefore   = m_arcanaGame.arcana().count();
        const u32 activeBefore   = m_arcanaGame.elements().stats().activeObjects;
        const u32 frozenBefore   = m_arcanaGame.elements().stats().frozenPatches;
        if (!reloadVillageScene(false)) {
            return false;
        }
        bool residue = m_arcanaGame.arcana().count() != 0u || castBefore == 0u;
        for (const RigidBody& body : m_physics.bodies()) {
            residue |= body.hasGravityOverride;
        }
        // Matter: something was out of equilibrium before, and nothing is now
        // (no source, no state past the bindings, only the scene's own water,
        // and no slab of ice yet: those are bodies, counted below).
        const elements::ElementWorld& matter = m_arcanaGame.elements();
        residue |= activeBefore == 0u || frozenBefore == 0u;
        residue |= !matter.heatSources().empty() || !matter.winds().empty() || matter.patches().size() != m_manifest.waters().size();
        for (const elements::ElementObject& object : matter.objects()) {
            residue |= object.has(elements::kObjectActive) || object.burning() || object.water > 0.0f || !object.has(elements::kObjectPinned);
        }
        const bool same = !residue &&
                          m_scene.entityCount() == entities && m_physics.bodyCount() == bodies &&
                          m_dynamicLinks.size() == links && m_bodyInfos.size() == bodies &&
                          m_assetCache.stats().uniqueMeshesUploaded == meshes &&
                          m_assetCache.stats().uniqueTexturesUploaded == textures &&
                          m_character->modifiers() == CharacterModifiers{} &&
                          parcel == progression::AcquireStatus::Granted &&
                          progress.sourceUses(sandbox::kPlayerCharacter, sandbox::source::ParcelA) == 1u &&
                          progress.level(sandbox::kPlayerCharacter, sandbox::skill::Gravity) == 2u &&
                          m_arcanaGame.rpg().resourceMax(m_arcanaGame.player(), rpg::Resource::Mana) == manaMax &&
                          m_arcanaGame.stations().size() == sandbox::progressionStations().size();
        if (!same) {
            AGI_LOG_ERROR("VILLAGE RELOAD CHECK FAILED at reload {}: {} entities (expected {}), {} bodies (expected {}), {} links (expected {}), {} GPU meshes (expected {}), {} GPU textures (expected {}), magic left behind: {} ({} manifestations were active before it)",
                          i + 1u, m_scene.entityCount(), entities, m_physics.bodyCount(), bodies, m_dynamicLinks.size(), links,
                          m_assetCache.stats().uniqueMeshesUploaded, meshes, m_assetCache.stats().uniqueTexturesUploaded, textures,
                          residue ? "yes" : "no", castBefore);
            return false;
        }
    }
    AGI_LOG_INFO("VILLAGE RELOAD CHECK OK: {} reloads, each back to {} entities, {} bodies, {} dynamic links, {} GPU meshes, {} GPU textures, no manifestation, gravity override or modifier left",
                 count, entities, bodies, links, meshes, textures);
    AGI_LOG_INFO("VILLAGE RELOAD CHECK progression: the character kept its level and its parcel of capacity across {} new combatants (maximum mana {:.0f}, acquired once)",
                 count, manaMax);
    // The check is a test of the bench, not a way to start ahead: back to the character the session began with.
    m_arcanaGame.setProfile(sandbox::Profile::Bench);
    return true;
}

void VillageApp::resizeOverlay() {
    m_overlay.resize(1180, (m_overlayMode == 1u ? 772 : 444) + (m_collisionView.enabled() ? 66 : 0));
}

void VillageApp::respawnAt(const Vec3& feet, f32 yawDeg, f32 pitchDeg, bool applyLook) {
    // v0.6.7B: the player's own gravity does not travel, and it arrives
    // standing as the world's gravity has it (upright already: nothing is done).
    m_gravityLab.release(*m_character);
    (void)m_arcanaGame.endReorientation(); // v0.6.7C: nor does a reorientation: it is ended as its caster would end it
    const Vec3 worldGravity = m_physics.config().gravity;
    if (worldGravity.lengthSquared() > 1.0e-4f) {
        const Vec3 up  = worldGravity.normalized() * -1.0f;
        const Vec3 now = m_character->up();
        if (up.x != now.x || up.y != now.y || up.z != now.z) {
            m_character->setUpDirection(up);
        }
    }
    m_character->teleport(feet + Vec3{0.0f, 0.02f, 0.0f});
    m_crouchToggled = false;
    m_sprintToggled = false;
    if (applyLook) {
        m_camera.setLook(math::radians(yawDeg), math::radians(pitchDeg));
    }
    m_current  = snapshot();
    m_previous = m_current;
    m_camera.snap();
}

void VillageApp::onUpdate(f32 dt) {
    if (m_probe.active()) dt = m_probe.frameDt(m_frameCounter); // a script chooses its frame times
    m_frameDt = dt;
    if (!m_options.perfCsv.empty()) perfCollect();
    if (m_frameCap > 0u) {
        std::this_thread::sleep_until(m_frameStart + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<f64>(1.0 / static_cast<f64>(m_frameCap))));
    }
    m_frameStart  = Clock::now();
    const auto t0 = Clock::now();

    const std::vector<GpuFrameProfile> gpuFrames = device().takeCompletedGpuProfiles();
    if (!m_options.perfCsv.empty()) {
        if (m_perfGpu.size()+gpuFrames.size()<=m_perfGpu.capacity()) m_perfGpu.insert(m_perfGpu.end(),gpuFrames.begin(),gpuFrames.end());
        else { m_perfFailed=true; window().requestClose(); }
    }
    for (const auto& frame:gpuFrames) if (frame.valid && frame.pass(GpuPassId::UiPass).active) {
        m_uiGpuTotal+=frame.pass(GpuPassId::UiPass).gpuDurationUs; ++m_uiGpuSamples;
    }
    if (!gpuFrames.empty() && gpuFrames.back().valid) {
        m_gpuUs = gpuFrames.back().pass(GpuPassId::TotalFrame).gpuDurationUs;
    }

    const bool smoke = m_options.smokeFrames > 0u;
    if (!m_options.perfCsv.empty()) {
        perfScript(dt);
    } else if (m_options.uiCheck) {
        uiCheckScript();
    } else if (smoke && m_probe.active()) {
        probeScript();
    } else if (smoke && !m_options.arcanaDemo.empty()) {
        arcanaDemoScript();
    } else if (smoke && uiCaptureScripted()) {
        uiCaptureScript();
    } else if (smoke && !m_options.hasPose) {
        smokeScript();
    }

    const GamepadState pad = m_options.uiCheck ? GamepadState{} : m_gamepad.poll(dt, m_deadzones);

    const bool legacy=!m_options.arcanaDemo.empty();
    const bool enabled=(smoke || window().hasFocus()) && !m_checkUnfocused;
    m_uiConsumed=!legacy && m_playerUi.update(input(),pad,dt,m_arcanaGame,enabled);
    if (!enabled && !legacy) { m_playerUi.open(sandbox::UiPage::Pause); m_uiConsumed=true; }
    if (m_uiConsumed) {
        m_gameplayInput=false; m_crouchToggled=m_sprintToggled=false;
        m_holdWheel=0; m_accumulator=0; window().setCursorCaptured(false);
    }
    const bool blocked=m_uiGate.update(input(),pad,m_uiConsumed,m_playerUi.paused());
    // Back in the game the cursor is the camera's again. A capture leaves
    // the person's mouse alone; --ui-check takes it, as the game would.
    if (!blocked && !legacy && (!smoke || m_options.uiCheck) && !window().isCursorCaptured()) window().setCursorCaptured(true);
    m_input.update(input(),pad,dt,enabled&&!blocked);
    if (!blocked) handleFrameActions(dt);
    else if (m_options.lab && input().wasKeyPressed(Key::F1)) {
        m_overlayMode=(m_overlayMode+1u)%3u; m_overlay.setVisible(m_overlayMode!=2u); resizeOverlay();
    }
    handleLaboratory(m_playerUi.takeLabAction());
    if (window().shouldClose()) {
        return;
    }

    // The check runs two ticks a frame whatever the machine; the view, which
    // has a pace of its own since v0.6.7C-R2, is given the same frame.
    if (m_options.uiCheck) dt = 1.f/60.f;
    simulate(dt);

    const f32 alpha = (m_paused || m_playerUi.paused() || m_uiConsumed) ? 1.0f : std::clamp(m_accumulator / kFixedDt, 0.0f, 1.0f);
    m_renderAlpha   = alpha;
    syncAndInterpolateDynamicVisuals(alpha);

    CharacterCameraTarget target{};
    target.feetPosition = m_previous.feet + (m_current.feet - m_previous.feet) * alpha;
    // v0.6.7B: up is interpolated like the position, so a turn of the capsule
    // is as smooth as its motion at any frame rate. Unchanged between two
    // ticks (always, upright) it is the tick's own value, bit for bit.
    const bool upTurned = m_previous.up.x != m_current.up.x || m_previous.up.y != m_current.up.y || m_previous.up.z != m_current.up.z;
    target.up           = upTurned ? (m_previous.up + (m_current.up - m_previous.up) * alpha).normalized() : m_current.up;
    target.velocity     = m_current.ownVelocity;
    target.crouching    = m_current.crouching;
    target.grounded     = m_current.grounded;
    target.sprinting    = m_current.sprinting;
    // v0.6.7D: how far into a dodge, interpolated like the position.
    target.dodging      = m_current.dodging;
    target.dodge        = !m_current.dodging ? 0.0f
                        : m_current.dodge >= m_previous.dodge ? m_previous.dodge + (m_current.dodge - m_previous.dodge) * alpha
                        : m_current.dodge; // a new dodge chained to the last: from its own start
    // v0.6.7C-R1: the capsule as it is, and the near plane as it is drawn, for the view's guard.
    target.height       = m_current.height;
    target.radius       = m_character->radius();
    m_camera.config().nearPlane   = m_scene.camera().nearPlane();
    m_camera.config().aspectRatio = m_scene.camera().aspectRatio();
    m_renderFeet        = target.feetPosition;

    const CharacterCameraPose& pose =
        m_camera.update(target, m_physics, m_character->queryFilter(kQueryStatic | kQueryKinematic), m_playerUi.paused() ? 0.f : dt);
    m_camera.apply(m_scene.camera());
    updateCharacterVisual(target, pose, dt);
    updateArcanaVisuals(target, pose, dt);

    if (Entity* e = m_scene.get(m_reticleEntity)) {
        e->visible            = false; // screen-space reticle
        e->transform.position = pose.position + m_camera.lookDirection() * 0.5f;
        e->transform.scale    = Vec3{0.0035f};
    }

    sandbox::CollisionDebugView::Viewer viewer{};
    viewer.character       = m_character.get();
    viewer.feetDrawn       = target.feetPosition;
    viewer.drawFullCapsule = pose.characterVisible;
    viewer.eye             = m_scene.camera().position();
    viewer.aimOrigin       = viewer.eye;
    viewer.aimDirection    = m_camera.lookDirection();
    viewer.aimReach        = 80.0f;
    viewer.aimFilter       = m_character->queryFilter();
    if (m_collisionView.enabled()) {
        m_collisionView.path(m_collisionLab.trail()); // where the bench's last shot has been
    }
    m_collisionView.update(m_scene, m_physics, viewer, dt);
    if (m_probe.active()) probeRecord(pose);

    // v0.6.7B: whose gravity the player has, on the HUD for as long as it is not simply the world's.
    if (m_gravityLab.mode() != sandbox::GravityLab::Mode::World || !m_character->isAlignedToGravity() ||
        (m_character->ambientGravity() - m_physics.config().gravity * m_character->config().gravityScale).lengthSquared() > 1.0e-6f) {
        m_playerUi.setContext(m_gravityLab.describe(*m_character));
    } else {
        m_playerUi.setContext({});
    }

    m_statusTimer = std::max(m_statusTimer - dt, 0.0f);
    m_updateUs    = elapsedUs(t0);
    updateOverlay(dt);
    // A line the application said since the last frame goes to the HUD: with
    // the panel of F1 closed there is nowhere else to read it.
    if (m_status != m_statusShown || m_statusTimer > m_statusSeen) {
        m_statusShown = m_status;
        if (m_statusTimer > 0.0f) m_playerUi.setStatus(m_status);
    }
    m_statusSeen = m_statusTimer;
    m_playerUi.advance(dt, m_arcanaGame);
    const auto uiStart=Clock::now();
    const f32 base=std::min(static_cast<f32>(device().width())/1280.f,static_cast<f32>(device().height())/720.f);
    const f32 scale=std::min(base*m_playerUi.scale(),static_cast<f32>(device().height())/660.f);
    m_uiCanvas.begin(static_cast<f32>(device().width()),static_cast<f32>(device().height()),scale);
    m_playerUi.draw(m_uiCanvas,m_arcanaGame,m_physics);
    m_uiBuildUs=elapsedUs(uiStart); m_uiBuildTotal+=m_uiBuildUs;
}

void VillageApp::onRender() {
    const auto t0   = Clock::now();
    const Vec3& fog = m_scene.environment().fogColor;
    if (!device().beginFrame({fog.x, fog.y, fog.z, 1.0f})) { window().requestClose(); return; }
    m_scene.environment().time = m_simTime; // the wind in the grass and the trees
    m_ambience.update(m_frameDt, m_scene.camera().position(), m_paused || m_playerUi.paused());
    if (!m_options.lab) {
        // The sky dome goes with the eye: it is the horizon, never a place.
        if (Entity* sky = m_skyDome.isNull() ? nullptr : m_scene.get(m_skyDome)) sky->transform.position = m_scene.camera().position();
    }
    renderer().renderScene(device(), m_scene, m_renderFeet);
    const auto uiStart=Clock::now();
    if (!m_uiRenderer.render(device(),m_uiCanvas)) { AGI_LOG_ERROR("UI submission failed"); m_checkFailed=true; window().requestClose(); }
    m_uiSubmitUs=elapsedUs(uiStart); m_uiSubmitTotal+=m_uiSubmitUs;
    if (!m_options.perfCsv.empty()) m_perfUpload=device().currentUploadArenaStats();
    if (!device().endFrame()) { window().requestClose(); return; }
    m_renderUs = elapsedUs(t0);
    if (m_startupPlayable && !m_startupReported) {
        m_startupReported = true;
        StartupTrace::mark("first playable frame presented");
        StartupTrace::report();
    }

    ++m_frameCounter;
    if (m_options.smokeFrames > 0u && (m_frameCounter >= m_options.smokeFrames || m_demoDone ||
        (!m_options.perfCsv.empty() && m_perfElapsed>=m_options.perfSeconds))) {
        const auto uiStats=m_uiRenderer.stats();
        m_checkCompleted=true;
        if (m_options.uiCheck) AGI_LOG_INFO("UI CHECK {}: pause over a sustained telekinesis, resume, new input, menu to menu, focus loss, resize, collision bench and blade bench through the laboratory",m_checkFailed?"FAILED":"PASSED");
        AGI_LOG_INFO("UI GPU: {:.2f} us, {} asynchronous samples",m_uiGpuTotal/static_cast<f64>(std::max<u64>(1,m_uiGpuSamples)),m_uiGpuSamples);
        AGI_LOG_INFO("UI: build {:.2f} us, submit {:.2f} us, {} draws, {} vertices, {} bytes upload, atlas 4194304 bytes",m_uiBuildTotal/m_frameCounter,m_uiSubmitTotal/m_frameCounter,uiStats.draws,uiStats.vertices,uiStats.uploadBytes);
        if (m_probe.active()) {
            AGI_LOG_INFO("{}", m_probe.tickSummary());
            if (!m_options.tickLog.empty() && !m_probe.writeTicks(m_options.tickLog)) AGI_LOG_ERROR("tick log not written: {}", m_options.tickLog);
            AGI_LOG_INFO("{}", m_probe.summary());
            if (!m_options.probeLog.empty() && !m_probe.write(m_options.probeLog)) AGI_LOG_ERROR("probe log not written: {}", m_options.probeLog);
        }
        const bool shot = m_options.screenshotPath.empty() || writeScreenshot();
        const Vec3 p    = m_character->position();
        const f64 ticks = static_cast<f64>(std::max<u64>(m_totalTicks, 1u));
        const RenderStats& rs = renderer().lastFrameStats();
        AGI_LOG_INFO("VILLAGE SMOKE {}: {} frames, {:.2f} s simulated, player at ({:.2f}, {:.2f}, {:.2f}) {}, {} draws ({} culled), {} bodies",
                     shot ? "OK" : "SCREENSHOT FAILED", m_frameCounter, m_simTime, p.x, p.y, p.z,
                     m_character->isGrounded() ? "grounded" : "airborne",
                     rs.drawCalls, rs.culledDraws, m_physics.bodyCount());
        AGI_LOG_INFO("VILLAGE SMOKE timings: physics {:.1f} us, character {:.1f} us, arcana and combat {:.1f} us (mean of {} ticks)",
                     m_totalPhysicsUs / ticks, m_totalCharacterUs / ticks, m_totalArcanaUs / ticks, m_totalTicks);
        AGI_LOG_INFO("VILLAGE DODGE: {} dodge(s) paid for, stamina {:.0f} (last refused for want of it {:.2f} s ago), sword {}",
                     m_arcanaGame.dodges(), m_arcanaGame.rpg().resource(m_arcanaGame.player(), rpg::Resource::Stamina),
                     m_arcanaGame.refusalAge(rpg::Resource::Stamina), combat::swordPhaseName(m_arcanaGame.fighter().phase())); // v0.6.7D
        if (!m_options.arcanaDemo.empty()) {
            logArcanaDemo();
        }
        if (m_collisionView.enabled()) {
            AGI_LOG_INFO("VILLAGE COLLISION VIEW: {} bodies drawn with {} lines | aim: {} | blocking: {}",
                         m_collisionView.bodiesDrawn(), m_collisionView.linesDrawn(),
                         m_collisionView.aimedLabel().empty() ? std::string("nothing") : m_collisionView.aimedLabel(),
                         m_collisionView.blockingLabel().empty() ? std::string("nothing") : m_collisionView.blockingLabel());
        }
        if (m_options.uiPage.starts_with("gravlab")) {
            // Where gravity left the player at the gravity bench in this run (v0.6.7B).
            const Vec3 up = m_character->up();
            const Vec3 at = m_character->position() - m_gravityLab.origin();
            AGI_LOG_INFO("VILLAGE GRAVITY BENCH: {} | up ({:.3f}, {:.3f}, {:.3f}) | feet at ({:.2f}, {:.2f}, {:.2f}) of the bench | {} | {} cut(s) ended on something, {} bodies struck",
                         m_gravityLab.describe(*m_character), up.x, up.y, up.z, at.x, at.y, at.z,
                         characterMoveStateName(m_character->moveState()), m_bladeStops, m_bladeStrikes);
        }
        if (m_options.uiPage.starts_with("blade")) {
            // What the sword did at the blade bench in this run (v0.6.7A).
            const combat::SwordFighter& sword = m_arcanaGame.fighter();
            AGI_LOG_INFO("VILLAGE BLADE BENCH: {} cut(s) ended on something, {} bodies struck, sword now {} ({}), swing door at {:.0f} deg, "
                         "{:.1f} exact distances in the last tick",
                         m_bladeStops, m_bladeStrikes, combat::swordPhaseName(sword.phase()),
                         sword.hasSolidPose() ? combat::bladeStatusName(sword.solid().status()) : "sem pose sólida",
                         math::degrees(m_bladeLab.doorAngle(m_physics, sandbox::BladeLab::Station::SwingDoor)),
                         static_cast<f64>(sword.solid().stats().evaluations));
        }
        window().requestClose();
    }
}

void VillageApp::handleFrameActions(f32 dt) {
    const bool smoke       = m_options.smokeFrames > 0u;
    const bool wasCaptured = window().isCursorCaptured();
    if (m_input.wasPressed(Release)) {
        if (wasCaptured) {
            window().setCursorCaptured(false);
            m_status      = "mouse liberado: clique na janela para voltar, Esc de novo para sair";
            m_statusTimer = 60.0f;
        } else {
            window().requestClose();
            return;
        }
    }
    if (!smoke && !wasCaptured && window().hasFocus() && input().wasMouseButtonPressed(MouseButton::Left)) {
        window().setCursorCaptured(true);
        m_swallowClick = true;
        m_statusTimer  = 0.0f;
    }
    if (m_swallowClick && !m_input.isDown(LightAttack) && !m_input.isDown(Guard)) {
        m_swallowClick = false; // the click that captured the cursor is not an attack
    }

    const bool mouseLook = window().isCursorCaptured() && !m_swallowClick;
    const Vec2 mouse     = mouseLook ? Vec2{m_input.axisDelta(LookX), m_input.axisDelta(LookY)} : Vec2{0.0f, 0.0f};
    const Vec2 look      = computeLookDelta(mouse, {m_input.axis(PadLookX), m_input.axis(PadLookY)}, m_look, dt);
    m_camera.addLook(look.x, look.y);
    if (m_arcanaGame.isHolding()) {
        m_holdWheel += 0.6f * m_input.axisDelta(Zoom); // the wheel moves the held body, not the camera
    } else {
        m_camera.addDistance(-0.5f * m_input.axisDelta(Zoom));
    }

    auto say = [this](std::string text) {
        m_status      = std::move(text);
        m_statusTimer = 3.5f;
    };

    if (m_input.wasPressed(ToggleView)) m_camera.toggleView();
    if (m_input.wasPressed(SwapShoulder)) m_camera.toggleShoulder();
    if (m_input.wasPressed(CrouchToggle)) m_crouchToggled = !m_crouchToggled;
    if (m_input.wasPressed(SprintToggle)) m_sprintToggled = !m_sprintToggled;
    if (m_input.wasPressed(Jump)) m_crouchToggled = false;

    if (m_input.wasPressed(ToggleOverlay)) {
        m_overlayMode = (m_overlayMode + 1u) % 3u;
        m_overlay.setVisible(m_overlayMode != 2u);
        resizeOverlay();
        m_overlayTimer = 1.0f;
    }
    if (m_input.wasPressed(ToggleColliders)) {
        m_collisionView.setEnabled(!m_collisionView.enabled());
        resizeOverlay();
        m_overlayTimer = 1.0f;
        say(m_collisionView.enabled() ? "colisores físicos: visíveis (mira e bloqueio no painel)" : "colisores físicos: ocultos");
    }
    if (m_input.wasPressed(ToggleCulling)) {
        renderer().setFrustumCullingEnabled(!renderer().isFrustumCullingEnabled());
        say(renderer().isFrustumCullingEnabled() ? "frustum culling: ligado" : "frustum culling: desligado");
    }

    CharacterCameraConfig& cam = m_camera.config();
    if (m_input.wasPressed(FovUp) || m_input.wasPressed(FovDown)) {
        const f32 step     = math::radians(m_input.wasPressed(FovUp) ? 2.0f : -2.0f);
        cam.firstPersonFov = std::clamp(cam.firstPersonFov + step, math::radians(50.0f), math::radians(110.0f));
        cam.thirdPersonFov = std::clamp(cam.thirdPersonFov + step, math::radians(40.0f), math::radians(100.0f));
    }
    if (m_input.wasPressed(SensitivityUp)) m_look.mouseSensitivity = std::min(m_look.mouseSensitivity * 1.1f, 0.02f);
    if (m_input.wasPressed(SensitivityDown)) m_look.mouseSensitivity = std::max(m_look.mouseSensitivity / 1.1f, 0.0002f);
    if (m_input.wasPressed(InvertY)) {
        m_look.invertMouseY = !m_look.invertMouseY;
        m_look.invertPadY   = m_look.invertMouseY;
    }
    if (m_input.wasPressed(ToggleBob)) cam.headBob = !cam.headBob;
    if (m_input.wasPressed(CycleFrameCap)) {
        m_frameCap = m_frameCap == 0u ? 30u : (m_frameCap == 30u ? 60u : (m_frameCap == 60u ? 120u : 0u));
        say(m_frameCap == 0u ? "limite de FPS: livre" : std::format("limite de FPS: {}", m_frameCap));
    }
    if (m_input.wasPressed(ToggleVsync)) {
        device().setVSync(!device().isVSyncEnabled());
        say(device().isVSyncEnabled() ? "VSync ligado" : "VSync desligado");
    }
    if (m_input.wasPressed(SlowMotion)) {
        m_timeScale = (m_timeScale < 1.0f) ? 1.0f : 0.25f;
        say(m_timeScale < 1.0f ? "câmera lenta (0,25x)" : "tempo normal");
    }
    if (m_input.wasPressed(Pause)) {
        m_paused = !m_paused;
        say(m_paused ? "simulação pausada" : "simulação retomada");
    }
    if (m_input.wasPressed(CycleGravity)) cycleGravity();
    if (m_input.wasPressed(Launch)) {
        m_character->addImpulse(m_character->up() * (m_character->config().mass * 9.0f));
        say("impulso externo: 9 m/s para cima");
    }

    if (m_input.wasPressed(TeleportGate)) {
        respawnAt({0.0f, 0.05f, -24.0f}, 0.0f, 3.0f, true);
        say("teleporte: Entrada Sul do Vilarejo");
    }
    if (m_input.wasPressed(TeleportSquare)) {
        respawnAt({0.0f, 0.05f, -9.5f}, 0.0f, 2.0f, true);
        say("teleporte: Praça Central & Mercado");
    }
    if (m_input.wasPressed(TeleportLonghouse)) {
        respawnAt({0.0f, 2.25f, 39.2f}, 0.0f, 2.0f, true);
        say("teleporte: Interior do Salão Nórdico (Longhouse)");
    }
    if (m_input.wasPressed(TeleportArcane)) {
        respawnAt({36.0f, 2.45f, 0.0f}, 90.0f, 2.0f, true);
        say("teleporte: Círculo Rúnico da Arcana");
    }
    if (m_input.wasPressed(TeleportElements)) {
        respawnAt({41.0f, 2.45f, 29.0f}, 90.0f, 4.0f, true);
        say("teleporte: área de Elementos (I escolhe o elemento, F conjura; materiais ao sul, gelo à frente, água e pista de gelo ao norte, vento além)");
    }

    if (m_input.wasPressed(TeleportProgress)) {
        respawnAt({57.6f, 2.45f, 0.0f}, 90.0f, 2.0f, true);
        say("teleporte: bancada de Progressão (mire numa estação e aperte J: ensinamentos, treinamento, ressonância, vestígio; O troca o perfil)");
    }
    if (m_input.wasPressed(SaveProgress)) {
        saveProgression();
    }
    if (m_input.wasPressed(LoadProgress)) {
        loadProgression();
    }

    if (m_input.wasPressed(Respawn)) {
        respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), false);
        say("respawn na entrada do vilarejo");
    }
    // The game (not the laboratory): fallen, the player wakes where the road comes out of the
    // forest, the world as it was (the bench's reset, without its words).
    if (!m_options.lab && m_arcanaGame.isDefeated() && input().wasKeyPressed(Key::Enter)) {
        handleLaboratory(sandbox::LabAction::Reset);
        respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), true);
    }
    if (m_input.wasPressed(ReloadScene)) {
        if (reloadVillageScene(false)) {
            say("cenário nordic_village.scene recarregado do disco");
        } else {
            say("erro ao recarregar cenário");
        }
    }

    // Whether this frame's clicks and keys are for the game. Sword, Arcana
    // and the push are taken by the fixed tick (see tick()), one press each.
    m_gameplayInput = (wasCaptured || m_input.lastInputWasGamepad() || smoke) && !m_swallowClick;
    if (m_input.wasPressed(SpawnBarrel)) spawnDynamicArchetypeAtAim("barrel");
    if (m_input.wasPressed(SpawnCrate)) spawnDynamicArchetypeAtAim("crate");
    if (m_input.wasPressed(SpawnStool)) spawnDynamicArchetypeAtAim("stool");
}

// The adversarial script of --ui-check: the real loop and the real input
// path, with nobody at the keyboard. A step at frame N is injected before
// frame N is processed, so what it did is read from frame N + 1 on. The
// simulation is given 1/60 s a frame, whatever the machine does.
void VillageApp::uiCheckScript() {
    using sandbox::UiPage;
    const u32 f = m_frameCounter;
    auto key     = [&](Key k, bool down) { input().onKeyStateChanged(static_cast<u16>(k), down); };
    auto tap     = [&](Key k) { key(k, true); key(k, false); };
    auto require = [&](bool ok, const char* what) {
        if (!ok) {
            m_checkFailed = true;
            AGI_LOG_ERROR("UI CHECK FAILED at frame {}: {}", f, what);
        }
    };
    auto mana    = [&] { return m_arcanaGame.rpg().resource(m_arcanaGame.player(), rpg::Resource::Mana); };
    auto fields  = [&] {
        u32 count = 0;
        for (const arcana::Manifestation& m : m_arcanaGame.arcana().manifestations()) {
            count += (m.owner == m_arcanaGame.playerCaster() && m.kind == arcana::ManifestationKind::GravityField) ? 1u : 0u;
        }
        return count;
    };
    auto strayed = [&] {
        const Vec3 d = m_character->position() - m_checkPosition;
        return std::hypot(d.x, d.z);
    };
    auto stopClock = [&] {
        m_checkTicks = m_totalTicks;
        m_checkTime  = m_simTime;
    };
    // Not one tick: physics, the character, Arcana, Elements, the RPG core and
    // progression all advance in the tick and nowhere else.
    auto frozen = [&](const char* what) { require(m_totalTicks == m_checkTicks && m_simTime == m_checkTime, what); };

    // 1. A sustained telekinesis, then the magic menu over it with a movement
    //    key and the attack button held down.
    if (f == 0) {
        respawnAt({38.4f, 2.45f, -1.9f}, 90.0f, 26.0f, true);
        m_arcanaGame.equipAbility(sandbox::Ability::Telekinesis);
        m_checkWidth  = device().width();
        m_checkHeight = device().height();
    }
    if (f == 20) tap(Key::F);
    if (f == 60) {
        require(m_arcanaGame.isHolding(), "fixture: telekinesis holds a body");
        m_checkMana     = mana();
        m_checkPosition = m_character->position();
        m_checkYaw      = m_camera.yaw();
        const arcana::Manifestation* held = m_arcanaGame.arcana().get(m_arcanaGame.hold());
        m_checkAge      = held != nullptr ? held->age : 0.0f;
        m_checkAttack   = m_arcanaGame.fighter().attackSerial();
        stopClock();
        tap(Key::M);
        input().onMouseButtonChanged(MouseButton::Left, true);
        key(Key::W, true);
    }
    if (f > 60 && f <= 100) {
        frozen("the simulation is stopped while the menu is open");
        require(mana() == m_checkMana, "the sustained telekinesis spends no mana while paused");
        require((m_character->position() - m_checkPosition).lengthSquared() == 0.0f, "the character does not move while paused");
        require(m_camera.yaw() == m_checkYaw, "the camera does not turn while paused");
        const arcana::Manifestation* held = m_arcanaGame.arcana().get(m_arcanaGame.hold());
        require(held != nullptr && held->age == m_checkAge, "the manifestation does not age while paused");
        input().onRawMouseMoved(30.0f, 10.0f);
    }
    if (f == 70) tap(Key::Down);
    if (f == 75) tap(Key::Enter);
    if (f == 76) {
        require(m_arcanaGame.ability() == sandbox::Ability::GravityField && m_arcanaGame.fieldVariant() == sandbox::FieldVariant::Light,
                "Enter equips the entry under the focus");
        require(fields() == 0u, "equipping casts nothing");
    }
    if (f == 80) tap(Key::F);    // F in the menu marks a favourite: it is not a cast
    if (f == 85) tap(Key::Num1); // and a digit gives it a shortcut
    if (f == 100) tap(Key::Escape);

    // 2. Back in the game with W and the button still down from the menu.
    if (f > 60 && f < 130) {
        require(m_arcanaGame.fighter().attackSerial() == m_checkAttack, "the click used in the menu never becomes an attack");
    }
    if (f == 101) require(!m_playerUi.paused(), "Esc closes the menu");
    if (f > 101 && f <= 112) {
        require(m_totalTicks <= m_checkTicks + 2u * (f - 100u), "no ticks are owed for the time spent in the menu");
        require(strayed() < 1.0e-3f, "a movement key held through the menu does not move the character");
        require(m_camera.yaw() == m_checkYaw, "the mouse moved over the menu does not turn the camera afterwards");
        require(fields() == 0u, "closing the menu casts nothing");
    }
    if (f == 110) {
        input().onMouseButtonChanged(MouseButton::Left, false);
        key(Key::W, false);
        m_arcanaGame.equipAbility(sandbox::Ability::Fire);
    }

    // 3. New input answers at once: a shortcut, a cast, a click, a step.
    if (f == 120) tap(Key::Num1);
    if (f == 121) require(m_arcanaGame.ability() == sandbox::Ability::GravityField, "the shortcut equips its favourite");
    if (f == 125) {
        m_checkMana = mana();
        tap(Key::F);
    }
    if (f == 127) {
        require(fields() == 1u, "a cast pressed after the menu is cast");
        require(mana() < m_checkMana - 10.0f, "and paid for");
    }
    if (f == 130) {
        m_checkAttack = m_arcanaGame.fighter().attackSerial();
        input().onMouseButtonChanged(MouseButton::Left, true);
        input().onMouseButtonChanged(MouseButton::Left, false);
    }
    if (f == 132) require(m_arcanaGame.fighter().attackSerial() == m_checkAttack + 1u, "a click after the menu attacks, once");
    if (f == 135) {
        m_checkPosition = m_character->position();
        key(Key::W, true);
    }
    if (f == 150) {
        key(Key::W, false);
        require(strayed() > 0.15f, "movement answers after the menu");
    }
    if (f == 152) tap(Key::R);
    if (f == 155) require(fields() == 0u, "R ends what the equipped ability has active");

    // 4. From one menu straight to another, the clock stopped throughout.
    if (f == 170) {
        stopClock();
        tap(Key::F10);
    }
    if (f > 170 && f <= 191) frozen("going from menu to menu never lets the simulation run");
    if (f == 171) require(m_playerUi.page() == UiPage::Laboratory, "F10 opens the laboratory");
    if (f == 174) tap(Key::M);
    if (f == 175) require(m_playerUi.page() == UiPage::Magic, "M goes from the laboratory to magic");
    if (f == 177) tap(Key::Q);
    if (f == 178) require(m_playerUi.page() == UiPage::Favorites, "Q goes from magic to the favourites");
    if (f == 180) tap(Key::X);
    if (f == 181) require(m_playerUi.page() == UiPage::Equipment, "X goes from the favourites to the weapons");
    if (f == 183) tap(Key::Down);
    if (f == 185) tap(Key::Enter);
    if (f == 186) require(m_arcanaGame.sword() == sandbox::Sword::Nullifier, "Enter equips the artefact under the focus");
    if (f == 190) tap(Key::Escape);
    if (f == 191) require(!m_playerUi.paused(), "Esc closes the weapons menu");

    // 5. The window loses focus with a movement key down: the game pauses and
    //    stays paused until the player resumes; nothing is held on return.
    if (f == 198) key(Key::W, true);
    if (f == 200) {
        stopClock();
        m_checkUnfocused = true;
        input().resetAll(); // what the window does on WM_KILLFOCUS
    }
    if (f > 200 && f <= 211) frozen("losing focus stops the simulation");
    if (f > 200 && f <= 210) require(m_playerUi.page() == UiPage::Pause, "losing focus opens the pause, and getting it back does not close it");
    if (f == 206) m_checkUnfocused = false;
    if (f == 210) tap(Key::Escape);
    if (f == 212) require(!m_playerUi.paused(), "Esc resumes after the focus came back");
    if (f == 225) m_checkPosition = m_character->position(); // whatever speed it had when paused has run out by now
    if (f == 235) require(strayed() < 1.0e-3f, "no movement is left held after the focus came back");

    // 6. The window changes size under an open menu, and back.
    if (f == 240) tap(Key::M);
    if (f == 244) require(window().setClientSize(m_checkWidth - 160u, m_checkHeight - 90u), "fixture: the window accepts a new size");
    if (f == 250) {
        require(device().width() == m_checkWidth - 160u && device().height() == m_checkHeight - 90u, "the device follows the window");
        require(m_playerUi.page() == UiPage::Magic, "the menu stays open through a resize");
    }
    if (f == 252) require(window().setClientSize(m_checkWidth, m_checkHeight), "fixture: the window accepts its old size");
    if (f == 258) tap(Key::Escape);
    if (f == 262) {
        require(device().width() == m_checkWidth && device().height() == m_checkHeight, "the device follows the window back");
        require(!m_playerUi.paused(), "Esc closes the menu after the resize");
    }

    // 7. The collision bench through the laboratory itself (v0.6.6): the first
    //    row takes the player there and the next four work it. Driven by the
    //    real keys through the real menu, so a row that is not where a person
    //    looks, or that does nothing, fails here.
    const sandbox::CollisionLab::Stats lab = m_collisionLab.stats();
    auto labRow = [&](u32 start, u32 row) { // F10, `row` times Down, Enter, two frames apart
        if (f == start) tap(Key::F10);
        for (u32 i = 0; i < row; ++i) {
            if (f == start + 2u * (i + 1u)) tap(Key::Down);
        }
        if (f == start + 2u * (row + 1u)) tap(Key::Enter);
    };
    //    (Since v0.6.7A the blade bench has four rows above these, and since
    //    v0.6.7B the gravity bench eight above those: these are rows 12 to 16.
    //    A row further down the list is two frames later for each row.)
    if (f == 280) m_checkLabLocked = m_collisionLab.doorLocked();
    labRow(270, 12);
    if (f == 271) require(m_playerUi.page() == UiPage::Laboratory, "F10 opens the laboratory again");
    if (f == 300) {
        const Vec3 d = m_character->position() - m_collisionLab.arrival();
        require(!m_playerUi.paused(), "a row of the laboratory closes the menu");
        require(std::hypot(d.x, d.z) < 0.5f && std::fabs(d.y) < 1.0f, "the thirteenth row of the laboratory is the collision bench");
    }
    if (f == 304) tap(Key::F3);
    if (f == 308) {
        require(m_collisionView.enabled(), "F3 shows the colliders");
        require(m_collisionView.jointsDrawn() > 0u && m_collisionView.sensorsDrawn() > 0u, "at the bench F3 draws joints and sensors");
    }
    labRow(310, 13); // the swept shot
    if (f == 402) require(lab.shotsFired == 1u && lab.shotsStopped == 1u && lab.shotsPassed == 0u, "the swept shot stops at the thin plate");
    labRow(404, 14); // the shot with substeps
    if (f == 498) require(lab.shotsFired == 2u && lab.shotsPassed == 1u, "the shot with substeps passes through the thin plate");
    labRow(500, 15); // the lock of the third door
    if (f == 536) require(m_collisionLab.doorLocked() != m_checkLabLocked, "the laboratory locks and unlocks the third door");
    labRow(538, 16); // the lever of the gate
    if (f == 718) require(m_collisionLab.gateHeight(m_physics) > 1.0f, "the lever thrown from the laboratory raises the gate");

    // 8. The blade bench through the laboratory (v0.6.7A): the first row takes
    //    the player there, the second to its stations one after the other.
    //    At the wall the sword, by the real loop and the real button, gives
    //    way at rest, ends its cut on the wall, and at no frame is the blade
    //    that is drawn in anything.
    const combat::SwordFighter& sword = m_arcanaGame.fighter();
    auto drawnDepth = [&] {
        // How far the blade as drawn in this frame is in something solid (0: clear).
        const combat::BladeShape shape = sword.config().bladeShape();
        const combat::BladePose pose   = sword.renderPose(m_renderAlpha);
        f32 depth = 0.0f;
        m_physics.overlapCapsule(Capsule{pose.guard(), pose.tip(shape), shape.halfWidth}, m_checkScratch, m_character->queryFilter());
        for (const BodyHandle h : m_checkScratch) {
            if (const RigidBody* body = m_physics.getBody(h)) {
                depth = std::max(depth, shape.halfWidth - std::max(SpatialQuery::closestSegmentBody(*body, pose.guard(), pose.tip(shape)).distance, 0.0f));
            }
        }
        return depth;
    };
    //    (Rows 8, 9 and 11 since the gravity bench took the first eight.)
    labRow(720, 8);
    if (f == 742) {
        const Vec3 d = m_character->position() - m_bladeLab.arrival();
        require(std::hypot(d.x, d.z) < 0.5f && std::fabs(d.y) < 1.0f, "the ninth row of the laboratory is the blade bench");
    }
    labRow(744, 9); // the open yard
    labRow(768, 9); // the wall
    if (f == 792) {
        const Vec3 d = m_character->position() - m_bladeLab.stand(sandbox::BladeLab::Station::Wall);
        require(std::hypot(d.x, d.z) < 0.5f, "the tenth row of the laboratory goes from station to station of the blade bench");
        m_checkBladeDepth = 0.0f;
        m_checkBladeGaveWay = false;
    }
    if (f >= 798 && f < 928 && sword.hasSolidPose()) {
        m_checkBladeDepth    = std::max(m_checkBladeDepth, drawnDepth());
        m_checkBladeGaveWay |= sword.solid().status() != combat::BladeStatus::Free;
    }
    if (f == 828) {
        require(sword.hasSolidPose(), "the game keeps a solid sword");
        require(m_checkBladeGaveWay, "a metre from the wall the sword at rest gives way to it");
        m_checkBladeStops   = m_bladeStops;
        m_checkBladeStrikes = m_bladeStrikes;
        input().onMouseButtonChanged(MouseButton::Left, true); // a light attack, by the real button
    }
    if (f == 830) input().onMouseButtonChanged(MouseButton::Left, false);
    if (f == 928) {
        require(m_bladeStops + m_bladeStrikes > m_checkBladeStops + m_checkBladeStrikes, "the wall answers the blow: the cut ends on it or the sword pressed against it strikes it");
        require(m_checkBladeDepth == 0.0f, "at no frame is the blade that is drawn in the wall");
        require(sword.phase() == combat::SwordPhase::Idle, "the attack is over");
    }
    labRow(930, 11); // the solid sword off: the bench's comparison
    if (f == 958) require(!sword.config().solidBlade, "the laboratory turns the solid sword off");
    labRow(960, 11);
    if (f == 988) require(sword.config().solidBlade, "and on again");

    // 9. The gravity bench through the laboratory and the real keys (v0.6.7B).
    //    The first row takes the player into the hall. G with the east wall
    //    under the crosshair sends the player's gravity to it: it falls there,
    //    turns and stands on the wall, and the view turns with it and with
    //    nothing else (the yaw is not touched, no frame jumps). There W walks
    //    up the wall, the sword swung by the real button stays out of what is
    //    solid, H gives the world's gravity back and the view is the one it
    //    was. N and J answer, and no frame of all this is airborne for ever.
    const Vec3 hallEast = m_gravityLab.hallCenter() + Vec3{sandbox::GravityLab::kHallHalf.x, 0.0f, 0.0f};
    auto viewTurn = [&] { // how far the view turned since the frame before
        const Vec3 look = m_camera.lookDirection();
        const f32 turn  = std::atan2(Vec3::cross(m_checkGravityLook, look).length(), Vec3::dot(m_checkGravityLook, look));
        m_checkGravityLook = look;
        return turn;
    };
    labRow(990, 0);
    if (f == 996) {
        const Vec3 d = m_character->position() - m_gravityLab.arrival();
        require(std::hypot(d.x, d.z) < 0.5f && std::fabs(d.y) < 1.0f, "the first row of the laboratory is the gravity bench");
        m_camera.setLook(math::radians(90.0f), 0.0f); // the east wall ahead, 7 m away
    }
    if (f == 1000) {
        m_checkGravityYaw  = m_camera.yaw();
        m_checkGravityLook = m_camera.lookDirection();
        m_checkGravityTurn = 0.0f;
        tap(Key::G);
    }
    if (f > 1000 && f <= 1380) m_checkGravityTurn = std::max(m_checkGravityTurn, viewTurn());
    if (f == 1004) {
        require(m_character->hasPersonalGravity() && m_gravityLab.mode() == sandbox::GravityLab::Mode::Chosen, "G gives the player a gravity of its own");
        require(!m_character->isGrounded(), "the floor no longer holds it");
    }
    if (f == 1130) {
        const Vec3 up = m_character->up();
        require(m_character->isGrounded() && m_character->isAlignedToGravity(), "it stands on the wall it aimed at");
        require(std::fabs(up.x + 1.0f) < 1.0e-4f && std::fabs(up.y) < 1.0e-3f && std::fabs(up.z) < 1.0e-3f, "its up is the wall's normal");
        require(std::fabs(m_character->position().x - hallEast.x) < 0.01f, "its feet are on the wall");
        require(m_camera.yaw() == m_checkGravityYaw, "the turn of the body did not touch the yaw");
        require(std::fabs(Vec3::dot(m_camera.up(), up) - 1.0f) < 1.0e-4f, "the view stands as the body stands");
        m_checkGravityStart = m_character->position();
        m_checkGravityAir   = false;
        key(Key::W, true);
    }
    if (f > 1130 && f <= 1160) m_checkGravityAir |= !m_character->isGrounded();
    if (f == 1160) {
        key(Key::W, false);
        const Vec3 moved = m_character->position() - m_checkGravityStart;
        require(!m_checkGravityAir, "it walks on the wall without leaving it");
        require(moved.length() > 1.0f && Vec3::dot(moved.normalized(), m_camera.moveForward()) > 0.99f, "W on the wall goes where the view points");
        require(std::fabs(moved.x) < 0.01f, "and along the wall, not off it");
        m_checkBladeDepth = 0.0f;
        input().onMouseButtonChanged(MouseButton::Left, true); // a light attack standing on the wall
    }
    if (f == 1162) input().onMouseButtonChanged(MouseButton::Left, false);
    if (f >= 1160 && f < 1250 && sword.hasSolidPose()) m_checkBladeDepth = std::max(m_checkBladeDepth, drawnDepth());
    if (f == 1250) {
        require(m_checkBladeDepth == 0.0f, "on the wall, at no frame is the blade that is drawn in anything");
        require(sword.phase() == combat::SwordPhase::Idle, "the attack made on the wall is over");
        tap(Key::N); // the next strength: 0.3 g
    }
    if (f == 1254) require(std::fabs(m_gravityLab.strength() - 0.3f) < 1.0e-3f && m_character->isGrounded(), "N weakens the player's gravity and it stays on the wall");
    if (f == 1256) tap(Key::J);
    if (f == 1260) require(m_gravityLab.mode() == sandbox::GravityLab::Mode::Surface, "J makes gravity follow the ground");
    if (f == 1262) tap(Key::H);
    if (f == 1266) require(!m_character->hasPersonalGravity() && m_gravityLab.mode() == sandbox::GravityLab::Mode::World, "H gives the world's gravity back");
    if (f == 1380) {
        const Vec3 up = m_character->up();
        require(m_character->isGrounded() && up.x == 0.0f && up.y == 1.0f && up.z == 0.0f, "it stands on the floor again, upright to the last bit");
        require(m_camera.frame().w == 1.0f && m_camera.frame().x == 0.0f && m_camera.frame().y == 0.0f && m_camera.frame().z == 0.0f, "and the view's frame is the world's again");
        // Two ticks a frame: the view turns no faster than the capsule does.
        require(m_checkGravityTurn <= 2.0f * m_character->config().reorientMaxRate * kFixedDt + 1.0e-3f, "at no frame did the view jump");
        require(m_gravityLab.zonesActive(), "the zones of the bench exist while the player is there");
    }
    labRow(1384, 1); // the next station: the ring
    if (f == 1392) {
        const Vec3 d = m_character->position() - m_gravityLab.stand(sandbox::GravityLab::Station::Ring);
        require(std::hypot(d.x, d.z) < 0.5f, "the second row of the laboratory goes from station to station of the gravity bench");
    }
    labRow(1396, 17); // the village's entrance: away from the bench
    if (f == 1470) require(!m_gravityLab.zonesActive(), "and nothing of the bench is left running when the player is away");

    // 10. The reorientation as a spell (v0.6.7C), by the real keys. The
    //     bench's first row equips it. F with the east wall under the
    //     crosshair is paid for, makes a manifestation and puts the player on
    //     that wall; keeping it costs mana; R ends it and the player comes
    //     back upright under the gravity that is left. Without mana, F is
    //     refused and costs nothing.
    const f32 castCost = m_arcanaGame.abilityEntry(sandbox::Ability::Reorientation).cost;
    labRow(1474, 0);
    if (f == 1482) {
        require(m_arcanaGame.ability() == sandbox::Ability::Reorientation, "arriving at the gravity bench equips the reorientation");
        m_camera.setLook(math::radians(90.0f), 0.0f);
    }
    if (f == 1520) {
        m_checkMana = mana();
        require(m_checkMana > castCost + 10.0f, "there is mana to cast it");
        tap(Key::F);
    }
    if (f == 1524) {
        require(m_arcanaGame.isReoriented() && m_character->hasPersonalGravity(), "F casts it: a manifestation, and the player's own gravity");
        require(m_gravityLab.mode() == sandbox::GravityLab::Mode::World, "the bench is not the one holding that gravity");
        require(mana() < m_checkMana - castCost + 1.0f && mana() > m_checkMana - castCost - 1.0f, "it was paid for once");
        require(!m_character->isGrounded(), "and the floor lets go");
    }
    if (f == 1650) {
        const Vec3 up = m_character->up();
        require(m_character->isGrounded() && m_character->isAlignedToGravity() && std::fabs(up.x + 1.0f) < 1.0e-4f, "it stands on the wall the spell chose");
        require(std::fabs(m_character->position().x - hallEast.x) < 0.01f, "its feet on that wall");
        require(mana() < m_checkMana - castCost - 1.0f, "and keeping it costs mana");
        tap(Key::R);
    }
    if (f == 1654) require(!m_arcanaGame.isReoriented() && !m_character->hasPersonalGravity(), "R ends it and gives the gravity back");
    if (f == 1770) {
        const Vec3 up = m_character->up();
        require(m_character->isGrounded() && up.x == 0.0f && up.y == 1.0f && up.z == 0.0f, "back on the floor, upright");
        handleLaboratory(sandbox::LabAction::Drain);
    }
    if (f == 1776) {
        m_checkMana = mana();
        m_camera.setLook(math::radians(90.0f), 0.0f);
        tap(Key::F);
    }
    if (f == 1782) {
        require(!m_arcanaGame.isReoriented() && !m_character->hasPersonalGravity() && m_character->isGrounded(), "without mana the cast is refused");
        require(mana() >= m_checkMana && m_arcanaGame.refusalAge(rpg::Resource::Mana) < 0.5f, "it costs nothing, and the refusal is said");
    }
}

// Captures that need the game to have done something (--ui-page hud,
// progress): the laboratory's own commands and the real key, a few frames in.
void VillageApp::uiCaptureScript() {
    const u32 f = m_frameCounter;
    if (m_options.uiPage == "hud") {
        // Mana and stamina spent as the laboratory spends them; they come back on their own.
        if (f == 2u) handleLaboratory(sandbox::LabAction::Drain);
    } else if (m_options.uiPage == "absorber") {
        // Three presses of the down arrow: the fourth row of the weapons menu.
        if (f == 2u || f == 4u || f == 6u) {
            input().onKeyStateChanged(static_cast<u16>(Key::Down), true);
            input().onKeyStateChanged(static_cast<u16>(Key::Down), false);
        }
    } else if (m_options.uiPage.starts_with("blade")) {
        // v0.6.7A, the blade bench by the laboratory's own commands and the real
        // buttons. "blade": the arrival. "blade-N": station N (0 open ... 6
        // barrier), at rest. "blade-N-light" / "-heavy": the attack, by the
        // mouse button, begun at frame 40. "-near": a step towards the station
        // first (W held for half a second).
        const std::string& page = m_options.uiPage;
        if (f == 2u) {
            handleLaboratory(sandbox::LabAction::BladeBench);
            if (page.size() > 6u && page[6] >= '0' && page[6] <= '6') {
                m_bladeStation = static_cast<u32>(page[6] - '0');
                handleLaboratory(sandbox::LabAction::BladeStation);
            }
        }
        const bool near = page.find("-near") != std::string::npos;
        if (near && f == 6u) input().onKeyStateChanged(static_cast<u16>(Key::W), true);
        if (near && f == 36u) input().onKeyStateChanged(static_cast<u16>(Key::W), false);
        const MouseButton button = page.find("-heavy") != std::string::npos ? MouseButton::Middle : MouseButton::Left;
        if (page.find("-light") != std::string::npos || page.find("-heavy") != std::string::npos) {
            if (f == 40u) input().onMouseButtonChanged(button, true);
            if (f == 42u) input().onMouseButtonChanged(button, false);
        }
    } else if (m_options.uiPage.starts_with("gravlab")) {
        // v0.6.7B, the gravity bench by the laboratory's own commands and the
        // real keys. "gravlab": the arrival. "gravlab-N": station N (0 hall,
        // 1 ring, 2 weightless, 3 light, 4 heavy, 5 sideways, 6 inverted).
        // Then, in any combination: "-east" / "-north" / "-up" turn the view
        // (to the east wall, the north wall, the ceiling) and press G at
        // frame 40; "-follow" presses J at frame 40; "-walk" holds W from
        // frame 44 on; "-walklate" holds W from frame 200 for half a second;
        // "-light" attacks by the mouse button 60 frames before the end;
        // "-third" is the third-person view.
        const std::string& page = m_options.uiPage;
        const auto has          = [&](const char* suffix) { return page.find(suffix) != std::string::npos; };
        if (f == 2u) {
            handleLaboratory(sandbox::LabAction::GravityBench);
            if (page.size() > 8u && page[8] >= '0' && page[8] <= '6') {
                m_gravityStation = static_cast<u32>(page[8] - '0');
                handleLaboratory(sandbox::LabAction::GravityStation);
            }
            if (has("-third")) m_camera.setView(CameraView::ThirdPerson);
        }
        if (f == 8u) {
            if (has("-east")) m_camera.setLook(math::radians(90.0f), 0.0f);
            if (has("-north")) m_camera.setLook(0.0f, 0.0f);
            if (has("-up")) m_camera.setLook(m_camera.yaw(), math::radians(-84.0f));
        }
        // (Frame 40, not sooner: the arrival is a fall of 4 cm, and a gravity
        // changed during it keeps the speed of that fall, as it should.)
        // "-cast" (v0.6.7C): the spell instead of the bench's key. F, with the
        // Reorientation the arrival equipped; "-end" then ends it with R, 150 frames later.
        if (f == 40u && (has("-east") || has("-north") || has("-up"))) {
            const Key key = has("-cast") ? Key::F : Key::G;
            input().onKeyStateChanged(static_cast<u16>(key), true);
            input().onKeyStateChanged(static_cast<u16>(key), false);
        }
        if (f == 190u && has("-cast") && has("-end")) {
            input().onKeyStateChanged(static_cast<u16>(Key::R), true);
            input().onKeyStateChanged(static_cast<u16>(Key::R), false);
        }
        if (f == 40u && has("-follow")) {
            input().onKeyStateChanged(static_cast<u16>(Key::J), true);
            input().onKeyStateChanged(static_cast<u16>(Key::J), false);
        }
        if (has("-walklate")) {
            if (f == 200u) input().onKeyStateChanged(static_cast<u16>(Key::W), true);
            if (f == 230u) input().onKeyStateChanged(static_cast<u16>(Key::W), false);
        } else if (has("-walk") && f == 44u) {
            input().onKeyStateChanged(static_cast<u16>(Key::W), true);
        }
        if (has("-light") && m_options.smokeFrames > 70u) {
            if (f == m_options.smokeFrames - 60u) input().onMouseButtonChanged(MouseButton::Left, true);
            if (f == m_options.smokeFrames - 58u) input().onMouseButtonChanged(MouseButton::Left, false);
        }
    } else if (m_options.uiPage == "pickup") {
        // Nothing to do: the pose puts an item of the scene under the crosshair and the game ticks.
    } else if (m_options.uiPage == "social") {
        // With --pose before Leif: a blow by the real button, then the bench's
        // outlaw, a round of conversation and a lie, and the page.
        if (f == 5u) input().onMouseButtonChanged(MouseButton::Left, true);
        if (f == 7u) input().onMouseButtonChanged(MouseButton::Left, false);
        if (f == 100u) handleLaboratory(sandbox::LabAction::OutlawHilda);
        if (f == 102u) handleLaboratory(sandbox::LabAction::Gossip);
        if (f == 104u) handleLaboratory(sandbox::LabAction::FalseRumour);
        if (f == 106u) m_playerUi.open(sandbox::UiPage::Social);
    } else {
        if (f == 2u) handleLaboratory(sandbox::LabAction::Teach);
        if (f == 30u) {
            input().onKeyStateChanged(static_cast<u16>(Key::E), true);
            input().onKeyStateChanged(static_cast<u16>(Key::E), false);
        }
    }
}

// v0.6.7C-R1: a script of VillageProbe, through the same input a person uses.
void VillageApp::probeScript() {
    for (const ProbeEvent& e : m_probe.eventsAt(m_frameCounter)) {
        using K = ProbeEvent::Kind;
        const auto button = [&] { return e.code == 0 ? MouseButton::Left : (e.code == 1 ? MouseButton::Right : MouseButton::Middle); };
        switch (e.kind) {
            case K::KeyDown:   input().onKeyStateChanged(e.code, true); break;
            case K::KeyUp:     input().onKeyStateChanged(e.code, false); break;
            case K::MouseDown: input().onMouseButtonChanged(button(), true); break;
            case K::MouseUp:   input().onMouseButtonChanged(button(), false); break;
            case K::Look:      m_camera.setLook(math::radians(e.a), math::radians(e.b)); break;
            case K::Turn:      m_camera.addLook(math::radians(e.a), math::radians(e.b)); break;
            case K::Ability:   (void)m_arcanaGame.equipAbility(static_cast<sandbox::Ability>(e.number), static_cast<u8>(e.frames)); break;
            case K::View:      m_camera.setView(e.number == 1 ? CameraView::ThirdPerson : CameraView::FirstPerson); break;
            case K::Colliders: m_collisionView.setEnabled(e.number != 0); break;
        }
    }
}

// One row of the probe's tick log (v0.6.7C-R2): the simulation as this tick left it.
void VillageApp::probeTick(const CharacterInput& input, const Vec3& upBefore, f32 dt) {
    ProbeTick t{};
    t.tick     = static_cast<u32>(m_totalTicks);
    t.time     = m_simTime;
    t.feet     = m_character->position();
    t.up       = m_character->up();
    t.velocity = m_character->velocity();
    t.gravity  = m_character->gravity();
    const f32 weight = t.gravity.length();
    t.wantedUp = weight > 1.0e-4f ? t.gravity * (-1.0f / weight) : t.up;
    t.upError  = std::acos(std::clamp(Vec3::dot(t.up, t.wantedUp), -1.0f, 1.0f));
    t.turnSpeed = std::acos(std::clamp(Vec3::dot(t.up, upBefore), -1.0f, 1.0f)) / dt;
    const bool own   = m_character->hasPersonalGravity();
    const bool field = (m_character->ambientGravity() - m_physics.config().gravity * m_character->config().gravityScale).lengthSquared() > 1.0e-6f;
    t.source = own ? 'p' : (field ? 'f' : 'w');
    const arcana::ArcanaWorld::FieldInfluence influence = m_arcanaGame.arcana().fieldInfluenceAt(m_character->center());
    t.fieldSerial = influence.serial;
    t.fields      = influence.fields;
    t.fieldDepth  = influence.depth;
    t.fieldWeight = influence.weight;
    t.grounded        = m_character->isGrounded();
    t.weightless      = m_character->isWeightless();
    t.aligned         = m_character->isAlignedToGravity();
    t.reoriented      = m_character->events().reoriented;
    t.reorientBlocked = m_character->events().reorientBlocked;
    t.crushed         = m_character->events().crushed;
    t.landed          = m_character->events().landed;
    t.landingSpeed    = m_character->events().landingSpeed;
    t.groundNormal    = t.grounded ? m_character->groundNormal() : Vec3::zero();
    t.ground          = t.grounded ? std::string{m_arcanaGame.bodyName(m_character->groundBody())} : std::string{};
    t.eye        = t.feet + t.up * std::max(m_character->height() - 0.16f, 0.3f);
    t.cameraEye  = m_camera.pose().position;
    t.cameraLook = m_camera.lookDirection();
    t.cameraUp   = m_camera.up();
    t.yaw        = m_camera.yaw();
    t.pitch      = m_camera.pitch();
    t.move       = input.move;
    t.jump       = input.jumpPressed;
    t.crouch     = input.crouch;
    t.moveState  = static_cast<u8>(m_character->moveState());
    t.health     = m_arcanaGame.rpg().resource(m_arcanaGame.player(), rpg::Resource::Health);
    m_probe.recordTick(t);
}

// One row of the probe's log: the frame as it is about to be drawn.
void VillageApp::probeRecord(const CharacterCameraPose& pose) {
    const sandbox::ArcanaGame& game = m_arcanaGame;
    ProbeSample s{};
    s.frame      = m_frameCounter;
    s.time       = m_simTime;
    s.alpha      = m_renderAlpha;
    s.ticks      = m_ticksThisFrame;
    s.feet       = m_character->position();
    s.up         = m_character->up();
    s.velocity   = m_character->velocity();
    s.gravity    = m_character->gravity();
    s.grounded   = m_character->isGrounded();
    s.weightless = m_character->isWeightless();
    s.aligned    = m_character->isAlignedToGravity();
    s.personal   = m_character->hasPersonalGravity();
    s.field      = (m_character->ambientGravity() - m_physics.config().gravity * m_character->config().gravityScale).lengthSquared() > 1.0e-6f;
    s.reoriented      = m_character->events().reoriented;
    s.reorientBlocked = m_character->events().reorientBlocked;
    s.crushed         = m_character->events().crushed;
    s.eye        = pose.position;
    s.look       = m_camera.lookDirection();
    s.cameraUp   = m_camera.up();
    s.frameDt    = m_probe.frameDt(m_frameCounter);
    s.health     = game.rpg().resource(game.player(), rpg::Resource::Health);
    const combat::SwordFighter& sword = game.fighter();
    s.bladeValid = sword.hasSolidPose();
    std::array<Capsule, 2> solids{};
    if (s.bladeValid) {
        s.bladeStatus   = sword.solid().status();
        s.bladeSnapped  = sword.solid().snapped();
        s.bladeReported = sword.solid().penetration();
        s.blade         = sword.renderPose(m_renderAlpha);
        solids          = sword.solid().solids(s.blade);
    }
    m_probe.measure(s, m_manifest, m_physics, m_character->queryFilter(), sword.solid().shape(), solids);
    m_probe.record(s);
}

void VillageApp::handleLaboratory(sandbox::LabAction action) {
    using L = sandbox::LabAction;
    // What the laboratory did is said where the game's messages are: the menu
    // that asked for it has closed, and the panel of F1 is closed by default.
    auto say = [this](std::string text) {
        m_status      = std::move(text);
        m_statusTimer = 3.5f;
    };
    auto travel = [&](const Vec3& feet, f32 yawDeg, f32 pitchDeg, std::string_view where) {
        respawnAt(feet, yawDeg, pitchDeg, true);
        say(std::format("laboratório: {}", where));
    };
    auto onOff = [](bool on) { return on ? "ligado" : "desligado"; };
    switch (action) {
    case L::None: return;
    case L::Gate: travel({0.0f, 0.05f, -24.0f}, 0.0f, 3.0f, "entrada do vilarejo"); break;
    case L::Square: travel({0.0f, 0.05f, -9.5f}, 0.0f, 2.0f, "praça central"); break;
    case L::Longhouse: travel({0.0f, 2.25f, 39.2f}, 0.0f, 2.0f, "salão nórdico"); break;
    case L::Arena: travel({46.0f, 2.45f, 4.55f}, 0.0f, 4.0f, "arena de combate (alvos e emissores)"); break;
    case L::Circle: travel({36.0f, 2.45f, 0.0f}, 90.0f, 2.0f, "Círculo Rúnico"); break;
    case L::Elements: travel({41.0f, 2.45f, 29.0f}, 90.0f, 4.0f, "área de Elementos"); break;
    case L::Progression: travel({57.6f, 2.45f, 0.0f}, 90.0f, 2.0f, "bancada de Progressão (E usa a estação na mira)"); break;
    case L::Forge: travel({-7.2f, 0.05f, -8.2f}, -90.0f, 24.0f, "forja: armas e armaduras no chão (E pega o item na mira)"); break;
    case L::Market: travel({7.6f, 0.05f, -2.8f}, 0.0f, 26.0f, "mercado: consumíveis no chão (E pega o item na mira)"); break;
    // The game says what these two did.
    case L::ItemKit: m_arcanaGame.giveBenchKit(); break;
    case L::Study: (void)m_arcanaGame.studyLegacy(); break;
    case L::Blow: m_arcanaGame.benchBlow(); break;
    // v0.6.5: the social yard and its bench (SocialBench says what each did).
    case L::SocialYard: travel({56.0f, 2.45f, -41.0f}, 180.0f, 4.0f, "pátio social (E conversa com a pessoa na mira; F10: estado social)"); break;
    // v0.6.6: the Collision Integrity Lab (sandbox/src/lab) says what each did.
    case L::CollisionBench:
        travel(m_collisionLab.arrival(), sandbox::CollisionLab::kArrivalYawDeg, sandbox::CollisionLab::kArrivalPitchDeg,
               "bancada de colisão: portas à frente, mecanismo e colisores atrás delas (F3 mostra juntas e sensores; F10 opera)");
        break;
    // v0.6.7A: the blade bench (sandbox/src/lab/BladeLab).
    case L::BladeBench:
        m_bladeStation = 0;
        travel(m_bladeLab.arrival(), sandbox::BladeLab::kArrivalYawDeg, sandbox::BladeLab::kArrivalPitchDeg,
               "bancada da lâmina: sete estações em fila (F10: próxima estação; F3 mostra o que a espada faz)");
        break;
    case L::BladeStation: {
        const auto station = static_cast<sandbox::BladeLab::Station>(m_bladeStation % sandbox::BladeLab::kStations);
        m_bladeStation     = (m_bladeStation + 1u) % static_cast<u32>(sandbox::BladeLab::kStations);
        travel(m_bladeLab.stand(station), 0.0f, 4.0f, std::format("lâmina: {} (ataque leve, forte e defesa; ande e gire junto ao obstáculo)",
                                                                 sandbox::BladeLab::stationName(station)));
        break;
    }
    case L::BladeReset:
        m_bladeLab.reset(m_physics);
        say("bancada da lâmina: portas, alvos e objetos de volta ao lugar");
        break;
    // v0.6.7B: the gravity bench (sandbox/src/lab/GravityLab) and the player's own gravity.
    case L::GravityBench:
        m_gravityStation = 1;
        travel(m_gravityLab.arrival(), sandbox::GravityLab::kArrivalYawDeg, sandbox::GravityLab::kArrivalPitchDeg,
               m_arcanaGame.equipAbility(sandbox::Ability::Reorientation)
                   ? "bancada de gravidade: Reorientação equipada (F conjura na superfície da mira, R encerra). G e H: o mesmo sem custo, de bancada"
                   : "bancada de gravidade: G manda a gravidade para a superfície na mira, H devolve a do mundo (este perfil não conhece a Reorientação)");
        break;
    case L::GravityStation: {
        const auto station = static_cast<sandbox::GravityLab::Station>(m_gravityStation % sandbox::GravityLab::kStations);
        m_gravityStation   = (m_gravityStation + 1u) % static_cast<u32>(sandbox::GravityLab::kStations);
        travel(m_gravityLab.stand(station), sandbox::GravityLab::standYawDeg(station), 2.0f,
               std::format("gravidade: {}", sandbox::GravityLab::stationName(station)));
        break;
    }
    case L::GravityAim: {
        (void)m_arcanaGame.endReorientation(); // the bench takes the player's gravity: the spell lets go of it first
        const sandbox::AimFrame aim = aimFrame();
        if (m_gravityLab.aimAtSurface(m_physics, *m_character, aim.eye, aim.direction)) {
            say(std::format("gravidade própria: {} · {:.1f} g (H devolve a do mundo)", sandbox::GravityLab::directionName(m_gravityLab.down()), m_gravityLab.strength()));
        } else {
            say("gravidade: nenhuma superfície na mira");
        }
        break;
    }
    case L::GravityRelease:
        (void)m_arcanaGame.endReorientation(); // H is "back to the world's gravity", whoever had changed it
        m_gravityLab.release(*m_character);
        say("gravidade: a do mundo");
        break;
    case L::GravityStrength:
        (void)m_arcanaGame.endReorientation();
        m_gravityLab.nextStrength(*m_character);
        say(std::format("gravidade própria: {:.1f} g, para {}", m_gravityLab.strength(), sandbox::GravityLab::directionName(m_gravityLab.down())));
        break;
    case L::GravitySurface: {
        const bool on = m_gravityLab.mode() != sandbox::GravityLab::Mode::Surface;
        (void)m_arcanaGame.endReorientation();
        m_gravityLab.setSurfaceMode(*m_character, on);
        say(on ? "gravidade segue o chão: LIGADA (ande por rampas e curvas: o que você pisa é o seu chão)"
               : "gravidade segue o chão: DESLIGADA (fica a que você tinha; H devolve a do mundo)");
        break;
    }
    case L::GravitySequence: {
        const bool on = m_gravityLab.mode() != sandbox::GravityLab::Mode::Sequence;
        (void)m_arcanaGame.endReorientation();
        m_gravityLab.setSequence(*m_character, on);
        say(on ? "gravidade em sequência: muda sozinha a cada 2,5 s (H encerra)" : "gravidade em sequência: encerrada (fica a que você tinha)");
        break;
    }
    case L::GravityReset:
        m_gravityLab.reset(m_physics);
        say("bancada de gravidade: alvos e caixotes de volta ao lugar");
        break;
    case L::BladeSolid: {
        bool& solid = m_arcanaGame.fighter().config().solidBlade;
        solid       = !solid;
        say(solid ? "espada sólida: LIGADA (para no que encontra, não atravessa)"
                  : "espada sólida: DESLIGADA, só para comparar (como até a v0.6.6: atravessa o que houver)");
        break;
    }
    case L::BenchShotSwept:
    case L::BenchShotSubsteps: {
        const bool swept = action == L::BenchShotSwept;
        m_collisionLab.fire(m_physics, swept ? sandbox::CollisionLab::Shot::Swept : sandbox::CollisionLab::Shot::Substeps);
        addCollisionLabVisual(m_collisionLab.lastShot(), Vec4{0.95f, 0.85f, 0.2f, 1.0f});
        say(swept ? "bancada: projétil varrido a 250 m/s contra a placa de 2 cm (deve parar nela)"
                  : "bancada: projétil com subpassos a 250 m/s contra a placa de 2 cm (deve atravessar)");
        break;
    }
    case L::BenchLock:
        m_collisionLab.setDoorLocked(m_physics, !m_collisionLab.doorLocked());
        say(m_collisionLab.doorLocked() ? "bancada: terceira porta trancada" : "bancada: terceira porta destrancada");
        break;
    case L::BenchLever: {
        const bool up = m_collisionLab.leverAngle(m_physics) < 0.0f;
        m_collisionLab.throwLever(m_physics, up);
        say(up ? "bancada: alavanca para cima (a grade sobe)" : "bancada: alavanca para baixo (a grade desce)");
        break;
    }
    case L::SocialPage: m_playerUi.open(sandbox::UiPage::Social); break;
    case L::Gossip: say(sandbox::benchConversationRound(m_arcanaGame.society())); break;
    case L::FalseRumour: say(sandbox::benchFalseRumour(m_arcanaGame.society())); break;
    case L::OutlawHilda: say(sandbox::benchOutlawStrikes(m_arcanaGame.society(), sandbox::person::Hilda)); break;
    case L::OutlawYou: say(sandbox::benchOutlawStrikes(m_arcanaGame.society(), sandbox::kPlayerCharacter)); break;
    case L::ClearSocial: say(sandbox::benchClearRecord(m_arcanaGame.society())); break;
    case L::Teach: case L::Train: case L::Resonance: case L::Vestige: {
        const usize index = static_cast<usize>(action) - static_cast<usize>(L::Teach);
        if (index < m_arcanaGame.stations().size()) {
            const Vec3 top = m_arcanaGame.stations()[index].top;
            travel({top.x, 2.45f, top.z - 2.8f}, 0.0f, 12.0f, "diante da estação (E usa a estação na mira)");
        }
        break;
    }
    // The bench commands are taken by the next tick, and the game says what they did.
    case L::Heal: m_labCommands.benchHeal = true; break;
    case L::Restore: m_labCommands.benchRestore = true; break;
    case L::Drain: m_labCommands.benchDrain = true; break;
    case L::Reset: m_labCommands.resetExperiment = true; break;
    case L::Bench: m_arcanaGame.setProfile(sandbox::Profile::Bench); break;
    case L::Novice: m_arcanaGame.setProfile(sandbox::Profile::Novice); break;
    case L::Veteran: m_arcanaGame.setProfile(sandbox::Profile::Veteran); break;
    case L::Build: m_labCommands.benchNextBuild = true; break;
    case L::Effect: m_labCommands.benchNextEffect = true; break;
    case L::Emitter: m_labCommands.benchNextEmitterMode = true; break;
    case L::Reload:
        if (reloadVillageScene(false)) {
            say("cenário recarregado do disco");
        } else {
            say("ERRO: o cenário não foi recarregado");
            AGI_LOG_ERROR("Laboratory reload failed");
        }
        break;
    case L::Save: saveProgression(); saveInventoryFile(); saveSocialFile(); break;
    case L::Load: loadProgression(); loadInventoryFile(); loadSocialFile(); break;
    case L::Barrel: spawnDynamicArchetypeAtAim("barrel"); break;
    case L::Crate: spawnDynamicArchetypeAtAim("crate"); break;
    case L::Stool: spawnDynamicArchetypeAtAim("stool"); break;
    case L::Gravity: cycleGravity(); break;
    case L::Launch:
        m_character->addImpulse(m_character->up() * (m_character->config().mass * 9.0f));
        say("impulso externo: 9 m/s para cima");
        break;
    case L::Slow:
        m_timeScale = m_timeScale < 1.0f ? 1.0f : 0.25f;
        say(m_timeScale < 1.0f ? "câmera lenta (0,25x)" : "tempo normal");
        break;
    case L::Fov: {
        CharacterCameraConfig& cam = m_camera.config();
        cam.firstPersonFov = math::radians(cam.firstPersonFov > math::radians(95.0f) ? 60.0f : math::degrees(cam.firstPersonFov) + 10.0f);
        say(std::format("campo de visão em primeira pessoa: {:.0f} graus", math::degrees(cam.firstPersonFov)));
        break;
    }
    case L::Sensitivity:
        m_look.mouseSensitivity = m_look.mouseSensitivity > 0.002f ? 0.0007f : m_look.mouseSensitivity * 1.3f;
        say(std::format("sensibilidade do mouse: {:.2f} mrad por contagem", m_look.mouseSensitivity * 1000.0f));
        break;
    case L::Invert:
        m_look.invertMouseY = !m_look.invertMouseY;
        m_look.invertPadY   = m_look.invertMouseY;
        say(m_look.invertMouseY ? "câmera Y invertida" : "câmera Y normal");
        break;
    case L::Bob:
        m_camera.config().headBob = !m_camera.config().headBob;
        say(std::format("oscilação ao caminhar: {}", onOff(m_camera.config().headBob)));
        break;
    case L::Shoulder:
        m_camera.toggleShoulder();
        say("ombro da câmera trocado (terceira pessoa)");
        break;
    case L::FrameCap:
        m_frameCap = m_frameCap == 0u ? 60u : (m_frameCap == 60u ? 120u : 0u);
        say(m_frameCap == 0u ? "limite de FPS: livre" : std::format("limite de FPS: {}", m_frameCap));
        break;
    case L::Vsync:
        device().setVSync(!device().isVSyncEnabled());
        say(std::format("VSync {}", onOff(device().isVSyncEnabled())));
        break;
    case L::Culling:
        renderer().setFrustumCullingEnabled(!renderer().isFrustumCullingEnabled());
        say(std::format("frustum culling: {}", onOff(renderer().isFrustumCullingEnabled())));
        break;
    case L::Colliders:
        m_collisionView.setEnabled(!m_collisionView.enabled());
        say(m_collisionView.enabled() ? "colisores físicos: visíveis (F1 nomeia o da mira e o que bloqueou)" : "colisores físicos: ocultos");
        break;
    case L::Quit: window().requestClose(); break;
    }
}

// A step every stride the feet cover on the ground, by what is under them: boards (anything of
// wood: floors, the landing), stone, or the valley's earth. Read after the physics step.
void VillageApp::footsteps(f32 dt) {
    if (m_options.lab || !m_character || !m_character->isGrounded()) {
        m_strideLeft = std::min(m_strideLeft, 0.25f); // the first step after landing comes soon
        return;
    }
    Vec3 v = m_character->velocity() - m_character->groundVelocity();
    v.y = 0.0f;
    const f32 speed = v.length();
    if (speed < 0.4f) {
        return;
    }
    m_strideLeft -= speed * dt;
    if (m_strideLeft > 0.0f) {
        return;
    }
    m_strideLeft += 0.5f + 0.14f * speed; // longer strides when running
    ValleyAmbience::Surface surface = ValleyAmbience::Surface::Earth;
    if (const RigidBody* ground = m_physics.getBody(m_character->groundBody())) {
        const auto info = std::find_if(m_bodyInfos.begin(), m_bodyInfos.end(),
                                       [&](const SceneBodyInfo& i) { return i.body == m_character->groundBody(); });
        const bool terrain = info != m_bodyInfos.end() && info->name.rfind("terrain", 0) == 0;
        if (!terrain) {
            surface = ground->material.substance == Substance::Wood ? ValleyAmbience::Surface::Wood : ValleyAmbience::Surface::Stone;
        }
    }
    m_ambience.step(surface, std::clamp(speed / 4.5f, 0.35f, 1.0f) * (m_crouchToggled ? 0.5f : 1.0f));
}

void VillageApp::simulate(f32 frameDt) {
    m_ticksThisFrame = 0;
    if (m_paused || m_playerUi.paused() || m_uiConsumed || !std::isfinite(frameDt)) {
        m_accumulator=0;
        return;
    }
    m_accumulator += std::clamp(frameDt, 0.0f, 0.1f) * m_timeScale;
    while (m_accumulator >= kFixedDt && m_ticksThisFrame < kMaxTicksFrame) {
        tick(kFixedDt);
        m_accumulator -= kFixedDt;
        ++m_ticksThisFrame;
    }
    if (m_accumulator > kFixedDt) {
        m_accumulator = 0.0f;
    }
}

void VillageApp::tick(f32 dt) {
    if (!m_startupPlayable) {
        // The first fixed tick that runs the player's input: the game is playable from here.
        m_startupPlayable = true;
        StartupTrace::mark("first playable tick (player input runs)");
    }
    capturePreviousPoses();
    m_previous = m_current;

    // Arcana and the sword first: what they apply (forces, gravity, the
    // character's abilities) is what the character and the physics step then use.
    const auto tArcana = Clock::now();
    sandbox::PlayerCommands commands = gatherArcanaCommands();
    if (m_input.consumePress(Push, kPressWindow) && m_gameplayInput) {
        if (m_arcanaGame.isHolding()) {
            commands.throwObject = true;
        } else {
            pushAimedBody();
        }
    }
    // v0.6.7B: the gravity bench first (its zones are fields the game's tick
    // then applies; the player's own gravity is what the character then feels).
    // v0.6.7C: one writer of the player's own gravity at a time. A
    // reorientation cast while the bench had it takes it from the bench.
    if (m_arcanaGame.isReoriented() && m_gravityLab.mode() != sandbox::GravityLab::Mode::World) {
        m_gravityLab.release(*m_character);
    }
    gravityCommands();
    m_gravityLab.tick(&m_arcanaGame.arcana(), *m_character, dt);
    m_arcanaGame.tick(commands, aimFrame(), *m_character, dt);
    m_bladeStops   += m_arcanaGame.fighter().events().bladeStopped ? 1u : 0u;
    m_bladeStrikes += static_cast<u32>(m_arcanaGame.fighter().hits().size());
    const f64 arcanaUs = elapsedUs(tArcana);
    m_arcanaUsAccum += arcanaUs;
    m_totalArcanaUs += arcanaUs;

    const CharacterInput in = gatherCharacterInput();
    const Vec3 upBefore     = m_character->up();
    const auto t0           = Clock::now();
    m_character->update(in, dt);
    const f64 characterUs = elapsedUs(t0);
    m_characterUsAccum += characterUs;
    m_totalCharacterUs += characterUs;
    const bool teleported = m_character->events().teleported;

    m_collisionLab.tick(m_physics, dt); // v0.6.6: the bench's mechanisms and counters; a handful of reads when idle
    const auto t1 = Clock::now();
    m_physics.stepFixed(dt);
    footsteps(dt);
    const f64 physicsUs = elapsedUs(t1);
    m_physicsUsAccum += physicsUs;
    m_totalPhysicsUs += physicsUs;
    // v0.6.7A: the solid sword, for the world as this tick left it.
    const auto tLate = Clock::now();
    m_arcanaGame.lateTick(*m_character, dt);
    const f64 lateUs = elapsedUs(tLate);
    m_arcanaUsAccum += lateUs;
    m_totalArcanaUs += lateUs;
    m_simTime += dt;
    ++m_ticksAccum;
    ++m_totalTicks;
    if (m_probe.active()) probeTick(in, upBefore, dt);

    m_current      = snapshot();
    m_maxSpeedSeen = std::max(m_maxSpeedSeen, m_current.velocity.length());
    if (teleported) {
        m_previous = m_current;
        m_camera.snap();
    }
    // At the gravity bench a fall hurts as it does anywhere (it is the same
    // rule, in every direction), and health comes back by itself: the bench
    // is for trying gravity, not for dying of it.
    if (m_gravityBenchAge == 0.0f && !m_arcanaGame.isDefeated()) {
        m_arcanaGame.rpg().restore(m_arcanaGame.player(), rpg::Resource::Health, 40.0f * dt);
    }
    // Out of the world, which since v0.6.7B has no "below" of its own: the
    // player can fall towards any side. Back to the gravity bench if that is
    // where it fell from, to the village's entrance otherwise.
    m_gravityBenchAge = m_gravityLab.contains(m_character->center()) ? 0.0f : std::min(m_gravityBenchAge + dt, 1.0e9f);
    const Vec3 where  = m_character->position();
    if (where.y < -25.0f || where.y > 320.0f || std::fabs(where.x) > 420.0f || std::fabs(where.z) > 420.0f) {
        if (m_gravityBenchAge < 30.0f) {
            respawnAt(m_gravityLab.arrival(), sandbox::GravityLab::kArrivalYawDeg, sandbox::GravityLab::kArrivalPitchDeg, true);
            m_status = "saiu dos limites: de volta à bancada de gravidade, com a gravidade do mundo";
        } else {
            respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), false);
            if (m_options.lab) m_status = "saiu dos limites: respawn";
        }
        m_statusTimer = 3.5f;
    }
}

// The keys of the player's own gravity (v0.6.7B): one press, one tick, like
// every other command of the game. They do what the laboratory's rows do.
void VillageApp::gravityCommands() {
    if (!m_options.arcanaDemo.empty()) {
        return; // the historical bindings have other uses for these letters
    }
    auto pressed = [this](Action action) { return m_input.consumePress(action, kPressWindow) && m_gameplayInput && !m_arcanaGame.isDefeated(); };
    if (pressed(GravityAim)) handleLaboratory(sandbox::LabAction::GravityAim);
    if (pressed(GravityRelease)) handleLaboratory(sandbox::LabAction::GravityRelease);
    if (pressed(GravityStrength)) handleLaboratory(sandbox::LabAction::GravityStrength);
    if (pressed(GravitySurface)) handleLaboratory(sandbox::LabAction::GravitySurface);
}

CharacterInput VillageApp::gatherCharacterInput() {
    CharacterInput in{};
    if (!m_gameplayInput || m_arcanaGame.isDefeated()) {
        // Defeated: no orders reach the character until the experiment is
        // reset. A jump pressed meanwhile is taken, not kept for later.
        (void)m_input.consumePress(Jump, 0.15f);
        return in;
    }
    const f32 x   = m_input.axis(MoveX);
    const f32 y   = m_input.axis(MoveY);
    Vec3 move     = m_camera.moveRight() * x + m_camera.moveForward() * y;
    const f32 len = move.length();
    if (len > 1.0f) {
        move = move / len;
    }
    if (len < 0.15f) {
        m_sprintToggled = false;
    }
    const bool forwards = m_camera.view() == CameraView::ThirdPerson || y > 0.3f;
    in.move        = move;
    in.facing      = m_camera.lookDirection(); // which way to roll over when gravity reverses exactly: what is ahead stays ahead
    in.sprint      = (m_input.isDown(Sprint) || m_sprintToggled) && forwards && m_arcanaGame.canSprint();
    in.crouch      = m_input.isDown(CrouchHold) || m_crouchToggled;
    in.jumpHeld    = m_input.isDown(Jump);
    in.jumpPressed = m_input.consumePress(Jump, 0.15f);
    return in;
}

VillageApp::CharacterSnapshot VillageApp::snapshot() const {
    CharacterSnapshot s{};
    s.feet        = m_character->position() + m_character->up() * m_character->stepSmoothingOffset();
    s.velocity    = m_character->velocity();
    s.ownVelocity = m_character->relativeVelocity();
    s.up          = m_character->up();
    s.height      = m_character->height();
    s.crouching   = m_character->isCrouching();
    s.grounded    = m_character->isGrounded();
    s.sprinting   = m_character->moveState() == CharacterMoveState::Sprinting;
    s.dodging     = m_character->isDodging();
    s.dodge       = m_character->dodgeProgress();
    return s;
}

void VillageApp::capturePreviousPoses() {
    const usize slots = m_physics.bodyStore().slotCount();
    if (m_previousPoses.size() < slots) {
        m_previousPoses.resize(slots);
    }
    const std::span<const RigidBody> bodies = m_physics.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const RigidBody& b = bodies[i];
        if (b.type == BodyType::Static || b.isSleeping) {
            continue;
        }
        const BodyHandle handle       = m_physics.bodyHandleAt(i);
        m_previousPoses[handle.index] = PreviousBodyPose{b.position, b.rotation, handle.generation};
    }
}

// ---------------------------------------------------------------------------
// v0.6.6: the Collision Integrity Lab
// ---------------------------------------------------------------------------
namespace {

// Where the bench stands: its own platform, 160 m north of the gate and 40 m
// up, clear of the terrain, of every route the level tests walk and of
// anything the scene places.
constexpr Vec3 kCollisionLabOrigin{0.0f, 40.0f, -160.0f};
constexpr Vec3 kBladeLabOrigin{60.0f, 40.0f, -160.0f};
// The gravity bench (v0.6.7B): 100 m long, south of the other two and well
// clear of them (its floor reaches from z = -260 to -228, theirs end at -172).
constexpr Vec3 kGravityLabOrigin{0.0f, 40.0f, -250.0f};

// A hull as a mesh: each face a fan, both ways round so the winding does not matter.
[[nodiscard]] MeshData hullMeshData(const ConvexHull& hull) {
    MeshData data;
    for (const HullFace& face : hull.faces) {
        const u32 base = static_cast<u32>(data.vertices.size());
        for (u16 i = 0; i < face.count; ++i) {
            Vertex v{};
            v.position = hull.vertices[hull.faceVertices[face.first + i]];
            v.normal   = face.normal;
            data.vertices.push_back(v);
        }
        for (u16 i = 1; i + 1 < face.count; ++i) {
            for (const u32 index : {base, base + i, base + i + 1u, base, base + i + 1u, base + i}) {
                data.indices.push_back(index);
            }
        }
    }
    return data;
}

} // namespace

// The mesh a collider of the bench is drawn with. Capsules and hulls are made
// once and found again by the order the bench asks for them, which is the
// same at every reload.
std::shared_ptr<Mesh> VillageApp::collisionLabMesh(const Collider& collider) {
    if (collider.type == ColliderType::Box) {
        return m_cubeMesh;
    }
    if (collider.type == ColliderType::Sphere) {
        return m_sphereMesh;
    }
    const usize slot = m_labMeshCursor++;
    if (slot < m_labMeshes.size() && m_labMeshes[slot]) {
        return m_labMeshes[slot];
    }
    MeshData data;
    if (collider.type == ColliderType::Capsule) {
        data = Primitives::buildCapsuleData(collider.radius, collider.capsuleHalfHeight());
    } else if (const ConvexHull* hull = CollisionShapes::hull(collider)) {
        data = hullMeshData(*hull);
    }
    auto mesh = std::make_shared<Mesh>();
    if (data.vertices.empty() || !mesh->upload(device(), data)) {
        mesh = m_cubeMesh; // drawn as its box rather than not at all
    }
    if (m_labMeshes.size() <= slot) {
        m_labMeshes.resize(slot + 1u);
    }
    m_labMeshes[slot] = mesh;
    return mesh;
}

// Something to draw a body of the bench with: one entity for a convex
// collider, one per child for a compound. A body that moves is followed like
// every other dynamic visual of the village.
void VillageApp::addCollisionLabVisual(BodyHandle bodyHandle, const Vec4& color, bool castsShadow) {
    const RigidBody* body = m_physics.getBody(bodyHandle);
    if (body == nullptr) {
        return;
    }
    DynamicVisualLink link{};
    link.name = "collision_lab";
    link.body = bodyHandle;
    const auto part = [&](const Collider& collider, const Vec3& localPosition, const Quat& localRotation) {
        const std::shared_ptr<Mesh> mesh = collisionLabMesh(collider);
        Vec3 scale{1.0f, 1.0f, 1.0f};
        if (collider.type == ColliderType::Box || mesh == m_cubeMesh) {
            scale = collider.halfExtents * 2.0f;
        } else if (collider.type == ColliderType::Sphere) {
            scale = Vec3{2.0f * collider.radius};
        }
        const EntityHandle handle = m_scene.createEntity();
        if (Entity* e = m_scene.get(handle)) {
            e->mesh               = mesh;
            e->material.baseColor = color;
            e->castsShadow        = castsShadow;
            e->transform.position = body->position + body->rotation.rotate(localPosition);
            e->transform.rotation = body->rotation * localRotation;
            e->transform.scale    = scale;
        }
        link.parts.push_back({handle, localPosition, localRotation, scale});
    };
    if (const CompoundShape* compound = CollisionShapes::compound(body->collider)) {
        for (const CompoundChild& child : compound->children) {
            part(child.collider, child.position, child.rotation);
        }
    } else {
        part(body->collider, Vec3::zero(), Quat::identity());
    }
    if (body->type != BodyType::Static) {
        m_dynamicLinks.push_back(std::move(link));
    }
}

void VillageApp::buildCollisionLab() {
    m_labMeshCursor = 0;
    m_collisionLab.build(m_physics, kCollisionLabOrigin + labOffset());
    for (const BodyHandle handle : m_collisionLab.bodies()) {
        const RigidBody* body = m_physics.getBody(handle);
        if (body == nullptr) {
            continue;
        }
        Vec4 color{0.56f, 0.56f, 0.60f, 1.0f}; // stone: what does not move
        if (body->type == BodyType::Dynamic) {
            const bool barrier = (body->filter.categoryBits & kBarrierCollisionCategory) != 0u;
            const bool flesh   = handle == m_collisionLab.openDummy() || handle == m_collisionLab.hiddenDummy();
            color = barrier ? Vec4{0.42f, 0.27f, 0.15f, 1.0f} : flesh ? Vec4{0.82f, 0.56f, 0.50f, 1.0f} : Vec4{0.66f, 0.48f, 0.28f, 1.0f};
        }
        addCollisionLabVisual(handle, color);
    }
}

// The blade bench (v0.6.7A): 60 m east of the collision bench, on a platform
// of its own. Drawn like it: stone grey for what stands still, wood for what
// moves, flesh for the dummies, a darker wood for the leaves of the doors.
void VillageApp::buildBladeLab() {
    m_bladeLab.build(m_physics, kBladeLabOrigin + labOffset());
    for (const BodyHandle handle : m_bladeLab.bodies()) {
        const RigidBody* body = m_physics.getBody(handle);
        if (body == nullptr) {
            continue;
        }
        Vec4 color{0.56f, 0.56f, 0.60f, 1.0f};
        if (body->type == BodyType::Dynamic) {
            const bool barrier = (body->filter.categoryBits & kBarrierCollisionCategory) != 0u;
            const bool stone   = body->mass > 300.0f;
            color = m_bladeLab.isDummy(handle) ? Vec4{0.82f, 0.56f, 0.50f, 1.0f}
                  : barrier ? Vec4{0.42f, 0.27f, 0.15f, 1.0f}
                  : stone ? Vec4{0.40f, 0.42f, 0.46f, 1.0f} : Vec4{0.66f, 0.48f, 0.28f, 1.0f};
        }
        addCollisionLabVisual(handle, color);
    }
}

// The gravity bench (v0.6.7B). Every body is drawn with the colour the
// bench gives it: the six surfaces of the hall differ, so whoever stands on
// one always knows which it is.
void VillageApp::buildGravityLab() {
    m_gravityLab.build(m_physics, kGravityLabOrigin + labOffset());
    for (const BodyHandle handle : m_gravityLab.bodies()) {
        // What stands still casts no shadow: the hall is a closed room and the
        // renderer has one light, the sun. With its walls and ceiling casting,
        // everything inside would be drawn in their shadow.
        const RigidBody* body = m_physics.getBody(handle);
        addCollisionLabVisual(handle, m_gravityLab.tint(handle), body != nullptr && body->type != BodyType::Static);
    }
}

void VillageApp::syncAndInterpolateDynamicVisuals(f32 alpha) {
    bool gone = false;
    for (const DynamicVisualLink& link : m_dynamicLinks) {
        const RigidBody* body = m_physics.getBody(link.body);
        if (body == nullptr) {
            // v0.6.4: the body was removed (an item was picked up): what drew it goes with it.
            for (const DynamicVisualLink::PartOffset& part : link.parts) {
                m_scene.destroyEntity(part.entity);
            }
            gone = true;
            continue;
        }
        Vec3 interpPos = body->position;
        Quat interpRot = body->rotation;
        if (!body->isSleeping &&
            link.body.index < m_previousPoses.size() &&
            m_previousPoses[link.body.index].generation == link.body.generation) {
            const PreviousBodyPose& prev = m_previousPoses[link.body.index];
            interpPos = prev.position + (body->position - prev.position) * alpha;
            interpRot = Quat::slerp(prev.rotation, body->rotation, alpha);
        }
        // v0.6.2: a body of ice is drawn as much as is left of it, and not at
        // all once it has melted away (its body is parked until a reset).
        const f32 left   = m_arcanaGame.elements().massFraction(link.body);
        const f32 shrink = left >= 1.0f ? 1.0f : std::cbrt(std::max(left, 0.0f));
        for (const DynamicVisualLink::PartOffset& part : link.parts) {
            Entity* entity = m_scene.get(part.entity);
            if (entity == nullptr) {
                continue;
            }
            entity->visible            = left > 0.0f;
            entity->transform.position = interpPos + interpRot.rotate(part.localPosition * shrink);
            entity->transform.rotation = (interpRot * part.localRotation).normalized();
            entity->transform.scale    = part.worldScale * shrink;
        }
    }
    if (gone) {
        std::erase_if(m_dynamicLinks, [this](const DynamicVisualLink& link) { return !m_physics.isAlive(link.body); });
    }
}

void VillageApp::updateCharacterVisual(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt) {
    const f32 blend = 1.0f - std::exp(-14.0f * std::max(dt, 0.0f));
    m_visualHeight += (m_current.height - m_visualHeight) * blend;
    // v0.6.7B: the body stands along its own up, facing by an angle of the view's frame.
    const Quat facing  = m_camera.bodyOrientation();
    const Vec3 forward = facing.rotate({0.0f, 0.0f, 1.0f});
    if (Entity* e = m_scene.get(m_bodyEntity)) {
        e->visible            = pose.characterVisible;
        e->transform.position = target.feetPosition + target.up * (0.5f * m_visualHeight);
        e->transform.rotation = facing;
        e->transform.scale    = {1.0f, m_visualHeight / 1.8f, 1.0f};
    }
    if (Entity* e = m_scene.get(m_visorEntity)) {
        e->visible            = pose.characterVisible;
        e->transform.position = target.feetPosition + target.up * (m_visualHeight - 0.27f) + forward * 0.26f;
        e->transform.rotation = facing;
        e->transform.scale    = {0.40f, 0.12f, 0.24f};
    }
}

// The commands of one tick. Each press is consumed by exactly one tick,
// whatever the frame rate; a frame with no tick keeps it for the next one.
sandbox::PlayerCommands VillageApp::gatherArcanaCommands() {
    sandbox::PlayerCommands c=m_labCommands;
    m_labCommands={};
    auto pressed = [this](Action action) { return m_input.consumePress(action, kPressWindow) && m_gameplayInput; };
    c.lightAttack     = pressed(LightAttack);
    c.heavyAttack     = pressed(HeavyAttack);
    c.cast            = pressed(CastArcana);
    c.endEffect       = pressed(EndArcana);
    c.nextAbility     = pressed(NextAbility);
    c.nextElement     = pressed(NextElement);
    c.benchNextEmitterMode |= pressed(BenchEmitter);
    c.nextVariant     = pressed(NextVariant);
    c.nextSword       = pressed(NextSword);
    c.resetExperiment |= pressed(ResetArcana);
    c.benchHeal       |= pressed(BenchHeal);
    c.benchRestore    |= pressed(BenchRestore);
    c.benchDrain      |= pressed(BenchDrain);
    c.benchNextBuild  |= pressed(BenchBuild);
    c.benchNextEffect |= pressed(BenchEffect);
    if (pressed(UseStation)) {
        if (!m_options.arcanaDemo.empty() || m_arcanaGame.aimedStation()) c.useStation=true;
        else if (m_arcanaGame.isHolding()) c.throwObject=true;
        else if (m_arcanaGame.aimedItem() != inventory::kNoItem) c.takeItem=true; // v0.6.4: the same key picks up
        else if (const auto who=m_arcanaGame.aimedPerson(); who != identity::kNoCharacter) {
            // First Playable: a person with something to say opens a conversation (giving back
            // and healing are choices in it); the yard's persons answer as before (v0.6.5).
            if (!m_arcanaGame.dialogue().available(who) || !m_playerUi.openDialogue(m_arcanaGame, who)) c.interact=true;
        }
        else pushAimedBody();
    }
    c.benchNextProfile = pressed(BenchProfile);
    // v0.6.7D: the dodge goes where the movement keys point now (none: a step back).
    c.dodge = pressed(Dodge);
    if (c.dodge) {
        const Vec3 wish = m_camera.moveRight() * m_input.axis(MoveX) + m_camera.moveForward() * m_input.axis(MoveY);
        c.dodgeDirection = wish.lengthSquared() > 0.04f ? wish : Vec3::zero();
    }
    c.guardHeld       = m_gameplayInput && m_input.isDown(Guard);
    c.rotateYaw       = m_input.axis(RotateYaw);
    c.rotatePitch     = m_input.axis(RotatePitch);
    c.distanceDelta   = m_holdWheel;
    m_holdWheel       = 0.0f;
    return c;
}

// Where the player aims from and at. In first person that is the view. In
// third person the camera is behind a shoulder: the aim goes from the
// character's eye to what the crosshair is on, so both views cast at the same thing.
sandbox::AimFrame VillageApp::aimFrame() const {
    sandbox::AimFrame aim{};
    aim.up          = m_character->up();
    aim.eye         = m_character->position() + aim.up * std::max(m_character->height() - 0.16f, 0.3f);
    aim.yaw         = m_camera.yaw();
    aim.frame       = m_camera.frame(); // v0.6.7B: the yaw is an angle of this frame
    const Vec3 look = m_camera.lookDirection();
    aim.direction   = look;
    // v0.6.7C-R2: three things, each from where it belongs. The eyes and the
    // up are the simulation's (the body, now). The direction is the VIEW's,
    // exactly: what is under the crosshair is what a ray, a cast and the
    // sword are aimed at, also while the view's frame is still on its way to
    // the body's up. (The R1 carried the look to the body's up; with a view
    // that follows the body at its own pace that would aim beside the crosshair.)
    if (m_camera.pose().viewBlend > 0.5f) {
        const Vec3 eye       = m_scene.camera().position();
        const RaycastHit hit = m_physics.raycast(eye, look, 60.0f, m_character->queryFilter());
        const Vec3 to        = (hit.hit ? hit.point : eye + look * 60.0f) - aim.eye;
        if (to.lengthSquared() > 1.0f && Vec3::dot(to.normalized(), look) > 0.3f) {
            aim.direction = to.normalized();
        }
    }
    return aim;
}

void VillageApp::updateArcanaVisuals(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt) {
    sandbox::ArcanaVisuals::View view{};
    view.screenHud = true;
    view.bench     = !m_options.arcanaDemo.empty();
    view.eye         = m_scene.camera().position();
    view.up          = target.up;
    view.feet        = target.feetPosition;
    view.firstPerson = !pose.characterVisible;
    view.forward     = view.firstPerson ? m_camera.lookDirection() : m_arcanaGame.aim().direction;
    Vec3 right       = Vec3::cross(view.up, view.forward);
    right            = right.lengthSquared() > 1.0e-6f ? right.normalized() : Vec3{1.0f, 0.0f, 0.0f};
    if (view.firstPerson) {
        // Held in the lower right of the view, wherever the player looks, and
        // a little ahead of the eye: a hilt 20 cm from the camera fills the screen.
        const Vec3 above = Vec3::cross(view.forward, right);
        view.swordOrigin = pose.position + view.forward * 0.25f - above * 0.34f + right * 0.24f;
    } else {
        view.swordOrigin = target.feetPosition + target.up * (m_visualHeight - 0.42f) + right * 0.32f;
    }
    view.alpha         = m_renderAlpha;              // the sword is drawn on the path its last tick swept
    view.bladeDebug    = m_collisionView.enabled();  // F3: the pose asked for, the solid volume, the contact, the path
    view.cameraForward = m_scene.camera().forward();
    view.tanHalfFovY   = std::tan(0.5f * m_scene.camera().fovY());
    view.aspect        = m_scene.camera().aspectRatio();
    m_arcanaVisuals.update(m_scene, m_arcanaGame, m_physics, view, dt);
}

std::filesystem::path VillageApp::progressionFile() const {
    return m_options.progressionPath.empty() ? std::filesystem::current_path() / "build" / "saves" / "village_progression.agisave"
                                             : std::filesystem::path{m_options.progressionPath};
}

// The player's progression to a file, and back (v0.6.3): the state of
// progression and nothing else. Where the player stands, the yard and the
// world are not in it: this is not a save of the game.
void VillageApp::saveProgression() {
    const std::filesystem::path path = progressionFile();
    std::vector<u8> bytes;
    bool ok = m_arcanaGame.saveProgression(bytes);
    if (ok) {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        std::FILE* file = nullptr;
        ok = fopen_s(&file, path.string().c_str(), "wb") == 0 && file != nullptr;
        if (ok) {
            ok = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
            std::fclose(file);
        }
    }
    m_status      = ok ? std::format("progressão salva ({} bytes) em {}", bytes.size(), path.string())
                       : std::format("ERRO: a progressão não foi salva em {}", path.string());
    m_statusTimer = 6.0f;
    AGI_LOG_INFO("VILLAGE PROGRESSION {}: {} bytes, {}", ok ? "SAVED" : "SAVE FAILED", bytes.size(), path.string());
}

void VillageApp::loadProgression() {
    const std::filesystem::path path = progressionFile();
    std::vector<u8> bytes;
    std::FILE* file = nullptr;
    if (fopen_s(&file, path.string().c_str(), "rb") != 0 || file == nullptr) {
        m_status      = std::format("nenhuma progressão salva em {}", path.string());
        m_statusTimer = 6.0f;
        AGI_LOG_INFO("VILLAGE PROGRESSION LOAD: no file at {}", path.string());
        return;
    }
    u8 chunk[1024];
    for (usize n = std::fread(chunk, 1, sizeof(chunk), file); n > 0u && bytes.size() < (1u << 20u); n = std::fread(chunk, 1, sizeof(chunk), file)) {
        bytes.insert(bytes.end(), chunk, chunk + n);
    }
    std::fclose(file);
    // Whatever the file holds is checked whole before anything changes.
    const progression::RestoreStatus status = m_arcanaGame.loadProgression(bytes);
    m_status      = status == progression::RestoreStatus::Ok ? std::format("progressão carregada de {}", path.string())
                                                             : std::format("progressão NÃO carregada ({}): nada mudou", progression::restoreStatusName(status));
    m_statusTimer = 6.0f;
    AGI_LOG_INFO("VILLAGE PROGRESSION LOAD: {} ({} bytes, {})", progression::restoreStatusName(status), bytes.size(), path.string());
}

std::filesystem::path VillageApp::inventoryFile() const {
    std::filesystem::path path = progressionFile();
    if (m_options.progressionPath.empty()) {
        return path.replace_filename("village_inventory.agisave");
    }
    path += ".inventory";
    return path;
}

// What the player carries, wears and knows of its objects, to a file beside
// the progression's (v0.6.4), and back. Like that one, this is not a save of
// the game: what lies in the world is not in it. The line is added to what
// the progression just said.
void VillageApp::saveInventoryFile() {
    const std::filesystem::path path = inventoryFile();
    std::vector<u8> bytes;
    bool ok = m_arcanaGame.saveInventory(bytes);
    if (ok) {
        std::error_code ec;
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path(), ec);
        }
        std::FILE* file = nullptr;
        ok = fopen_s(&file, path.string().c_str(), "wb") == 0 && file != nullptr;
        if (ok) {
            ok = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
            std::fclose(file);
        }
    }
    m_status     += ok ? std::format("  ·  inventário salvo ({} bytes)", bytes.size()) : std::string("  ·  ERRO: o inventário não foi salvo");
    m_statusTimer = 6.0f;
    AGI_LOG_INFO("VILLAGE INVENTORY {}: {} bytes, {}", ok ? "SAVED" : "SAVE FAILED", bytes.size(), path.string());
}

void VillageApp::loadInventoryFile() {
    const std::filesystem::path path = inventoryFile();
    std::vector<u8> bytes;
    std::FILE* file = nullptr;
    if (fopen_s(&file, path.string().c_str(), "rb") != 0 || file == nullptr) {
        m_status     += "  ·  nenhum inventário salvo";
        m_statusTimer = 6.0f;
        AGI_LOG_INFO("VILLAGE INVENTORY LOAD: no file at {}", path.string());
        return;
    }
    u8 chunk[1024];
    for (usize n = std::fread(chunk, 1, sizeof(chunk), file); n > 0u && bytes.size() < (1u << 20u); n = std::fread(chunk, 1, sizeof(chunk), file)) {
        bytes.insert(bytes.end(), chunk, chunk + n);
    }
    std::fclose(file);
    // Whatever the file holds is checked whole before anything changes.
    const inventory::RestoreStatus status = m_arcanaGame.loadInventory(bytes);
    m_status     += status == inventory::RestoreStatus::Ok ? std::string("  ·  inventário carregado")
                                                           : std::format("  ·  inventário NÃO carregado ({}): nada mudou", inventory::restoreStatusName(status));
    m_statusTimer = 6.0f;
    AGI_LOG_INFO("VILLAGE INVENTORY LOAD: {} ({} bytes, {})", inventory::restoreStatusName(status), bytes.size(), path.string());
}

std::filesystem::path VillageApp::socialFile() const {
    std::filesystem::path path = progressionFile();
    if (m_options.progressionPath.empty()) {
        return path.replace_filename("village_social.agisave");
    }
    path += ".social";
    return path;
}

// The society's state (v0.6.5) to a file beside the progression's, and back:
// what happened, what each person knows, who owns and who took what, who has
// fallen. Like the other two, not a save of the game. The bytes are
// agi::social's; this is only the file.
void VillageApp::saveSocialFile() {
    const std::filesystem::path path = socialFile();
    std::vector<u8> bytes;
    m_arcanaGame.society().save(bytes);
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::FILE* file = nullptr;
    bool ok         = fopen_s(&file, path.string().c_str(), "wb") == 0 && file != nullptr;
    if (ok) {
        ok = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
        std::fclose(file);
    }
    m_status     += ok ? std::format("  ·  estado social salvo ({} bytes)", bytes.size()) : std::string("  ·  ERRO: o estado social não foi salvo");
    m_statusTimer = 6.0f;
    AGI_LOG_INFO("VILLAGE SOCIAL {}: {} bytes, {}", ok ? "SAVED" : "SAVE FAILED", bytes.size(), path.string());
}

void VillageApp::loadSocialFile() {
    const std::filesystem::path path = socialFile();
    std::vector<u8> bytes;
    std::FILE* file = nullptr;
    if (fopen_s(&file, path.string().c_str(), "rb") != 0 || file == nullptr) {
        m_status     += "  ·  nenhum estado social salvo";
        m_statusTimer = 6.0f;
        AGI_LOG_INFO("VILLAGE SOCIAL LOAD: no file at {}", path.string());
        return;
    }
    u8 chunk[1024];
    for (usize n = std::fread(chunk, 1, sizeof(chunk), file); n > 0u && bytes.size() < (8u << 20u); n = std::fread(chunk, 1, sizeof(chunk), file)) {
        bytes.insert(bytes.end(), chunk, chunk + n);
    }
    std::fclose(file);
    const social::RestoreStatus status = m_arcanaGame.society().load(bytes);
    m_status     += status == social::RestoreStatus::Ok ? std::string("  ·  estado social carregado")
                                                        : std::format("  ·  estado social NÃO carregado ({}): nada mudou", social::restoreStatusName(status));
    m_statusTimer = 6.0f;
    AGI_LOG_INFO("VILLAGE SOCIAL LOAD: {} ({} bytes, {})", social::restoreStatusName(status), bytes.size(), path.string());
}

// The same path the scene loader takes for an item it places, so a dropped
// item gets the same model and the same fitted box as a placed one.
BodyHandle VillageApp::spawnDroppedItem(const sandbox::ItemDrop& drop) {
    const inventory::ItemDef* def      = m_arcanaGame.inventory().catalog().find(drop.def);
    const sandbox::ItemVisual* visual  = def != nullptr ? sandbox::itemVisual(def->visual) : nullptr;
    const SceneArchetypeDesc* arch     = visual != nullptr ? m_manifest.findArchetype(visual->archetype) : nullptr;
    if (arch == nullptr) {
        return {};
    }
    std::string err;
    const std::shared_ptr<const ModelAsset> model =
        m_assetCache.loadModel(device(), m_manifest.baseDirectory() / arch->modelRelativePath, &err);
    if (!model) {
        AGI_LOG_WARN("Dropped item model unavailable: {}", err);
        return {};
    }
    SceneObjectDesc obj{};
    obj.name           = std::format("item_{}_dropped_{}", sandbox::itemSceneKey(drop.def), drop.item);
    obj.archetypeId    = std::string(visual->archetype);
    obj.role           = SceneObjectRole::Dynamic;
    obj.materialPreset = def->kind == inventory::ItemKind::Weapon ? SceneMaterialPreset::Metal : SceneMaterialPreset::Stone;
    obj.position       = drop.position;
    obj.rotation       = drop.rotation;
    obj.scale          = Vec3{sandbox::kItemModelScale};
    const BodyHandle body = m_manifest.instantiateObject(m_scene, m_physics, m_assetCache, *model, obj, m_dynamicLinks, &m_bodyInfos);
    if (!body.isNull()) {
        m_collisionView.setBodyInfos(m_bodyInfos);
    }
    return body;
}

void VillageApp::pushAimedBody() {
    const Vec3 origin    = m_scene.camera().position();
    const Vec3 dir       = m_camera.lookDirection();
    const f32 reach      = 12.0f + m_camera.pose().boomDistance;
    const RaycastHit hit = m_physics.raycast(origin, dir, reach, m_character->queryFilter());
    if (!hit.hit) {
        return;
    }
    RigidBody* body = m_physics.getBodyMut(hit.body);
    if (body == nullptr || !body->hasFiniteMass()) {
        return;
    }
    const f32 impulse = std::min(body->mass * 6.5f, 2200.0f);
    body->applyImpulseAtPoint((dir + Vec3{0.0f, 0.22f, 0.0f}).normalized() * impulse, hit.point);
    m_status      = std::format("empurrão: objeto dinâmico ({:.0f} kg) a {:.1f} m", body->mass, hit.distance);
    m_statusTimer = 2.5f;
}

void VillageApp::spawnDynamicArchetypeAtAim(std::string_view archetypeId) {
    if (m_runtimeSpawnCount >= 64u) {
        m_status      = "limite de objetos dinâmicos extras atingido (recarregar o cenário os remove)";
        m_statusTimer = 2.5f;
        return;
    }
    const SceneArchetypeDesc* arch = m_manifest.findArchetype(archetypeId);
    if (arch == nullptr) {
        return;
    }
    std::string err;
    const std::shared_ptr<const ModelAsset> model =
        m_assetCache.loadModel(device(), m_manifest.baseDirectory() / arch->modelRelativePath, &err);
    if (!model) {
        return;
    }

    const Vec3 origin    = m_scene.camera().position();
    const Vec3 dir       = m_camera.lookDirection();
    const f32 reach      = 5.5f + m_camera.pose().boomDistance;
    const RaycastHit hit = m_physics.raycast(origin, dir, reach, m_character->queryFilter());
    Vec3 point           = hit.hit ? (hit.point + hit.normal * 0.08f) : (origin + dir * reach);
    const Vec3 away      = point - m_renderFeet;
    if (std::hypot(away.x, away.z) < 1.3f) {
        const Vec3 fwd = m_camera.moveForward();
        point.x = m_renderFeet.x + fwd.x * 1.5f;
        point.z = m_renderFeet.z + fwd.z * 1.5f;
    }
    point.y += 0.35f;

    // The same path the scene loader takes, so a spawned prop gets the same
    // body as a placed one (the box fitted to its model, unless the archetype
    // declares colliders).
    ++m_runtimeSpawnCount;
    SceneObjectDesc obj{};
    obj.name           = std::format("spawned_{}_{}", archetypeId, m_runtimeSpawnCount);
    obj.archetypeId    = std::string(archetypeId);
    obj.role           = SceneObjectRole::Dynamic;
    obj.materialPreset = SceneMaterialPreset::Wood;
    obj.position       = point;
    if (m_manifest.instantiateObject(m_scene, m_physics, m_assetCache, *model, obj, m_dynamicLinks, &m_bodyInfos).isNull()) {
        return;
    }
    m_collisionView.setBodyInfos(m_bodyInfos);
    m_status      = std::format("criado modelo 3D dinâmico: {}", archetypeId);
    m_statusTimer = 2.0f;
}

void VillageApp::cycleGravity() {
    m_gravityMode              = (m_gravityMode + 1u) % 3u;
    m_physics.config().gravity = {0.0f, kGravityModes[m_gravityMode].gravity, 0.0f};
    m_status      = std::format("gravidade: {}", kGravityModes[m_gravityMode].name);
    m_statusTimer = 3.5f;
}

void VillageApp::smokeScript() {
    const f32 phase = static_cast<f32>(m_frameCounter) / static_cast<f32>(m_options.smokeFrames);
    auto hold = [this, phase](Key key, f32 from, f32 to) {
        input().onKeyStateChanged(static_cast<u16>(key), phase >= from && phase < to);
    };
    // Walk north from the south road into the central square, look around, and sprint toward the Longhouse ramp
    hold(Key::W, 0.05f, 0.92f);
    hold(Key::Shift, 0.35f, 0.85f);
    if (phase >= 0.40f && phase < 0.55f) {
        m_camera.addLook(0.008f, 0.0f);
    } else if (phase >= 0.55f && phase < 0.70f) {
        m_camera.addLook(-0.008f, 0.0f);
    }
}

void VillageApp::arcanaDemoScript() {
    static const std::vector<DemoStep> steps = buildDemo(m_options.arcanaDemo); // one demo per run
    if (steps.empty()) {
        if (!m_demoDone) {
            AGI_LOG_ERROR("Unknown --arcana-demo '{}' (telekinesis, gravity, combat, slash, enhance, nullify, reflect, absorb, rpg-attack, rpg-guard, rpg-defeat, rpg-mana, rpg-throw, elements-a, elements-b, elements-c, elements-d, elements-e, elements-reflect, elements-nullify, progress-a, progress-b, progress-c, progress-d, progress-e, progress-f, progress-g)",
                          m_options.arcanaDemo);
        }
        m_demoDone = true;
        return;
    }
    // Taps let go a moment after they were pressed.
    for (usize i = 0; i < m_demoReleases.size();) {
        const DemoRelease release = m_demoReleases[i];
        if (m_simTime < release.time) {
            ++i;
            continue;
        }
        if (release.mouse) {
            input().onMouseButtonChanged(static_cast<MouseButton>(release.code), false);
        } else {
            input().onKeyStateChanged(release.code, false);
        }
        m_demoReleases[i] = m_demoReleases.back();
        m_demoReleases.pop_back();
    }
    while (m_demoNext < steps.size() && m_simTime >= steps[m_demoNext].time) {
        const DemoStep& step = steps[m_demoNext++];
        switch (step.type) {
            case DemoStep::Type::Stand:
                respawnAt(step.position, step.yaw, step.pitch, true);
                break;
            case DemoStep::Type::Look:
                m_camera.setLook(math::radians(step.yaw), math::radians(step.pitch));
                break;
            case DemoStep::Type::Aim: {
                const Vec3 eye = m_character->position() + m_character->up() * std::max(m_character->height() - 0.16f, 0.3f);
                const Vec3 to  = (step.position - eye).normalized();
                if (to.lengthSquared() > 0.5f) {
                    m_camera.setLook(std::atan2(to.x, to.z), -std::asin(std::clamp(to.y, -1.0f, 1.0f)));
                }
                break;
            }
            case DemoStep::Type::Tap:
                input().onKeyStateChanged(static_cast<u16>(step.key), true);
                m_demoReleases.push_back({m_simTime + 0.07f, static_cast<u16>(step.key), false});
                break;
            case DemoStep::Type::KeyDown:
                input().onKeyStateChanged(static_cast<u16>(step.key), true);
                break;
            case DemoStep::Type::KeyUp:
                input().onKeyStateChanged(static_cast<u16>(step.key), false);
                break;
            case DemoStep::Type::Click:
                input().onMouseButtonChanged(step.button, true);
                m_demoReleases.push_back({m_simTime + 0.07f, static_cast<u16>(step.button), true});
                break;
            case DemoStep::Type::ButtonDown:
                input().onMouseButtonChanged(step.button, true);
                break;
            case DemoStep::Type::ButtonUp:
                input().onMouseButtonChanged(step.button, false);
                break;
            case DemoStep::Type::Wheel:
                input().onMouseWheel(step.amount);
                break;
            case DemoStep::Type::End:
                m_demoDone = m_options.demoEndTime <= 0.0f;
                break;
        }
    }
    if (m_options.demoEndTime > 0.0f && m_simTime >= m_options.demoEndTime) {
        m_demoDone = true;
    }
}

// What the scripted scene left behind, in words: the state the run is judged by.
void VillageApp::logArcanaDemo() const {
    const arcana::ArcanaStats& stats = m_arcanaGame.arcana().stats();
    std::string state = m_arcanaGame.describe(m_physics);
    std::replace(state.begin(), state.end(), '\n', '|');
    AGI_LOG_INFO("VILLAGE ARCANA DEMO '{}' at {:.2f} s: {}", m_options.arcanaDemo, m_simTime, state);
    AGI_LOG_INFO("  manifestations: {} cast, {} ended, active now: {} telekinesis, {} fields, {} slashes, {} enhancements, {} bolts, {} zones, {} gusts; {} bodies under fields",
                 stats.castTotal, stats.endedTotal, stats.active[0], stats.active[1], stats.active[2], stats.active[3], stats.active[4],
                 stats.active[5], stats.active[6], stats.bodiesUnderFields);
    // v0.6.2: matter, as the scene left it.
    const elements::ElementWorld& matter = m_arcanaGame.elements();
    const elements::ElementStats& es     = matter.stats();
    AGI_LOG_INFO("  elements: {} active of {} states, {} alight, {} puddles ({} frozen), {} heat sources, {} winds, update {:.1f} us | refused: {} records, {} ignitions, {} pulses, {} puddles; {:.1f} kg of water lost",
                 es.activeObjects, es.objects, es.burning, es.patches, es.frozenPatches, es.heatSources, es.winds, es.updateMicros,
                 es.recordsRefused, es.ignitionsRefused, es.pulsesRefused, es.patchesRefused, es.waterLost);
    for (const SceneBodyInfo& info : m_bodyInfos) {
        if (info.colliderIndex != 0u || info.name.rfind("element_", 0) != 0) {
            continue;
        }
        const elements::ObjectView view     = matter.inspect(info.body);
        const RigidBody* body               = m_physics.getBody(info.body);
        const elements::ElementObject* held = matter.get(matter.objectOf(info.body));
        // Only what is not as the scene placed it: out of equilibrium, burnt, melted or wet.
        if (held == nullptr || body == nullptr ||
            !(held->has(elements::kObjectActive) || view.charred || view.consumed || view.massFraction < 1.0f || view.fuel < 1.0f)) {
            continue;
        }
        AGI_LOG_INFO("  matter {} ({}): {:.0f} C{}{}{}, water {:.2f} kg, conducts {:.2f}, fuel {:.0f}%, {:.0f}% of it left, at ({:.2f}, {:.2f}, {:.2f})",
                     info.name, elements::substanceName(view.substance), view.temperature, view.burning ? " BURNING" : "",
                     view.charred ? " charred" : "", view.consumed ? " MELTED AWAY" : "", view.water, view.conductivity, 100.0f * view.fuel,
                     100.0f * view.massFraction, body->position.x, body->position.y, body->position.z);
    }
    for (const elements::SurfacePatch& patch : matter.patches()) {
        AGI_LOG_INFO("  water at ({:.1f}, {:.1f}): {:.1f} kg liquid, {:.1f} kg ice, {:.1f} C, radius {:.2f} m, conductivity {:.2f}{}",
                     patch.center.x, patch.center.z, patch.water, patch.ice, patch.temperature, patch.radius, patch.conductivity,
                     patch.frozen() ? " FROZEN (a slab of ice)" : "");
    }
    if (const elements::ElementObject* self = matter.get(m_arcanaGame.playerMatter())) {
        AGI_LOG_INFO("  player as matter: {:.1f} C, water {:.2f} kg, grip {:.2f}", self->temperature, self->water, m_character->groundTraction());
    }
    AGI_LOG_INFO("  player: speed {:.2f} m/s, sword charge {:.0f}/{:.0f}, blows x{:.2f}; {} shapes drawn",
                 m_character->velocity().length(), m_arcanaGame.charge(), m_arcanaGame.absorberCapacity(),
                 m_arcanaGame.strength(), m_arcanaVisuals.shapesDrawn());
    const rpg::RpgWorld& rpg = m_arcanaGame.rpg();
    if (const rpg::Combatant* p = rpg.get(m_arcanaGame.player())) {
        AGI_LOG_INFO("  player vitals: health {:.1f}/{:.0f}, mana {:.1f}/{:.0f}, stamina {:.1f}/{:.0f}, {} | dealt {:.1f}, taken {:.1f}, kills {}",
                     p->resource(rpg::Resource::Health), p->resourceMax(rpg::Resource::Health), p->resource(rpg::Resource::Mana),
                     p->resourceMax(rpg::Resource::Mana), p->resource(rpg::Resource::Stamina), p->resourceMax(rpg::Resource::Stamina),
                     p->alive ? "alive" : "DEFEATED", p->damageDealt, p->damageTaken, p->kills);
    }
    const sandbox::HitReport& dealt = m_arcanaGame.lastDealt();
    const sandbox::HitReport& taken = m_arcanaGame.lastTaken();
    if (dealt.age < 600.0f) {
        AGI_LOG_INFO("  last hit given: {:.1f} {} on {}{}", dealt.amount, rpg::damageTypeName(dealt.type), dealt.who, dealt.killed ? " (defeated)" : "");
    }
    if (taken.age < 600.0f) {
        AGI_LOG_INFO("  last hit taken: {:.1f} {} from {} ({:.1f} blocked{})", taken.amount, rpg::damageTypeName(taken.type), taken.who,
                     taken.blocked, taken.guardBroken ? ", guard broken" : "");
    }
    AGI_LOG_INFO("  last message: {}", m_arcanaGame.message());
    // v0.6.3: the character's progression, as the run left it.
    const progression::ProgressionWorld& progress = m_arcanaGame.progression();
    if (const progression::CharacterState* sheet = progress.get(sandbox::kPlayerCharacter)) {
        std::string levels;
        for (const progression::SkillDef& def : progress.catalog().skills()) {
            const f32 points = progress.points(sandbox::kPlayerCharacter, def.id);
            if (points > 0.0f) {
                levels += std::format(" {} {} ({:.1f} pts)", def.name, progress.level(sandbox::kPlayerCharacter, def.id), points);
            }
        }
        std::string known;
        for (const progression::KnowledgeDef& def : progress.catalog().knowledge()) {
            if (progress.knows(sandbox::kPlayerCharacter, def.id)) {
                known += (known.empty() ? "" : ", ") + def.name;
            }
        }
        std::string unlocked;
        for (const progression::UnlockDef& def : progress.catalog().unlocks()) {
            if (progress.hasUnlock(sandbox::kPlayerCharacter, def.id)) {
                unlocked += (unlocked.empty() ? "" : ", ") + def.name;
            }
        }
        std::string used;
        for (const progression::SourceDef& def : progress.catalog().sources()) {
            const u16 uses = progress.sourceUses(sandbox::kPlayerCharacter, def.id);
            if (uses > 0u) {
                used += std::format(" {} {}/{}", def.key, uses, def.maxUses);
            }
        }
        std::string grown;
        for (usize i = 0; i < rpg::kStatCount; ++i) {
            if (sheet->growth[i] > 0.0f) {
                grown += std::format(" {} {:+.0f}", rpg::statName(static_cast<rpg::Stat>(i)), sheet->growth[i]);
            }
        }
        AGI_LOG_INFO("  progression [{}]: practice {:.1f} pts;{} | permanent growth:{} | sources used:{}", sandbox::profileName(m_arcanaGame.profile()),
                     sheet->totalPractice, levels.empty() ? std::string(" no skill practised") : levels,
                     grown.empty() ? std::string(" none") : grown, used.empty() ? std::string(" none") : used);
        AGI_LOG_INFO("  progression knows: {} | unique capabilities: {}", known.empty() ? std::string("nothing") : known,
                     unlocked.empty() ? std::string("none") : unlocked);
        const sandbox::AbilityEntry selected = m_arcanaGame.abilityEntry(m_arcanaGame.ability());
        AGI_LOG_INFO("  selected {}: cost {:.2f} mana, known {}, unlocked {}, controlled {} (level {} of {}), within capacity {}, absorber capacity {:.1f}",
                     selected.name, selected.cost, selected.known, selected.unlocked, selected.controlled, selected.level, selected.minLevel,
                     selected.withinCapacity, m_arcanaGame.absorberCapacity());
        const progression::ProgressionStats& ps = progress.stats();
        AGI_LOG_INFO("  progression stats: {} reports, {} awards, {} actions refused", ps.reports, ps.awards, ps.actionsRefused);
    }
    for (const sandbox::TrainingTarget& target : m_arcanaGame.targets()) {
        const rpg::Combatant* c = rpg.get(target.combatant);
        if (target.hits > 0u || (c != nullptr && c->damageTaken > 0.0f)) {
            AGI_LOG_INFO("  target {} ({}): {} hit(s), last {} of {:.0f} N*s{}", target.name, target.label, target.hits, target.lastBy,
                         target.lastImpulse,
                         c != nullptr ? std::format(", health {:.1f}/{:.0f}{}, last hit took {:.1f}", c->resource(rpg::Resource::Health),
                                                    c->resourceMax(rpg::Resource::Health), c->alive ? "" : " DEFEATED", target.lastDamage)
                                      : std::string(" (plain object)"));
        }
    }
    for (const sandbox::Emitter& emitter : m_arcanaGame.emitters()) {
        if (emitter.fired > 0u) {
            AGI_LOG_INFO("  emitter {}: fired {}", emitter.name, emitter.fired);
        }
    }
}

bool VillageApp::writeScreenshot() {
    std::vector<u32> pixels;
    u32 width = 0, height = 0;
    if (!device().readBackbufferRGBA8(pixels, width, height) || width == 0u || height == 0u) {
        return false;
    }
    const std::filesystem::path shotPath{m_options.screenshotPath};
    if (shotPath.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(shotPath.parent_path(), ec);
    }
    std::FILE* file = nullptr;
    if (fopen_s(&file, m_options.screenshotPath.c_str(), "wb") != 0 || file == nullptr) {
        return false;
    }
    const u32 rowBytes  = (width * 3u + 3u) & ~3u;
    const u32 dataBytes = rowBytes * height;
    u8 header[54]{};
    auto put32 = [&header](usize at, u32 v) {
        header[at]     = static_cast<u8>(v);
        header[at + 1] = static_cast<u8>(v >> 8u);
        header[at + 2] = static_cast<u8>(v >> 16u);
        header[at + 3] = static_cast<u8>(v >> 24u);
    };
    header[0] = 'B';
    header[1] = 'M';
    put32(2, 54u + dataBytes);
    put32(10, 54u);
    put32(14, 40u);
    put32(18, width);
    put32(22, height);
    header[26] = 1;
    header[28] = 24;
    put32(34, dataBytes);
    bool ok = std::fwrite(header, 1, sizeof(header), file) == sizeof(header);
    std::vector<u8> row(rowBytes, 0u);
    for (u32 y = 0; y < height && ok; ++y) {
        const u32* src = pixels.data() + static_cast<usize>(height - 1u - y) * width;
        for (u32 x = 0; x < width; ++x) {
            const u32 p      = src[x];
            row[x * 3u]      = static_cast<u8>(p >> 16u);
            row[x * 3u + 1u] = static_cast<u8>(p >> 8u);
            row[x * 3u + 2u] = static_cast<u8>(p);
        }
        ok = std::fwrite(row.data(), 1, rowBytes, file) == rowBytes;
    }
    std::fclose(file);
    return ok;
}

void VillageApp::updateOverlay(f32 dt) {
    m_frameUsAccum  += static_cast<f64>(dt) * 1.0e6;
    m_updateUsAccum += m_updateUs;
    m_renderUsAccum += m_renderUs;
    ++m_framesAccum;
    m_overlayTimer += dt;
    if (m_overlayTimer < 0.20f) {
        return;
    }

    const f64 frames      = static_cast<f64>(std::max(m_framesAccum, 1u));
    const f64 ticks       = static_cast<f64>(std::max(m_ticksAccum, 1u));
    const f64 frameMs     = (m_frameUsAccum / frames) / 1000.0;
    const f64 fps         = frameMs > 0.001 ? 1000.0 / frameMs : 0.0;
    const f64 physicsUs   = m_physicsUsAccum / ticks;
    const f64 characterUs = m_characterUsAccum / ticks;
    const f64 arcanaUs    = m_arcanaUsAccum / ticks;
    const f64 renderUs    = m_renderUsAccum / frames;

    m_frameUsAccum     = 0.0;
    m_updateUsAccum    = 0.0;
    m_renderUsAccum    = 0.0;
    m_physicsUsAccum   = 0.0;
    m_characterUsAccum = 0.0;
    m_arcanaUsAccum    = 0.0;
    m_framesAccum      = 0;
    m_ticksAccum       = 0;
    m_overlayTimer     = 0.0f;

    const Vec3 p                = m_character->position();
    const Vec3 v                = m_character->velocity();
    const f32 horizSpeed        = (v - m_character->up() * Vec3::dot(v, m_character->up())).length(); // across the character's up
    const RenderStats& rs       = renderer().lastFrameStats();
    const PhysicsStepStats& ps  = m_physics.lastStepStats();
    const AssetCacheStats& cs   = m_assetCache.stats();
    const char* viewName        = (m_camera.view() == CameraView::FirstPerson) ? "1ª pessoa" : "3ª pessoa";

    window().setTitle(std::format(
        "AGI v{} — Nordic Living Village | {} | {:.0f} FPS ({:.2f} ms) | {} draws ({} culled) | phys {:.0f} us ({} awake/{} sleep)",
        kEngineVersion, viewName, fps, frameMs, rs.drawCalls, rs.culledDraws, physicsUs, ps.awakeBodies, ps.sleepingBodies));

    if (!m_overlay.visible() || m_overlayMode == 2u) {
        return;
    }

    const std::string gpuStr = m_gpuUs >= 0.0 ? std::format("{:.2f} ms", m_gpuUs / 1000.0) : std::string("n/d");
    const std::string statusLine = m_statusTimer > 0.0f
        ? ("> " + m_status)
        : std::string("F1: controles · 9: área de Arcana · 5: área de Elementos · U: estações de progressão · 0: reiniciar experimentação · F7/F8/F9, N, M, K, O: bancada · F5: recarregar .scene");

    std::string text = std::format(
        "AGI v{} — Nordic Living Village   {:.0f} FPS   frame {:.2f} ms   render {:.0f} µs   GPU {}\n"
        "Personagem: {} | pos ({:.1f}, {:.2f}, {:.1f}) | vel {:.1f} m/s | estado: {} | aderência {:.0f}%\n"
        "Assets glTF/GLB: {} modelos ({} malhas GPU, {} texturas GPU) -> {} entidades | draws {} (culled {}, shadow {})\n"
        "Física: {:.0f} µs/tick | personagem {:.1f} µs/tick | arcana {:.1f} µs/tick | {} corpos ({} acordados, {} dormindo)\n"
        "{}\n"
        "{}",
        kEngineVersion, fps, frameMs, renderUs, gpuStr,
        viewName, p.x, p.y, p.z, horizSpeed, characterMoveStateName(m_character->moveState()), 100.0f * m_character->groundTraction(),
        cs.gpuModelsLoaded, cs.uniqueMeshesUploaded, cs.uniqueTexturesUploaded,
        m_scene.entityCount(), rs.drawCalls, rs.culledDraws, rs.shadowDrawCalls,
        physicsUs, characterUs, arcanaUs, m_physics.bodyCount(), ps.awakeBodies, ps.sleepingBodies,
        m_arcanaGame.describe(m_physics),
        statusLine);

    text += "\n" + m_gravityLab.describe(*m_character); // v0.6.7B
    // v0.6.6: on the bench, what it is doing.
    if ((m_character->position() - m_collisionLab.origin()).lengthSquared() < 20.0f * 20.0f) {
        text += "\nBancada de colisão: " + m_collisionLab.statusLine(m_physics);
    }
    if (m_collisionView.enabled()) {
        text += std::format("\nJuntas (amarelo) {} · sensores (verde-azulado, magenta com algo dentro) {} · contatos (branco) {}",
                            m_collisionView.jointsDrawn(), m_collisionView.sensorsDrawn(), m_collisionView.contactsDrawn());
        text += std::format(
            "\nColisores (F3): {} corpos · azul avulso/terreno · verde estático · ciano composto · laranja dinâmico · violeta dormindo"
            "\nMira: {}"
            "\nBloqueio: {}",
            m_collisionView.bodiesDrawn(),
            m_collisionView.aimedLabel().empty() ? std::string("nada") : m_collisionView.aimedLabel(),
            m_collisionView.blockingLabel().empty() ? std::string("nada") : m_collisionView.blockingLabel());
    }
    if (m_overlayMode == 1u) {
        text += "\nWASD mover | mouse olhar | Espaço salto | Shift corrida | Ctrl agachar | V câmera"
                "\nM magia | Q favoritos | X armas | 1-8 atalhos | E interagir / arremessar"
                "\nF conjurar | R encerrar | roda distância | setas rotação | botões: leve / defesa / forte"
                "\nG gravidade para a superfície na mira | H gravidade do mundo | N intensidade | J seguir o chão"
                "\nEsc pausa | F10 laboratório (teleportes, recursos, perfis, efeitos, save e recarga)"
                "\nMenus: setas / roda navegar | Enter / clique equipar | F favorito | 1-8 associar | +/- escala";
    }
    m_overlay.update(text);
}

} // namespace agi::village
