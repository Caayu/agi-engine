#pragma once

#include "agi/Engine.hpp"

#include <array>
#include <string_view>
#include <vector>

namespace agi::sandbox {

// Blade bench (v0.6.7A): a row of small stations where what the solid sword
// does can be tried by hand and is checked by tests (agi_blade_lab_tests).
// Content, not engine: it uses only PhysicsWorld's public API and knows
// nothing of the game that hosts it (the village builds it on a platform of
// its own; the sword is the player's).
//
// The bench stands on its own floor, 28 x 12 m, top at origin.y. A visitor
// walks along z = 0 with the stations ahead (+z), from west to east:
//
//   open        (-10.5)  a dummy with nothing near: how a blow feels when it is free
//   wall        ( -7.0)  a wall of 6 cm a metre ahead
//   corridor    ( -3.5)  two walls a metre apart, a dummy inside
//   locked door (  0.0)  a leaf on a hinge that has no travel, a dummy behind it
//   swing door  (  3.5)  the same leaf free to swing, nothing over it, a dummy behind it
//   loose       (  7.0)  a crate and a ball on a table, a block of stone on the floor
//   barrier     ( 10.5)  a slab 1.4 m wide with a dummy right behind it
//
// Nothing here runs when nothing moves: every body sleeps.
class BladeLab {
public:
    enum class Station : u8 { Open, Wall, Corridor, LockedDoor, SwingDoor, Loose, Barrier, Count };
    static constexpr usize kStations = static_cast<usize>(Station::Count);
    [[nodiscard]] static std::string_view stationName(Station station) noexcept;

    void build(PhysicsWorld& world, const math::Vec3& origin);
    // Removes everything the bench created from the world it was built in.
    void destroy(PhysicsWorld& world);
    [[nodiscard]] bool built() const noexcept { return m_built; }
    // Every body that moves back where build() put it, at rest.
    void reset(PhysicsWorld& world);

    [[nodiscard]] math::Vec3 origin() const noexcept { return m_origin; }
    [[nodiscard]] math::Vec3 local(const math::Vec3& p) const noexcept { return m_origin + p; }
    // Where a visitor arrives (feet): the west end, looking along the row.
    [[nodiscard]] math::Vec3 arrival() const noexcept { return m_origin + math::Vec3{-13.0f, 0.02f, -2.4f}; }
    static constexpr f32 kArrivalYawDeg   = 72.0f;
    static constexpr f32 kArrivalPitchDeg = 6.0f;
    // Where a visitor stands to try a station (feet), facing +z (yaw 0).
    [[nodiscard]] math::Vec3 stand(Station station) const noexcept;

    // The dummy of a station (null where there is none) and what stands
    // between the visitor and it (the wall, the leaf of the door, the slab).
    [[nodiscard]] BodyHandle dummy(Station station) const noexcept { return m_dummy[static_cast<usize>(station)]; }
    [[nodiscard]] BodyHandle obstacle(Station station) const noexcept { return m_obstacle[static_cast<usize>(station)]; }
    [[nodiscard]] bool isDummy(BodyHandle body) const noexcept;
    [[nodiscard]] f32 doorAngle(const PhysicsWorld& world, Station door) const noexcept;
    // The crate, the ball and the block of stone of the loose station.
    [[nodiscard]] const std::vector<BodyHandle>& loose() const noexcept { return m_loose; }
    // Everything build() created.
    [[nodiscard]] const std::vector<BodyHandle>& bodies() const noexcept { return m_bodies; }
    [[nodiscard]] usize bodyCount() const noexcept { return m_bodies.size(); }

    static constexpr f32 kWallFaceZ = 1.0f; // near face of the wall, of the doors and of the slab, local z

private:
    struct Placed {
        BodyHandle body{};
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
    };
    BodyHandle add(PhysicsWorld& world, BodyType type, const Collider& collider, const PhysicsMaterial& material,
                   const math::Vec3& localPosition);
    BodyHandle addDummy(PhysicsWorld& world, Station station, const math::Vec3& localPosition);
    BodyHandle addDoor(PhysicsWorld& world, Station station, f32 x, bool locked);

    bool                    m_built{false};
    math::Vec3              m_origin{};
    std::vector<BodyHandle> m_bodies;
    std::vector<Placed>     m_movable; // what reset() puts back
    std::vector<BodyHandle> m_loose;
    std::array<BodyHandle, kStations>  m_dummy{};
    std::array<BodyHandle, kStations>  m_obstacle{};
    std::array<JointHandle, kStations> m_hinge{};
};

} // namespace agi::sandbox
