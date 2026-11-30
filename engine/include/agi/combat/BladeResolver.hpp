#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include <array>
#include <span>
#include <vector>

namespace agi::combat {

// The blade and what is solid (v0.6.7A): the piece between "the pose the
// sword is asked to have" and "the pose it has". It does not know where the
// pose asked for comes from (today, the clock of an attack; later, an
// animation) nor what is done with a contact (today, the cut stops; later, an
// impulse and a reaction). docs/V0_6_7_BLADE_COLLISION.md has the method, the
// proofs, the tolerances and the limits.
//
// What it keeps, tick after tick:
//   - the sword is rigid: its length, width and thickness never change. What
//     gives way is the arm (the guard is drawn back along the blade, the blade
//     is turned), never the steel;
//   - the pose kept at the end of a tick was reached from the pose kept at the
//     end of the one before along a path that was swept, and that path is
//     the one poseAt() draws: a frame between two ticks shows a pose that was
//     looked at, not an interpolation of two poses that were;
//   - the wielder is never pushed and nothing is pushed by the sword: it is
//     the sword that stops or gives way. Bodies that move are swept as moving.

// The sword as an object. One source for what is drawn and what collides.
struct BladeShape {
    f32 length{1.35f};              // from the guard to the tip
    f32 halfWidth{0.036f};
    f32 halfThickness{0.008f};
    f32 hiltLength{0.238f};         // from the guard back to the end of the pommel
    f32 guardHalfWidth{0.085f};
    f32 guardHalfThickness{0.016f};

    // The capsule about the blade's axis that contains the blade (its corners
    // are this far from the axis), and the one that contains guard, grip and pommel.
    [[nodiscard]] f32 bladeRadius() const noexcept;
    [[nodiscard]] f32 hiltRadius() const noexcept;
};

// Where the sword is. `origin` is the pivot of the sword arm (the shoulder),
// `direction` (unit) the way the blade points and `grip` how far along it the
// guard is held: the sword lies on a line through the shoulder. Drawing the
// arm back is a smaller grip; the blade's length is not in here because it
// does not change.
struct BladePose {
    math::Vec3 origin{};
    math::Vec3 direction{0.0f, 0.0f, 1.0f};
    f32        grip{0.45f};

    [[nodiscard]] math::Vec3 guard() const noexcept { return origin + direction * grip; }
    [[nodiscard]] math::Vec3 tip(const BladeShape& shape) const noexcept { return origin + direction * (grip + shape.length); }
    [[nodiscard]] math::Vec3 pommel(const BladeShape& shape) const noexcept { return origin + direction * (grip - shape.hiltLength); }
    // The pose a fraction t of the way from a to b: the path that is swept
    // and the path that is drawn (the same function as RodMotion).
    [[nodiscard]] static BladePose between(const BladePose& a, const BladePose& b, f32 t) noexcept;
};

enum class BladeIntent : u8 {
    Carry, // held, raised, brought back: gives way to what is in the way
    Cut    // a blow: stops at the first thing it meets
};

// Where the sword is, from the pose asked for to none at all. Three things
// are told apart (v0.6.7C-R1), and the functions below name them:
//   - a pose that is clear of everything and in the hand: a weapon
//     (Free, Stopped, Yielded, Stowed);
//   - a pose that is clear but is not a weapon: the sword drawn back against
//     the wielder's own body, the only room there is (Withdrawn). It strikes
//     nothing and meets nothing until there is room for it again;
//   - no clear pose at all (Obstructed): the wielder's own room has something
//     in it. What is kept is where the sword would be withdrawn to; it is not
//     a free pose, is never called one (isClear()), and says how deep it is.
// Until v0.6.7C-R1 the last two were one: "the least bad pose", inside
// something, kept, drawn and able to strike like any other.
enum class BladeStatus : u8 {
    Free,      // the pose asked for
    Stopped,   // on the way to it, where something was met
    Yielded,   // another pose near it that is clear: the arm drew back, the blade turned
    Stowed,    // none near it: held close, in one of a few directions, the hand drawn back as far as it must (jumped to)
    Withdrawn, // none in the hand: flat against the wielder's body, inside the room the body itself has (jumped to)
    Obstructed // nowhere: something is in the wielder's own room. Not a free pose; penetration() says by how much
};
// The sword can strike and be struck: it is held as a weapon.
[[nodiscard]] constexpr bool bladeInHand(BladeStatus status) noexcept {
    return status == BladeStatus::Free || status == BladeStatus::Stopped || status == BladeStatus::Yielded || status == BladeStatus::Stowed;
}
[[nodiscard]] const char* bladeStatusName(BladeStatus status) noexcept;

// What the sword met. Enough for a kinetic response to be built on later
// (where, along which normal, how fast, which body), none of which is acted
// on here.
struct BladeContact {
    bool       touching{false};
    BodyHandle body{};
    BodyType   bodyType{BodyType::Static};
    u32        section{0};                  // 0: the blade, 1: the hilt
    math::Vec3 point{};                     // on the body, in the world
    math::Vec3 normal{0.0f, 1.0f, 0.0f};    // unit, from the body towards the sword
    f32        time{1.0f};                  // fraction of the tick's motion travelled when they met
    f32        along{0.0f};                 // where on the sword: metres from the guard towards the tip (negative: on the hilt)
    math::Vec3 closing{};                   // velocity of that point of the sword relative to the body, m/s
};

struct BladeTuning {
    f32 skin{0.004f};             // the sword stops this far from a body (RodCastParams::skin)
    f32 clearance{0.008f};        // what a pose it gives way to keeps from the body it gave way to
    f32 minGrip{0.25f};           // the guard is never held closer to the shoulder than this
    f32 maxObstacleSpeed{10.0f};  // m/s: bodies faster than this near the sword are taken as standing where they are
    f32 maxTravel{1.0f};          // m: a pivot that moves further than this in one tick was teleported
    f32 maxLag{0.25f};            // m: how far the pose kept may trail the pivot before the sword is placed anew
    u32 attempts{4};              // poses tried per tick when the first is not free
    // Stowed (v0.6.7C-R1): how far behind the shoulder the guard may be drawn
    // when the sword does not fit at arm's length (the hand goes back, or up
    // over the shoulder for a blade that points down beside the body).
    f32 maxDrawBack{0.30f};       // m
    // Withdrawn: how far behind the body's axis the sword lies (less if it
    // would not fit inside the body's room there).
    f32 bodyOffset{0.12f};        // m
    // The way back (v0.6.7C-R1). A sword the world put somewhere else returns
    // to the pose it rests in as a movement of the arm, turning no faster
    // than this, not in one tick (it used to: up to 113 degrees between two
    // frames). Only at rest (BladeRequest::atRest) and only on the way back:
    // a sword that is where it is asked to be follows the pose asked for as
    // it always did. 0: at once.
    f32 returnRate{15.708f};      // rad/s (900 degrees)
};

struct BladeRequest {
    BladePose   wanted{};
    BladeIntent intent{BladeIntent::Carry};
    // The wielder's up and aim: where to turn a blade that points straight at
    // a wall, and where the stowed poses are.
    math::Vec3  up{0.0f, 1.0f, 0.0f};
    math::Vec3  forward{0.0f, 0.0f, 1.0f};
    f32         dt{1.0f / 120.0f};
    // The wielder's own room (v0.6.7C-R1): a capsule from `bodyFeet` along
    // `up`, which whoever moves the wielder keeps clear of everything. Where
    // the sword is withdrawn to when no pose in the hand is clear. A height
    // of 0: the wielder has none to offer (a fixture, a test).
    math::Vec3  bodyFeet{};
    f32         bodyHeight{0.0f};
    f32         bodyRadius{0.0f};
    // The pose asked for is one the sword rests in (idle, on guard): nobody
    // is cutting. The way back to it is made at BladeTuning::returnRate.
    bool        atRest{false};
};

// Work of the last resolve() (and of the probes since the tick began).
struct BladeStats {
    u32 candidates{0};  // bodies near the motion
    u32 casts{0};       // body x motion sweeps
    u32 evaluations{0}; // exact distances measured
    u32 attempts{0};    // poses tried
    u32 reused{0};      // resolves answered from the tick before: nothing had changed
};

class BladeResolver {
public:
    BladeResolver();

    [[nodiscard]] BladeShape& shape() noexcept { return m_shape; }
    [[nodiscard]] const BladeShape& shape() const noexcept { return m_shape; }
    [[nodiscard]] BladeTuning& tuning() noexcept { return m_tuning; }
    [[nodiscard]] const BladeTuning& tuning() const noexcept { return m_tuning; }

    // The next resolve() places the sword without a path from where it was
    // (first use, respawn, a scene reloaded).
    void invalidate() noexcept;
    // The pose kept becomes the one this tick's motion starts from.
    void beginTick() noexcept;

    // What is first met on the way from where this tick began to `target`.
    // Changes nothing but the statistics. `touching` false: the way is free.
    [[nodiscard]] BladeContact probe(const BladePose& target, const PhysicsWorld& world, const QueryFilter& filter, f32 dt);

    // Takes the sword from where this tick began to the pose asked for, or as
    // near it as the world allows. Called again in the same tick it starts
    // from the same place: the last answer is the one kept.
    BladeStatus resolve(const BladeRequest& request, const PhysicsWorld& world, const QueryFilter& filter);

    [[nodiscard]] bool valid() const noexcept { return m_valid; }
    [[nodiscard]] const BladePose& pose() const noexcept { return m_pose; }           // kept
    [[nodiscard]] const BladePose& startPose() const noexcept { return m_start; }     // where this tick began
    [[nodiscard]] const BladePose& wantedPose() const noexcept { return m_wanted; }   // asked for in the last resolve()
    [[nodiscard]] BladeStatus status() const noexcept { return m_status; }
    [[nodiscard]] const BladeContact& contact() const noexcept { return m_contact; }  // of the last resolve()
    // True if the last resolve() placed the sword instead of moving it: there
    // is no path to draw between the two poses.
    [[nodiscard]] bool snapped() const noexcept { return m_snapped; }
    // How deep the pose kept is in something, m: 0 unless Obstructed.
    [[nodiscard]] f32 penetration() const noexcept { return m_penetration; }
    // The pose kept is clear of everything: a free pose. False only when Obstructed.
    [[nodiscard]] bool isClear() const noexcept { return m_status != BladeStatus::Obstructed; }
    // The sword is a weapon now: it can strike and what it meets is a contact.
    [[nodiscard]] bool inHand() const noexcept { return bladeInHand(m_status); }
    [[nodiscard]] const BladeStats& stats() const noexcept { return m_stats; }

    // The pose to draw a fraction `alpha` of the way through the last tick:
    // on the path that was swept (the pose kept, if the sword was placed).
    [[nodiscard]] BladePose poseAt(f32 alpha) const noexcept;

    // The solid volumes at a pose: [0] the blade, [1] the hilt.
    [[nodiscard]] std::array<Capsule, 2> solids(const BladePose& pose) const noexcept;

private:
    struct Candidate {
        BodyHandle handle{};
        AABB       bounds{};   // of everything the body passes through in this tick
        BodyStart  start{};    // where it was when the tick began
        bool       moves{false};
    };
    struct Tracked {
        BodyHandle handle{};
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
    };
    struct Plane {
        math::Vec3 point{};
        math::Vec3 normal{0.0f, 1.0f, 0.0f};
    };

    [[nodiscard]] std::array<RodSection, 2> sections() const noexcept;
    [[nodiscard]] RodCastParams castParams() const noexcept;
    void gather(const AABB& bounds, const PhysicsWorld& world, const QueryFilter& filter, f32 dt);
    void ensureGathered(const BladePose& from, const BladePose& to, const PhysicsWorld& world, const QueryFilter& filter, f32 dt);
    [[nodiscard]] RodCastHit sweep(const BladePose& from, const BladePose& to, const PhysicsWorld& world);
    // The deepest overlap of a pose that does not move, bodies where they are now (hit false: it is clear).
    [[nodiscard]] RodCastHit overlapAt(const BladePose& pose, const PhysicsWorld& world);
    [[nodiscard]] BladeContact contactOf(const RodCastHit& hit, const BladePose& from, const BladePose& to, const PhysicsWorld& world,
                                         f32 dt) const noexcept;
    // The plane to give way to after a contact: the contact's own, where it
    // will be when the tick ends, if the shoulder is well in front of it;
    // else the plane of the body that faces the shoulder.
    [[nodiscard]] Plane planeOf(const RodCastHit& hit, const math::Vec3& shoulder, const PhysicsWorld& world) const noexcept;
    [[nodiscard]] bool project(const BladePose& wanted, std::span<const Plane> planes, const math::Vec3& up, BladePose& out) const noexcept;
    // The pose flat against the wielder's body, inside its own room; false if the sword does not fit there.
    [[nodiscard]] bool bodyPose(const BladeRequest& request, BladePose& out) const noexcept;
    void place(const BladeRequest& request, const PhysicsWorld& world, const QueryFilter& filter);
    void finish(const PhysicsWorld& world);

    BladeShape   m_shape{};
    BladeTuning  m_tuning{};
    BladePose    m_pose{};
    BladePose    m_start{};
    BladePose    m_wanted{};
    BladeStatus  m_status{BladeStatus::Free};
    BladeContact m_contact{};
    BladeStats   m_stats{};
    f32          m_penetration{0.0f};
    bool         m_valid{false};
    bool         m_snapped{true};

    AABB                    m_gathered{};
    bool                    m_hasGathered{false};
    // The last resolve() left the sword where it was: with the same pose asked
    // for and the same bodies near, all of them still, the next one is the same.
    struct Steady {
        BladePose   wanted{};
        BladeIntent intent{BladeIntent::Carry};
        u64         bodies{0}; // which bodies were near
        bool        valid{false};
    };
    Steady                  m_steady{};
    u64                     m_nearBodies{0};  // of the last gather
    bool                    m_nearMoving{false};
    std::vector<Candidate>  m_candidates;
    std::vector<Tracked>    m_tracked;
    std::vector<BodyHandle> m_scratch;
};

} // namespace agi::combat
