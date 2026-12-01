#pragma once

#include "agi/Engine.hpp"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace agi::sandbox {

// Gravity bench (v0.6.7B): a place to walk, run, jump and fight under gravity
// of any direction and strength, and to compare the ways of getting there. It
// is checked by tests (agi_gravity_lab_tests). Content, not engine: it uses
// the public API of PhysicsWorld, CharacterController and ArcanaWorld, and
// knows nothing of the game that hosts it (the village builds it on a platform
// of its own).
//
// The bench stands on its own floor, 100 x 32 m, top at origin.y. From west
// to east (local x), everything along z = 6:
//
//   hall        (-32)  a closed room of 14 x 7 x 14 m: six surfaces to stand
//                      on, a ramp, a slope of 45 degrees from the floor to the
//                      west wall, a pillar from floor to ceiling, a step on the
//                      east wall, and three dummies: one on the floor, one on
//                      the north wall, one on the ceiling
//   ring        (-10)  twelve slabs round a tunnel, each 30 degrees from the
//                      next: with gravity following the ground one walks from
//                      the floor up the wall, across the ceiling and down again
//   weightless  (  3)  a zone with no gravity, and two crates floating in it
//   light       ( 14)  a quarter of the world's gravity, and a block 3 m high
//   heavy       ( 25)  two and a half times, and a step of 40 cm
//   sideways    ( 36)  gravity towards a wall at the east of the zone
//   inverted    ( 47)  gravity upwards, under a slab 5.5 m up
//
// Two things give the visitor a gravity here, and they are different things
// on purpose. A zone is a gravity field of ArcanaWorld (a sphere, with the
// fading edge every field has): it is where one is, and it acts on every body
// in it as well. The visitor's own gravity is CharacterController's personal
// gravity: it is whose it is, it goes wherever the visitor goes and acts on
// nobody else. Neither is a rule of the bench: the character's frame follows
// whatever gravity it feels, and the bench only chooses that gravity.
//
// Nothing here runs when nobody is here: every body sleeps, and the zones
// exist only while the visitor is on the platform.
class GravityLab {
public:
    enum class Station : u8 { Hall, Ring, Weightless, Light, Heavy, Sideways, Inverted, Count };
    static constexpr usize kStations = static_cast<usize>(Station::Count);
    static constexpr usize kZones    = 5; // the last five stations
    [[nodiscard]] static std::string_view stationName(Station station) noexcept;

    // Whose gravity the visitor has.
    enum class Mode : u8 {
        World,   // the world's, and the zone's it stands in
        Chosen,  // its own, towards a surface it aimed at or a direction it was given
        Surface, // its own, towards whatever it stands on: the ground's normal, every tick
        Sequence // its own, a new direction every few seconds (to try changes with the hands busy)
    };
    [[nodiscard]] static std::string_view modeName(Mode mode) noexcept;

    void build(PhysicsWorld& world, const math::Vec3& origin);
    // Removes everything the bench created from the world it was built in
    // (the zones too, when `arcana` is the one they were cast in).
    void destroy(PhysicsWorld& world, arcana::ArcanaWorld* arcana = nullptr);
    [[nodiscard]] bool built() const noexcept { return m_built; }
    // Every body that moves back where build() put it, at rest.
    void reset(PhysicsWorld& world);

    // One fixed tick, before ArcanaWorld::update and CharacterController::update:
    // the zones while the visitor is on the platform (none without an
    // ArcanaWorld), and the visitor's own gravity as its mode says.
    void tick(arcana::ArcanaWorld* arcana, CharacterController& visitor, f32 dt);

    // ---- The visitor's own gravity ---------------------------------------------------
    // Towards the surface the line from `eye` along `direction` meets first
    // (anything the visitor collides with, up to 60 m). False: nothing there.
    bool aimAtSurface(const PhysicsWorld& world, CharacterController& visitor, const math::Vec3& eye, const math::Vec3& direction);
    // Towards `down` (any length but zero).
    void choose(CharacterController& visitor, const math::Vec3& down);
    // The world's gravity back (and whatever zone the visitor is in).
    void release(CharacterController& visitor);
    // The next strength of the visitor's own gravity: 1, 0.3, 2.5, 0 times the
    // world's. From Mode::World it becomes Chosen, along the gravity it has.
    void nextStrength(CharacterController& visitor);
    void setStrength(CharacterController& visitor, f32 scale);
    // Gravity follows the ground under the feet / changes by itself. Turning
    // one on turns the other off; turning it off leaves the gravity it had.
    void setSurfaceMode(CharacterController& visitor, bool on);
    void setSequence(CharacterController& visitor, bool on);
    [[nodiscard]] Mode mode() const noexcept { return m_mode; }
    [[nodiscard]] f32 strength() const noexcept { return m_scale; }
    [[nodiscard]] math::Vec3 down() const noexcept { return m_down; }
    static constexpr f32 kSequencePeriod = 2.5f; // seconds between two directions
    // One line for a HUD: whose gravity, where to, how strong, and what the
    // character is doing about it (standing, turning, no room to turn, no weight).
    [[nodiscard]] std::string describe(const CharacterController& visitor) const;
    // A direction in words: "chão (-Y)", "parede +X", "oblíqua (...)".
    [[nodiscard]] static std::string directionName(const math::Vec3& down);

    // ---- The place ---------------------------------------------------------------------
    [[nodiscard]] math::Vec3 origin() const noexcept { return m_origin; }
    [[nodiscard]] math::Vec3 local(const math::Vec3& p) const noexcept { return m_origin + p; }
    // True while `point` is over the platform (with a margin all round and above).
    [[nodiscard]] bool contains(const math::Vec3& point) const noexcept;
    // Where a visitor arrives (feet): inside the hall, by its south wall, looking in.
    [[nodiscard]] math::Vec3 arrival() const noexcept { return stand(Station::Hall); }
    static constexpr f32 kArrivalYawDeg   = 0.0f;
    static constexpr f32 kArrivalPitchDeg = 2.0f;
    // Where a visitor stands to try a station (feet) and where it looks (degrees).
    [[nodiscard]] math::Vec3 stand(Station station) const noexcept;
    [[nodiscard]] static f32 standYawDeg(Station station) noexcept;

    // The hall: the middle of its floor, and half of what it measures inside.
    [[nodiscard]] math::Vec3 hallCenter() const noexcept { return m_origin + math::Vec3{kHallX, 0.0f, kRowZ}; }
    static constexpr math::Vec3 kHallHalf{7.0f, 3.5f, 7.0f};
    // The ring: its axis runs along z through this point; the faces are kRingApothem from it.
    [[nodiscard]] math::Vec3 ringCenter() const noexcept { return m_origin + math::Vec3{kRingX, kRingApothem, kRowZ}; }
    static constexpr f32 kRingApothem = 4.0f;
    static constexpr u32 kRingFaces   = 12;
    // A zone: the middle of its sphere, its radius and the gravity inside it
    // as a multiple of the world's (a direction: towards it, at that strength).
    struct Zone {
        math::Vec3 center{};
        f32        radius{5.0f};
        f32        scale{1.0f};
        math::Vec3 direction{}; // zero: the world's own direction
    };
    [[nodiscard]] Zone zone(Station station) const noexcept;
    [[nodiscard]] bool zonesActive() const noexcept { return m_zonesActive; }
    [[nodiscard]] arcana::ManifestationHandle zoneField(Station station) const noexcept;

    // The dummies of the hall, by the surface each stands on (0 floor, 1 north wall, 2 ceiling).
    [[nodiscard]] BodyHandle dummy(usize index) const noexcept { return index < m_dummies.size() ? m_dummies[index] : BodyHandle{}; }
    [[nodiscard]] bool isDummy(BodyHandle body) const noexcept;
    // The loose things of a zone (crates), and everything that moves.
    [[nodiscard]] const std::vector<BodyHandle>& loose(Station station) const noexcept { return m_loose[static_cast<usize>(station)]; }
    // Everything build() created, and the colour each is drawn with: the six
    // surfaces of the hall differ, so a visitor always knows which one it is on.
    [[nodiscard]] const std::vector<BodyHandle>& bodies() const noexcept { return m_bodies; }
    [[nodiscard]] math::Vec4 tint(BodyHandle body) const noexcept;
    [[nodiscard]] usize bodyCount() const noexcept { return m_bodies.size(); }

    static constexpr f32 kRowZ  = 6.0f;
    static constexpr f32 kHallX = -32.0f;
    static constexpr f32 kRingX = -10.0f;

private:
    struct Placed {
        BodyHandle body{};
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
    };
    BodyHandle add(PhysicsWorld& world, BodyType type, const Collider& collider, const PhysicsMaterial& material,
                   const math::Vec3& localPosition, const math::Vec4& colour,
                   const math::Quat& rotation = math::Quat::identity());
    void buildHall(PhysicsWorld& world);
    void buildRing(PhysicsWorld& world);
    void buildZones(PhysicsWorld& world);
    void apply(CharacterController& visitor) const;
    void endZones(arcana::ArcanaWorld* arcana);

    bool                    m_built{false};
    math::Vec3              m_origin{};
    std::vector<BodyHandle> m_bodies;
    std::vector<math::Vec4> m_colours; // parallel to m_bodies
    std::vector<Placed>     m_movable; // what reset() puts back
    std::array<BodyHandle, 3> m_dummies{};
    std::array<std::vector<BodyHandle>, kStations> m_loose{};

    std::array<arcana::ManifestationHandle, kZones> m_fields{};
    bool m_zonesActive{false};

    Mode       m_mode{Mode::World};
    math::Vec3 m_down{0.0f, -1.0f, 0.0f};
    f32        m_scale{1.0f};
    f32        m_sequenceTimer{0.0f};
    u32        m_sequenceStep{0};
};

} // namespace agi::sandbox
