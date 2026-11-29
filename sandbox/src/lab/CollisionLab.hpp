#pragma once

#include "agi/Engine.hpp"

#include <string>
#include <vector>

namespace agi::sandbox {

// Collision Integrity Lab (v0.6.6): a small permanent bench where what the
// physics promises about joints, sensors, colliders and continuous collision
// can be tried by hand and is checked by tests. It is content, not engine:
// it only uses PhysicsWorld's public API and knows nothing of the game that
// hosts it (the village builds it on a platform of its own and calls tick()).
//
// The bench stands on its own floor, centred at the origin given to build(),
// 24 x 16 m, top at origin.y. Stations, in the bench's local x, z:
//
//   doors        (-9, -5)  a free door, a door that closes by itself, a locked door
//   mechanism    (-3, -5)  a lever that raises a gate; a pressure plate that does too
//   zone         ( 2, -5)  a spherical sensor that counts what crosses it
//   colliders    ( 7, -5)  a log (capsule), rocks (hulls), an L and a table (compounds), a ramp
//   connected    ( 7,  0)  a hanging chain, a welded pair, a tethered ball
//   corridor     (-9,  1)  a corner, steps and a thin wall to walk into
//   blade        ( 0,  1)  a dummy in the open and one behind a wall
//   range        (z = 5)   a launcher, a plate 2 cm thick and a wall behind it
//
// Nothing here runs when nothing moves: the bodies sleep, the sensors are
// idle, and tick() is a handful of reads.
class CollisionLab {
public:
    enum class Shot : u8 {
        Swept,   // RigidBody::sweptCcd: stopped at the plate
        Substeps // the default continuous collision: at this speed it passes through
    };

    // Counters since build(), for the HUD and the tests.
    struct Stats {
        u32 shotsFired{0};
        u32 shotsStopped{0}; // came to rest (or were removed) on the launcher's side of the plate
        u32 shotsPassed{0};  // got to the far side of the plate
        u32 zoneEnters{0};
        u32 zoneExits{0};
        u32 plateEnters{0};
    };

    void build(PhysicsWorld& world, const math::Vec3& origin);
    // Removes everything the lab created from the world it was built in.
    void destroy(PhysicsWorld& world);
    [[nodiscard]] bool built() const noexcept { return m_built; }

    // Once per fixed tick, before PhysicsWorld::stepFixed (it reads the
    // events of the step before): the mechanisms and the counters.
    void tick(PhysicsWorld& world, f32 dt);

    // ---- What a visitor can do -------------------------------------------------
    void fire(PhysicsWorld& world, Shot shot);
    void setDoorLocked(PhysicsWorld& world, bool locked);
    [[nodiscard]] bool doorLocked() const noexcept { return m_locked; }
    // Throws the lever over (it stays where it is thrown).
    void throwLever(PhysicsWorld& world, bool up);

    // ---- What can be read ---------------------------------------------------------
    [[nodiscard]] const Stats& stats() const noexcept { return m_stats; }
    [[nodiscard]] math::Vec3 origin() const noexcept { return m_origin; }
    // Where a visitor arrives (feet) and how they should be turned: the
    // north-west corner, looking along the doors with the mechanism, the zone
    // and the loose colliders behind them, on the side the sun lights. (The
    // first arrival point stood in the middle facing the range, with the
    // doors and the mechanism behind the visitor's back.)
    [[nodiscard]] math::Vec3 arrival() const noexcept { return m_origin + math::Vec3{-11.0f, 0.02f, -7.4f}; }
    static constexpr f32 kArrivalYawDeg   = 50.0f;
    static constexpr f32 kArrivalPitchDeg = 14.0f;
    [[nodiscard]] math::Vec3 local(const math::Vec3& p) const noexcept { return m_origin + p; }
    [[nodiscard]] f32 gateHeight(const PhysicsWorld& world) const noexcept { return world.jointPosition(m_gateRail); }
    [[nodiscard]] f32 leverAngle(const PhysicsWorld& world) const noexcept { return world.jointPosition(m_leverHinge); }
    [[nodiscard]] f32 doorAngle(const PhysicsWorld& world, u32 door) const noexcept {
        return door < 3u ? world.jointPosition(m_doorHinge[door]) : 0.0f;
    }
    [[nodiscard]] bool plateDown() const noexcept { return m_plateLoad != 0u; }
    // Where the last shot has been, tick by tick (for drawing its path).
    [[nodiscard]] const std::vector<math::Vec3>& trail() const noexcept { return m_trail; }
    [[nodiscard]] std::string statusLine(const PhysicsWorld& world) const;

    // Handles, for tests and debug views.
    [[nodiscard]] BodyHandle doorLeaf(u32 door) const noexcept { return door < 3u ? m_doorLeaf[door] : BodyHandle{}; }
    [[nodiscard]] BodyHandle lever() const noexcept { return m_lever; }
    [[nodiscard]] BodyHandle gate() const noexcept { return m_gate; }
    [[nodiscard]] BodyHandle plateCrate() const noexcept { return m_plateCrate; }
    [[nodiscard]] BodyHandle zoneBall() const noexcept { return m_zoneBall; }
    [[nodiscard]] BodyHandle openDummy() const noexcept { return m_openDummy; }
    [[nodiscard]] BodyHandle hiddenDummy() const noexcept { return m_hiddenDummy; }
    [[nodiscard]] BodyHandle lastShot() const noexcept { return m_lastShot; }
    [[nodiscard]] SensorHandle zone() const noexcept { return m_zone; }
    [[nodiscard]] SensorHandle plate() const noexcept { return m_plate; }
    [[nodiscard]] const std::vector<BodyHandle>& loose() const noexcept { return m_loose; }
    [[nodiscard]] const std::vector<JointHandle>& chain() const noexcept { return m_chain; }
    [[nodiscard]] JointHandle tether() const noexcept { return m_tether; }
    [[nodiscard]] usize bodyCount() const noexcept { return m_bodies.size(); }
    // Everything build() created (shots are not here: see lastShot()).
    [[nodiscard]] const std::vector<BodyHandle>& bodies() const noexcept { return m_bodies; }
    [[nodiscard]] f32 plateFaceX() const noexcept { return m_origin.x + kPlateX; }

    static constexpr f32 kPlateX     = 2.0f;   // near face of the thin plate of the range, local x
    static constexpr f32 kShotSpeed  = 250.0f; // m/s: 2.1 m a tick
    static constexpr f32 kShotRadius = 0.05f;
    static constexpr f32 kGateTravel = 1.6f;

private:
    BodyHandle add(PhysicsWorld& world, BodyType type, const Collider& collider, const PhysicsMaterial& material,
                   const math::Vec3& localPosition, const math::Quat& rotation = math::Quat::identity());
    JointHandle keep(JointHandle joint);
    void buildDoors(PhysicsWorld& world);
    void buildMechanism(PhysicsWorld& world);
    void buildColliders(PhysicsWorld& world);
    void buildConnected(PhysicsWorld& world);
    void buildCorridorAndBlade(PhysicsWorld& world);
    void buildRange(PhysicsWorld& world);

    bool                     m_built{false};
    bool                     m_locked{true};
    math::Vec3               m_origin{};
    Stats                    m_stats{};
    std::vector<BodyHandle>  m_bodies;  // everything the lab created
    std::vector<JointHandle> m_joints;
    std::vector<ShapeId>     m_shapes;
    std::vector<BodyHandle>  m_loose;   // the dynamic bodies of the collider station
    std::vector<JointHandle> m_chain;
    std::vector<math::Vec3>  m_trail;
    std::vector<BodyHandle>  m_onPlate; // scratch of tick()

    BodyHandle   m_doorLeaf[3]{};
    JointHandle  m_doorHinge[3]{};
    BodyHandle   m_lever{};
    JointHandle  m_leverHinge{};
    BodyHandle   m_gate{};
    JointHandle  m_gateRail{};
    BodyHandle   m_plateCrate{};
    BodyHandle   m_zoneBall{};
    BodyHandle   m_openDummy{};
    BodyHandle   m_hiddenDummy{};
    JointHandle  m_tether{};
    SensorHandle m_zone{};
    SensorHandle m_plate{};
    u32          m_plateLoad{0}; // bodies on the pressure plate

    struct ShotRecord {
        BodyHandle body{};
        f32        age{0.0f};
        bool       counted{false};
    };
    std::vector<ShotRecord> m_shots;
    BodyHandle              m_lastShot{};
};

} // namespace agi::sandbox
