#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/physics/RigidBody.hpp"
#include "agi/physics/SpatialQuery.hpp"

namespace agi {

// Sensors and contact events (v0.6.6): what gameplay hears of bodies meeting
// volumes and each other, without callbacks. Everything here is a list or a
// state read after PhysicsWorld::stepFixed(); nothing calls back into the game
// from inside the step.

// ---- Sensors ------------------------------------------------------------------
// A sensor is a volume that bodies pass through freely and that knows which
// bodies are inside it. It is not a body: it is not in bodies(), takes no part
// in collision, is not hit by raycasts or overlap queries, and costs nothing
// to a world that has none.
struct SensorTag;
using SensorHandle = Handle<SensorTag>;

struct SensorDesc {
    // Collider::makeBox or Collider::makeSphere (a capsule too, from 6.6D on).
    Collider    shape{};
    math::Vec3  position{};
    math::Quat  rotation{math::Quat::identity()};
    // Which bodies it sees: the body's type must be in bodyTypes and the two
    // category/mask pairs must accept each other, as for a spatial query.
    // By default kinematic and dynamic bodies of every category; ignoreBody
    // leaves one body out (the owner of a volume attached to it).
    QueryFilter filter{0xFFFFFFFFu, 0xFFFFFFFFu, static_cast<u8>(kQueryKinematic | kQueryDynamic), {}};
    u64         userData{0};
    bool        enabled{true};
};

struct Sensor {
    Collider    shape{};
    math::Vec3  position{};
    math::Quat  rotation{math::Quat::identity()};
    QueryFilter filter{};
    u64         userData{0};
    bool        enabled{true};
    // Internal (PhysicsWorld).
    bool        dirty{true};  // moved, edited or new: looked at whole in the next step
    u32         proxy{0xFFFFFFFFu};
    u32         stamp{0};
};

enum class SensorEventType : u8 {
    Enter, // the body was not inside when the step began and was inside at some point of it
    Exit   // the body was inside (before the step or during it) and is not inside as the step ends
};

// Why a body is no longer inside.
enum class SensorExitReason : u8 {
    Left          = 0, // it moved out, the sensor moved away, or the filter no longer accepts it
    BodyRemoved   = 1, // `body` is a stale handle
    SensorRemoved = 2, // `sensor` is a stale handle
};

struct SensorEvent {
    SensorEventType  type{SensorEventType::Enter};
    SensorExitReason reason{SensorExitReason::Left}; // Exit only
    SensorHandle     sensor{};
    BodyHandle       body{};
    u64              userData{0}; // the sensor's SensorDesc::userData
};

// ---- Contact events ---------------------------------------------------------------
// For bodies with RigidBody::reportContacts: when a body starts and stops
// touching another. "Touching" is having a contact manifold in some substep
// of the step; a sleeping pair goes on touching.
enum class ContactEventType : u8 {
    Begin,
    End
};

struct ContactEvent {
    ContactEventType type{ContactEventType::Begin};
    bool             bodyRemoved{false}; // End only: one of the two was removed (its handle is stale)
    BodyHandle       bodyA{};            // the body in the lower slot
    BodyHandle       bodyB{};
    // Begin: the highest normal impulse (N*s, all points together) of a
    // substep of the step in which the contact began. End: 0.
    f32              peakNormalImpulse{0.0f};
};

// A pair that is touching now (the state between Begin and End).
struct ContactPair {
    BodyHandle bodyA{};
    BodyHandle bodyB{};
    // Highest normal impulse of a substep of the last step in which the pair
    // was solved; 0 while both sleep.
    f32        peakNormalImpulse{0.0f};
};

} // namespace agi
