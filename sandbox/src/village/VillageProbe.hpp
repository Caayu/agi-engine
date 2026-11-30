#pragma once

#include "VisualWorld.hpp"
#include "agi/combat/BladeResolver.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace agi::village {

// A played scene of the real executable, written down (v0.6.7C-R1).
//
// `agi_village --script FILE --probe-log OUT.csv --smoke-frames N` plays a
// text script through the real input path (keys, mouse buttons, the camera's
// look) with a frame time the script chooses, and writes one row per frame of
// what the player would have seen and what the physics had: the character,
// its gravity, the sword asked for and kept, how far the sword and the eyes
// are from what is solid and from what is drawn. It reproduces a recording,
// and it is the same run before and after a fix.
//
// Script, one command per line (`#` begins a comment):
//   pose X Y Z YAW PITCH        where the player starts (degrees)
//   rate HZ                     frames per second (default 120)
//   rate irregular              frame times of 144, 37, 240, 90, 61 Hz in turn
//   F key NAME down|up|tap      at frame F: a key (W, F, Space, Shift, F3...)
//   F mouse L|R|M down|up|tap
//   F look YAW PITCH            the camera's look, degrees
//   F turn DYAW DPITCH FRAMES   turned by that much over that many frames
//   F ability N [V]             equips the ability of that number, in its variant V
//                               (ArcanaGame.hpp: 1 4 is the sideways gravity field)
//   F view first|third
//   F colliders on|off          the collision view (F3)
struct ProbeEvent {
    enum class Kind : u8 { KeyDown, KeyUp, MouseDown, MouseUp, Look, Turn, Ability, View, Colliders };
    u32  frame{0};
    Kind kind{Kind::KeyDown};
    u16  code{0};    // key code, or mouse button (0 left, 1 right, 2 middle)
    i32  number{0};
    f32  a{0.0f}, b{0.0f};
    u32  frames{0};
};

// One frame, as it was drawn.
struct ProbeSample {
    u32        frame{0};
    f32        time{0.0f};
    f32        alpha{1.0f};
    u32        ticks{0};
    math::Vec3 feet{}, up{0.0f, 1.0f, 0.0f}, velocity{}, gravity{};
    bool       grounded{false}, weightless{false}, aligned{true}, personal{false}, field{false};
    bool       reoriented{false}, reorientBlocked{false}, crushed{false};
    math::Vec3 eye{}, look{};
    f32        eyeSolidGap{0.0f};   // m from the eye to the nearest body (capped)
    f32        eyeDrawnGap{0.0f};   // m from the eye to the nearest triangle drawn (capped)
    combat::BladeStatus bladeStatus{combat::BladeStatus::Free};
    bool       bladeValid{false}, bladeSnapped{false};
    f32        bladeReported{0.0f}; // BladeResolver::penetration()
    combat::BladePose blade{};      // as drawn in this frame
    f32        bladeSolidGap{0.0f}; // m between the sword drawn and the nearest body (negative: inside it)
    f32        bladeDrawnGap{0.0f}; // m between the sword drawn and the nearest triangle drawn (negative: through it)
    f32        bladeThrough{0.0f};  // m of the blade beyond the first triangle it crosses
    f32        health{0.0f};
    math::Vec3 cameraUp{0.0f, 1.0f, 0.0f}; // of the view, as drawn
    f32        frameDt{0.0f};              // how long this frame was (`time` is the simulation's: a frame may hold no tick, or three)
};

// One fixed tick, as the simulation had it when it ended (v0.6.7C-R2): what
// the character feels and how it is turned, what holds it, where its eyes
// are, what the view was and what the player asked for.
struct ProbeTick {
    u32        tick{0};
    f32        time{0.0f};
    math::Vec3 feet{}, up{0.0f, 1.0f, 0.0f}, wantedUp{0.0f, 1.0f, 0.0f}, velocity{}, gravity{};
    f32        upError{0.0f};      // radians between up and the opposite of gravity
    f32        turnSpeed{0.0f};    // rad/s: how fast up turned in this tick
    char       source{'w'};        // w: the world's gravity, f: a field's, p: the character's own
    u32        fieldSerial{0};
    u32        fields{0};
    f32        fieldDepth{0.0f}, fieldWeight{0.0f};
    bool       grounded{false}, weightless{false}, aligned{true};
    bool       reoriented{false}, reorientBlocked{false}, crushed{false}, landed{false};
    f32        landingSpeed{0.0f};
    math::Vec3 groundNormal{};
    std::string ground;            // the body stood on, by name
    math::Vec3 eye{};              // of the simulation: feet + up * eye height
    math::Vec3 cameraEye{}, cameraLook{}, cameraUp{}; // as last drawn
    f32        yaw{0.0f}, pitch{0.0f};
    math::Vec3 move{};             // the movement asked for
    bool       jump{false}, crouch{false};
    f32        health{0.0f};
    u8         moveState{0};
};

class VillageProbe {
public:
    void recordTick(const ProbeTick& tick) { m_ticks.push_back(tick); }
    [[nodiscard]] std::span<const ProbeTick> ticks() const noexcept { return m_ticks; }
    [[nodiscard]] bool writeTicks(const std::filesystem::path& file) const;
    // The turns of the body over the run, for the log.
    [[nodiscard]] std::string tickSummary() const;
    [[nodiscard]] bool load(const std::filesystem::path& script, std::string* error);
    [[nodiscard]] bool active() const noexcept { return m_active; }
    [[nodiscard]] bool hasPose() const noexcept { return m_hasPose; }
    [[nodiscard]] const math::Vec3& posePosition() const noexcept { return m_posePosition; }
    [[nodiscard]] f32 poseYaw() const noexcept { return m_poseYaw; }
    [[nodiscard]] f32 posePitch() const noexcept { return m_posePitch; }
    [[nodiscard]] f32 frameDt(u32 frame) const noexcept;
    // The events of one frame, in the script's order.
    [[nodiscard]] std::span<const ProbeEvent> eventsAt(u32 frame) const noexcept;

    // What is drawn, to measure against (built the first time it is asked for).
    [[nodiscard]] const VisualWorld& drawn(const SceneManifest& manifest);
    // Distances of a sword and of a point to the bodies of a world.
    [[nodiscard]] static f32 solidGap(const PhysicsWorld& world, const QueryFilter& filter, std::span<const Capsule> solids,
                                      std::vector<BodyHandle>& scratch);
    void measure(ProbeSample& sample, const SceneManifest& manifest, const PhysicsWorld& world, const QueryFilter& filter,
                 const combat::BladeShape& shape, std::span<const Capsule> solids);

    void record(const ProbeSample& sample) { m_samples.push_back(sample); }
    [[nodiscard]] std::span<const ProbeSample> samples() const noexcept { return m_samples; }
    [[nodiscard]] bool write(const std::filesystem::path& file) const;
    // A few lines for the log: the worst of each measurement and when.
    [[nodiscard]] std::string summary() const;

private:
    bool                     m_active{false};
    bool                     m_hasPose{false};
    bool                     m_irregular{false};
    f32                      m_rate{120.0f};
    math::Vec3               m_posePosition{};
    f32                      m_poseYaw{0.0f}, m_posePitch{0.0f};
    std::vector<ProbeEvent>  m_events; // sorted by frame, stable
    std::vector<ProbeSample> m_samples;
    std::vector<ProbeTick>   m_ticks;
    std::vector<BodyHandle>  m_scratch;
    VisualWorld              m_drawn;
    bool                     m_drawnBuilt{false};
};

} // namespace agi::village
