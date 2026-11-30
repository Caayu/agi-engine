#pragma once

#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/Contact.hpp"
#include "agi/physics/DynamicAabbTree.hpp"
#include "agi/physics/Joint.hpp"
#include "agi/physics/PairTracker.hpp"
#include "agi/physics/Sensor.hpp"
#include "agi/physics/SpatialQuery.hpp"
#include "agi/physics/RigidBody.hpp"
#include "agi/scene/Scene.hpp"
#include <array>
#include <span>
#include <vector>

namespace agi {

// How computeBroadphasePairs() finds candidate pairs. Every mode returns the
// same pairs in the same order (ADR 0007); only the cost differs.
enum class BroadphaseMode : u8 {
    Auto        = 0, // BruteForce below kAutoTreeMinBodies bodies, DynamicTree from there on
    DynamicTree = 1, // tree descents (movable x movable, movable x static)
    BruteForce  = 2  // the v0.3 packed O(N^2) loop
};
// Measured crossover (v0.4, Release, uniform dense workload): the packed
// quadratic loop wins at 128 bodies (8 vs 12 us), the trees from ~300 on.
inline constexpr usize kAutoTreeMinBodies = 256;

struct PhysicsConfig {
    math::Vec3 gravity{0.0f, -9.81f, 0.0f};
    f32        fixedDeltaTime{1.0f / 120.0f};
    u32        maxSubStepsPerFrame{8};
    u32        velocityIterations{16};
    u32        positionIterations{5};
    f32        restitutionVelocityThreshold{1.0f}; // Below 1.0 m/s inelastic to prevent micro-bounce jitter
    f32        penetrationSlop{0.003f};
    f32        positionCorrectionBeta{0.35f};
    bool       enableWarmStarting{true};
    bool       enableSleeping{true};
    // v0.5: strength of kinematic bodies. A kinematic body has infinite mass,
    // so pressing a dynamic body against something that cannot yield (a
    // static, another kinematic, a jammed pile) has no solution and an
    // unbounded contact impulse. Each kinematic-dynamic contact is therefore
    // limited to the impulse that stops the dynamic body's approach plus this
    // acceleration (m/s^2) on its mass for the step: enough to carry a stack
    // of about kinematicPushAcceleration / |gravity| equal bodies. Past the
    // limit the contact yields: the kinematic body moves through the dynamic
    // one instead of driving it into the obstacle. Infinity restores the
    // unbounded v0.4 contact.
    f32        kinematicPushAcceleration{250.0f};
    // v0.6.1: closing speed (m/s, along the contact normal) from which a
    // contact of a body with RigidBody::reportImpacts is an impact. Resting
    // and sliding contacts close at the gravity of one step (0.08 m/s at 1 g
    // and 120 Hz) and never reach it.
    f32        impactSpeedThreshold{1.0f};
    // v0.4: pair-finding strategy. The trees are maintained in every mode
    // (spatial queries use them); BruteForce/DynamicTree force one path for
    // A/B comparison and validation.
    BroadphaseMode broadphaseMode{BroadphaseMode::Auto};
};

// One hard contact of a body that asked to hear of them (v0.6.1): what the
// two bodies were doing at the contact when the solver met it, before it
// answered. This is the physical evidence gameplay has of a collision; what
// it means (damage, sound) is decided by whoever reads it.
//
// Everything is measured at `point`, the centre of the contact patch.
// `closingSpeed` is the speed at which the two surfaces approached there along
// the normal, with the gravity of the step itself left out (as the
// restitution does), and `effectiveMass` the mass the pair presents to that
// motion, 1 / (1/mA + 1/mB + the rotational terms): the mass of the moving
// body when the other one cannot move and the patch is under its centre,
// less when it is struck off-centre and partly just starts to turn.
// energy() is therefore the kinetic energy of the *relative* motion along the
// normal, not the energy of either body: two bodies moving together at any
// speed have none.
struct ContactImpact {
    BodyHandle bodyA{};
    BodyHandle bodyB{};
    math::Vec3 point{};
    math::Vec3 normal{0.0f, 1.0f, 0.0f}; // unit, from A towards B
    f32        closingSpeed{0.0f};        // m/s, >= 0 (some point of the patch closed above the threshold)
    f32        effectiveMass{0.0f};       // kg
    f32        approachA{0.0f};           // m/s of A's surface at the point towards B (negative: moving away)
    f32        approachB{0.0f};           // m/s of B's surface at the point towards A
    [[nodiscard]] f32 energy() const noexcept { return 0.5f * effectiveMass * closingSpeed * closingSpeed; } // J
};

// Candidate pair of dense body indices, indexA < indexB. The list is sorted
// by (indexA, indexB): the order the v0.3 quadratic loop produced, which the
// solver (Gauss-Seidel) and the golden trajectories depend on.
struct BroadphasePair {
    u32 indexA{0};
    u32 indexB{0};
};

// Counters of the last broadphase update (v0.4). Refresh counters also
// include the flush at the end of stepFixed().
struct BroadphaseStats {
    u32 proxiesRefreshed{0};  // queued proxies whose bounds were recomputed
    u32 proxiesReinserted{0}; // leaves moved because the tight box left its fat box
    u32 treeTransfers{0};     // proxies inserted, parked or moved between trees
    u32 staticRebuilds{0};    // SAH rebuilds of the static tree (after bulk changes)
    u32 movableRebuilds{0};   // SAH rebuilds of the movable tree (after bulk insert/remove)
    u32 queriers{0};          // finite-mass bodies in the trees
    bool treePairs{false};    // pairs came from the trees (false: quadratic loop)
    u32 candidates{0};        // leaves visited by pair queries (fat-box overlaps)
    // Pairs after the exact AABB, mass and filter tests. Inside stepFixed()
    // (v0.5.1) a mostly resting world lists only the pairs that hold an active
    // body, and a world with nothing active lists none.
    u32 pairs{0};
    u32 staticProxies{0};
    u32 movableProxies{0};
    u32 parkedProxies{0};     // bodies with NaN bounds: kept out of the trees
    i32 staticHeight{0};
    i32 movableHeight{0};
};

// Result of one physics -> scene synchronization (ADR 0004).
struct PhysicsSyncStats {
    u32 inspected{0};   // change-list entries visited (includes stale entries)
    u32 applied{0};     // entity transforms written
    u32 staleLinks{0};  // bodies whose linked entity no longer exists (link cleared)
};

// Counters of the last stepFixed(), for tests and benchmarks.
struct PhysicsStepStats {
    u32 ccdSubSteps{0};
    u32 manifolds{0};          // manifolds of the last substep
    u32 warmStartedManifolds{0}; // manifolds of the last substep that matched the cache
    u32 kinematicYields{0};      // kinematic-dynamic manifolds of the last substep that hit their impulse limit
    // v0.5.1: what the last substep had to simulate. A sleeping body costs
    // none of it; a world with nothing awake and no kinematic body in motion
    // runs no broadphase, narrowphase or solver at all.
    u32 awakeBodies{0};        // dynamic bodies awake at the end of the substep
    u32 sleepingBodies{0};     // dynamic bodies asleep at the end of the substep
    u32 activePairs{0};        // broadphase pairs handed to the narrowphase
    u32 contactPoints{0};      // contact points handed to the solver
    u32 velocityIterations{0}; // solver passes run (0 when there was no contact)
    u32 joints{0};             // v0.6.6: joints solved by the last substep (those with an awake body)
    u32 sweptBodies{0};        // v0.6.6: bodies swept (RigidBody::sweptCcd) in the step, all substeps
    u32 sweptHits{0};          // v0.6.6: of those, how many were stopped at something
    u32 sensorOverlaps{0};     // v0.6.6: (sensor, body) pairs inside as the step ended
    u32 contactPairs{0};       // v0.6.6: pairs of reported bodies touching as the step ended
    // Bodies woken by the world since the previous stepFixed() returned:
    // wake-up propagation inside the step plus support changes before it
    // (removal, teleport, filter, gravity). Explicit RigidBody::wakeUp() calls
    // are not counted.
    u32 wokenBodies{0};
};

class PhysicsWorld {
public:
    explicit PhysicsWorld(PhysicsConfig config = {});

    // Removes every body and invalidates all outstanding BodyHandles.
    void clear();

    // Bodies live in a generational SlotMap (ADR 0003): lookups are O(1),
    // stale handles return nullptr, and removal is swap-and-pop. Pointers,
    // references and spans expire on create/remove; keep BodyHandle and
    // reacquire after structural changes. Main thread only.
    BodyHandle createBody(
        BodyType type,
        const Collider& collider,
        const PhysicsMaterial& material,
        const math::Vec3& position,
        const math::Quat& rotation = math::Quat::identity(),
        EntityHandle linkedEntity = {}
    );
    // Returns false for null/stale handles. v0.6.6: the joints of the body
    // are removed with it (their handles go stale) and what they were
    // attached to wakes.
    bool removeBody(BodyHandle handle) noexcept;

    // ---- Joints (v0.6.6) -------------------------------------------------------
    // Constraints between two bodies, at least one of them dynamic, solved
    // with the contacts (see Joint.hpp for the four types). The helpers take
    // world-space points and axes at the bodies' current poses; createJoint()
    // takes local frames. A null handle is returned for a stale body, a body
    // jointed to itself, two bodies that cannot move, or non-finite input.
    //
    // Contracts:
    //   - Jointed bodies do not collide with each other unless
    //     JointDesc::collideConnected. They still collide with everything else.
    //   - Jointed bodies sleep and wake as one island: a sleeping body wakes
    //     when what it is jointed to wakes, moves (kinematic), is teleported,
    //     edited or removed, and when a joint of its own is created, edited
    //     (getJointMut) or removed. A body hanging from a joint counts as held.
    //   - Removing a body removes its joints. A joint whose two bodies both
    //     stopped being dynamic is kept and does nothing.
    //   - The contacts are solved after the joints in every pass: where a
    //     joint and a contact disagree (a door pushed into its frame), the
    //     contact wins and the joint gives.
    //   - Cost: one activity check per joint per substep, and the solver only
    //     for joints with an awake body.
    JointHandle createJoint(const JointDesc& desc);
    // Keeps the distance between two world points of the bodies inside
    // [minLength, maxLength]; a negative value means the current distance.
    JointHandle createDistanceJoint(BodyHandle bodyA, BodyHandle bodyB, const math::Vec3& worldAnchorA,
                                    const math::Vec3& worldAnchorB, f32 minLength = -1.0f, f32 maxLength = -1.0f);
    // Welds the bodies in the relative pose they have now.
    JointHandle createFixedJoint(BodyHandle bodyA, BodyHandle bodyB);
    // Hinge through worldPivot about worldAxis; the angle is 0 at the poses
    // the bodies have now and grows as B turns about the axis (right hand).
    JointHandle createHingeJoint(BodyHandle bodyA, BodyHandle bodyB, const math::Vec3& worldPivot, const math::Vec3& worldAxis);
    // B slides along worldAxis (fixed in A) without turning; translation 0 is
    // where B is now.
    JointHandle createSliderJoint(BodyHandle bodyA, BodyHandle bodyB, const math::Vec3& worldAxis);
    bool removeJoint(JointHandle handle) noexcept;
    [[nodiscard]] const Joint* getJoint(JointHandle handle) const noexcept { return m_joints.get(handle); }
    // For editing limits, motor and collideConnected. Wakes both bodies.
    [[nodiscard]] Joint* getJointMut(JointHandle handle) noexcept;
    [[nodiscard]] bool isAlive(JointHandle handle) const noexcept { return m_joints.contains(handle); }
    [[nodiscard]] usize jointCount() const noexcept { return m_joints.size(); }
    [[nodiscard]] std::span<const Joint> joints() const noexcept { return m_joints.dense(); }
    [[nodiscard]] JointHandle jointHandleAt(usize denseIndex) const noexcept { return m_joints.handleAt(denseIndex); }
    // Hinge angle (rad), slider translation (m) or distance (m) at the
    // bodies' current poses; 0 for a fixed joint or a stale handle.
    [[nodiscard]] f32 jointPosition(JointHandle handle) const noexcept;
    // World anchors on the two bodies and the joint's axis (for a Distance
    // joint, the direction from A's anchor to B's), for tools and debug views.
    bool jointWorldFrame(JointHandle handle, math::Vec3& anchorA, math::Vec3& anchorB, math::Vec3& axis) const noexcept;

    [[nodiscard]] const RigidBody* getBody(BodyHandle handle) const noexcept { return m_bodies.get(handle); }
    // Mutable access marks the body pose as changed (conservatively), so any
    // pose write through the returned pointer reaches the Scene on the next
    // syncToScene(). Writes made after that sync need a new acquisition.
    // It is also what lets the next step notice an edit that sleeping bodies
    // depend on (see "Sleeping" below): write through a fresh acquisition,
    // not through a pointer kept from an earlier tick.
    [[nodiscard]] RigidBody* getBodyMut(BodyHandle handle) noexcept;
    [[nodiscard]] bool isAlive(BodyHandle handle) const noexcept { return m_bodies.contains(handle); }

    // External pose change (teleport): normalizes rotation, wakes a dynamic
    // body and marks the pose changed. Velocities are preserved. Sleeping
    // bodies around the old and the new pose wake in the next step.
    bool teleportBody(BodyHandle handle, const math::Vec3& position, const math::Quat& rotation) noexcept;
    // Links/unlinks (null entity) a body; marks the pose changed so a new link
    // receives the current pose. Returns false for a stale body handle.
    bool setLinkedEntity(BodyHandle handle, EntityHandle entity) noexcept;

    // Advances simulation using fixed-timestep accumulator (for variable-FPS game loops).
    // Forces are consumed by the next fixed step; continuous inputs must be
    // reapplied per fixed tick, not once per variable render frame.
    u32 step(f32 frameDeltaTime);

    // Executes one fixed step with bounded discrete CCD substeps. Non-finite
    // or non-positive dt is ignored. Reproducibility is limited to a fixed build.
    //
    // Continuous collision (two mechanisms, both bounded):
    //   - Substeps (the default, every body with enableCcd): the step is
    //     split so that the fastest such body moves at most 45% of its inner
    //     radius (never less than 5 cm) per substep, up to 16 substeps. Every
    //     body in the world pays for them, and a body that needs more than 16
    //     can still pass through something thin.
    //   - Sweep (v0.6.6, bodies with RigidBody::sweptCcd): the body alone is
    //     advanced along its path, turning included, against everything it
    //     may collide with (static, kinematic and dynamic bodies, moving or
    //     not), and stopped at the first touch with the impulse of that
    //     impact, up to four impacts per substep. It asks for no substeps. A
    //     swept impact is listed in impacts() and in the contact events like
    //     any other. Once the body touches something only its centre is
    //     guaranteed not to cross it (ContinuousCollision.cpp).
    // Neither is a promise that nothing ever tunnels: a kinematic body moved
    // by its velocity is not swept, and a teleport is not a motion.
    void stepFixed(f32 dt);

    // Broadphase (v0.4, ADR 0007): every pair of bodies whose world AABBs
    // overlap (closed intervals), at least one with finite mass, accepted by
    // both CollisionFilters; sorted by (indexA, indexB). Exactly the pairs and
    // order of computeBroadphasePairsReference(). Static bodies live in one
    // dynamic AABB tree (boxes + 2 cm), kinematic/dynamic ones in another (fat
    // boxes); candidates come from descending movable x movable and movable x
    // static (config().broadphaseMode picks trees or the quadratic loop).
    // Main thread only.
    void computeBroadphasePairs(std::vector<BroadphasePair>& outPairs);
    // The v0.3 O(N^2) loop, kept as test oracle and benchmark reference.
    // Uses a world-owned bounds scratch buffer: not reentrant.
    void computeBroadphasePairsReference(std::vector<BroadphasePair>& outPairs);
    // Applies queued proxy updates (creation, pose/filter/type changes) to the
    // trees. stepFixed() and computeBroadphasePairs() do it; call it after bulk
    // edits to make the next queries take the fast path. May allocate.
    void updateBroadphase();
    [[nodiscard]] usize pendingProxyUpdates() const noexcept { return m_proxyQueue.size(); }
    [[nodiscard]] const BroadphaseStats& lastBroadphaseStats() const noexcept { return m_bpStats; }
    [[nodiscard]] const DynamicAabbTree& staticTree() const noexcept { return m_trees[kTreeStatic]; }
    [[nodiscard]] const DynamicAabbTree& movableTree() const noexcept { return m_trees[kTreeMovable]; }
    [[nodiscard]] usize broadphaseBytes() const noexcept;

    // Changes the body's pair/query filter. Returns false for a stale handle.
    bool setCollisionFilter(BodyHandle handle, const CollisionFilter& filter) noexcept;

    // Copies the poses of bodies changed since the last sync into their linked
    // entities (position and rotation; scale stays Scene-owned). Physics is the
    // authority for linked entity pose: Scene-side writes to a linked entity's
    // position/rotation are not detected; move the body with teleportBody().
    // Cost is proportional to the number of changed bodies (ADR 0004).
    PhysicsSyncStats syncToScene(Scene& scene);
    // Copies every linked pose regardless of change state (recovery, load,
    // validation) and clears the change list.
    PhysicsSyncStats syncToSceneFull(Scene& scene);
    // Marks every body changed (e.g. after bulk external edits).
    void markAllPosesDirty();
    [[nodiscard]] usize pendingPoseChanges() const noexcept { return m_dirtyList.size(); }

    // Is the body held, by a contact of the last substep, against moving
    // along -up? True when one of its active manifolds has a normal (taken
    // towards the body) within minUpDot of the unit direction `up`. A zero
    // or non-finite `up`, a stale handle and a sleeping body (it has no
    // manifolds) report false.
    [[nodiscard]] bool isSupported(BodyHandle handle, const math::Vec3& up, f32 minUpDot = 0.60f) const noexcept;
    // isSupported() against the body's own gravity (v0.6.6): "up" is
    // -RigidBody::effectiveGravity(config().gravity), so a body that falls
    // towards a wall or a ceiling is grounded on it. A weightless body
    // (no gravity of its own) has no ground and reports false. Until v0.6.5
    // "up" was world +Y whatever the body's gravity.
    [[nodiscard]] bool isGrounded(BodyHandle handle, f32 minUpDot = 0.60f) const noexcept;

    // ---- Sleeping (v0.5.1) ---------------------------------------------------
    // Dynamic bodies that touch (overlapping world AABBs, filters permitting)
    // form an island. An island falls asleep as a whole once every body in it
    // has been slow for kTimeToSleep and none overlaps a kinematic body in
    // motion. A sleeping body is frozen: no integration, no narrowphase, no
    // solver, no manifolds; spatial queries still report it.
    // v0.6.6: slow is not enough. A body that its gravity and the forces
    // applied for the step would move (more than 0.01 m/s^2) sleeps only
    // while the contacts of the substep hold at least half of that push; a
    // weightless body may sleep where it floats. So a sleeping body under
    // gravity is always a held one, whatever direction its gravity has.
    //
    // It wakes, together with everything that touches it directly or through
    // other sleeping bodies, when:
    //   - RigidBody::wakeUp/applyForce*/applyImpulse* is called on it;
    //   - an awake dynamic body or a kinematic body in motion overlaps it;
    //   - a body it may rest on is removed, teleported, created, or changed
    //     through getBodyMut()/setCollisionFilter() (pose, collider, type or
    //     filter), or the body itself is edited that way (pose, velocity,
    //     gravityScale, gravityOverride, canSleep);
    //   - config().gravity changes (bodies with gravityScale != 0).
    // Removal and wakeBody()/wakeBodiesInAabb() take effect at once; the other
    // edits are noticed by the next stepFixed(), which also carries every
    // wake-up through the island. Do not set RigidBody::isSleeping by hand.
    //
    // Returns false for a stale handle or a body that is not dynamic.
    bool wakeBody(BodyHandle handle) noexcept;
    // Wakes every sleeping body whose world AABB overlaps `box` (area effects:
    // blasts, gravity or telekinesis volumes). Returns how many were asleep.
    usize wakeBodiesInAabb(const AABB& box) noexcept;

    // ---- Spatial queries (v0.4) --------------------------------------------
    // All queries are const, main thread only, and see every body as of the
    // last write: bodies changed since the last updateBroadphase() are tested
    // exhaustively (linear in pendingProxyUpdates()), the rest through the
    // trees. Invalid input (NaN, negative distance/radius, zero direction)
    // returns no hit / no result. Results are the same as a brute-force loop
    // over SpatialQuery predicates; overlap output order is unspecified.

    // Closest hit along the ray. Ties at equal distance go to the body with
    // the highest dense index (the v0.3 linear loop's rule). On a miss,
    // distance == maxDistance and hit == false.
    [[nodiscard]] RaycastHit raycast(
        const math::Vec3& origin,
        const math::Vec3& direction,
        f32 maxDistance = 200.0f,
        BodyHandle ignoreBody = {}) const noexcept;
    [[nodiscard]] RaycastHit raycast(
        const math::Vec3& origin,
        const math::Vec3& direction,
        f32 maxDistance,
        const QueryFilter& filter) const noexcept;

    // Bodies whose world AABB overlaps `box`. Clears `out`; returns its size.
    usize overlapAabb(const AABB& box, std::vector<BodyHandle>& out, const QueryFilter& filter = {}) const;
    // Bodies whose collider touches the shape (exact).
    usize overlapSphere(const math::Vec3& center, f32 radius, std::vector<BodyHandle>& out,
                        const QueryFilter& filter = {}) const;
    usize overlapCapsule(const Capsule& capsule, std::vector<BodyHandle>& out, const QueryFilter& filter = {}) const;
    usize overlapBox(const math::Vec3& center, const math::Vec3& halfExtents, const math::Quat& rotation,
                     std::vector<BodyHandle>& out, const QueryFilter& filter = {}) const;

    // Linear shape casts (translation only, finite maxDistance) returning the
    // first body hit; same tie rule as raycast. A shape already touching a
    // body reports distance 0 (startPenetrating if overlapping).
    [[nodiscard]] ShapeCastHit sphereCast(const math::Vec3& center, f32 radius, const math::Vec3& direction,
                                          f32 maxDistance, const QueryFilter& filter = {}) const noexcept;
    [[nodiscard]] ShapeCastHit capsuleCast(const Capsule& capsule, const math::Vec3& direction,
                                           f32 maxDistance, const QueryFilter& filter = {}) const noexcept;

    // v0.6.7: a rod (sections of one line, each with its thickness: a blade
    // and its hilt) taken from one pose to another, moving and turning as it
    // goes. The first body a section comes within params.skin of, and when;
    // or, if a section starts in a body, the body it is deepest in and the
    // way out (SpatialQuery::castRodMotion has the method and its limits).
    // Bodies are taken where they are: a caller that knows where a body was
    // when the motion began uses the per-body cast. `scratch` is working
    // memory (no allocation once it has grown); steps counts the distance
    // evaluations of the whole query.
    [[nodiscard]] RodCastHit castRodMotion(const RodMotion& motion, std::span<const RodSection> sections, const RodCastParams& params,
                                           std::vector<BodyHandle>& scratch, const QueryFilter& filter = {}) const;

    // ---- Sensors (v0.6.6) ------------------------------------------------------
    // Volumes without collision response that know which bodies are inside
    // them (Sensor.hpp). A sensor is not a body: no pair, no manifold, not
    // seen by raycasts or overlaps, and a world without sensors pays nothing.
    //
    // Enter and Exit are events, listed by sensorEvents() after each
    // stepFixed() and valid until the next one. Staying inside is a state,
    // not an event: sensorOverlaps() and sensorContains(). Contracts:
    //   - One Enter when a body is found inside and one Exit when it no
    //     longer is, however many substeps the step had: a body that crosses
    //     a sensor inside one step is an Enter and an Exit in that step.
    //   - "Inside" is the exact overlap of the two shapes (the predicates of
    //     the overlap queries), evaluated at the poses of each substep.
    //   - A sleeping body inside a sensor stays inside and costs nothing. A
    //     sensor never wakes a body.
    //   - Creating, moving (setSensorPose) or editing (getSensorMut) a sensor
    //     makes the next step look at everything in it, sleeping bodies
    //     included: what is inside enters, what is no longer inside exits.
    //     A move is a teleport: the path between the two poses is not swept.
    //   - A body that is teleported, created or edited is looked at by the
    //     next step where it is: no sweep either.
    //   - Removing a body or a sensor ends its pairs: Exit events with reason
    //     BodyRemoved / SensorRemoved in the next step, carrying the stale
    //     handle. A disabled sensor (Sensor::enabled) contains nothing.
    //   - The filter is a QueryFilter: by default kinematic and dynamic
    //     bodies. The character is seen through its kinematic proxies.
    //   - clear() removes every sensor and drops the events not yet read.
    SensorHandle createSensor(const SensorDesc& desc);
    bool removeSensor(SensorHandle handle);
    bool setSensorPose(SensorHandle handle, const math::Vec3& position, const math::Quat& rotation) noexcept;
    [[nodiscard]] const Sensor* getSensor(SensorHandle handle) const noexcept { return m_sensors.get(handle); }
    // For editing shape, filter, userData and enabled.
    [[nodiscard]] Sensor* getSensorMut(SensorHandle handle) noexcept;
    [[nodiscard]] bool isAlive(SensorHandle handle) const noexcept { return m_sensors.contains(handle); }
    [[nodiscard]] usize sensorCount() const noexcept { return m_sensors.size(); }
    [[nodiscard]] std::span<const Sensor> sensors() const noexcept { return m_sensors.dense(); }
    [[nodiscard]] SensorHandle sensorHandleAt(usize denseIndex) const noexcept { return m_sensors.handleAt(denseIndex); }
    [[nodiscard]] std::span<const SensorEvent> sensorEvents() const noexcept { return m_sensorEvents; }
    // Bodies inside the sensor as of the last step. Clears `out`; returns its size.
    usize sensorOverlaps(SensorHandle handle, std::vector<BodyHandle>& out) const;
    [[nodiscard]] bool sensorContains(SensorHandle sensor, BodyHandle body) const noexcept;

    // ---- Contact events (v0.6.6) ----------------------------------------------
    // For bodies with RigidBody::reportContacts: Begin when such a body
    // starts touching another (a contact manifold in some substep of the
    // step) and End when a step passes without one, listed by
    // contactEvents() after each stepFixed() and valid until the next one.
    // A pair in which nothing is simulated (both asleep, or asleep on a
    // static body) goes on touching: falling asleep is not an End. Removing
    // one of the bodies is an End with bodyRemoved, in the next step. A pair
    // that touched and parted inside one step is a Begin and an End in it.
    // impacts() is unchanged and separate: it is about how hard, this is
    // about whether.
    [[nodiscard]] std::span<const ContactEvent> contactEvents() const noexcept { return m_contactEvents; }
    // Pairs touching now (between a Begin and an End). Clears `out`.
    usize contactPairs(std::vector<ContactPair>& out) const;
    [[nodiscard]] bool areTouching(BodyHandle a, BodyHandle b) const noexcept;

    [[nodiscard]] PhysicsConfig& config() noexcept { return m_config; }
    [[nodiscard]] const PhysicsConfig& config() const noexcept { return m_config; }

    // Dense, read-only iteration; order is unspecified and changes on removal.
    [[nodiscard]] std::span<const RigidBody> bodies() const noexcept { return m_bodies.dense(); }
    [[nodiscard]] BodyHandle bodyHandleAt(usize denseIndex) const noexcept { return m_bodies.handleAt(denseIndex); }
    [[nodiscard]] usize bodyCount() const noexcept { return m_bodies.size(); }
    [[nodiscard]] usize bodyStorageBytes() const noexcept { return m_bodies.capacityBytes(); }
    [[nodiscard]] const SlotMap<RigidBody, BodyTag>& bodyStore() const noexcept { return m_bodies; }

    // Contacts solved by the last substep. Every manifold holds at least one
    // awake dynamic body; contacts of sleeping bodies are not kept (v0.5.1).
    [[nodiscard]] const std::vector<ContactManifold>& activeManifolds() const noexcept { return m_manifolds; }
    // Impacts of the last stepFixed() that ran, every CCD substep included
    // (v0.6.1): one entry per contact manifold and substep in which a body
    // with RigidBody::reportImpacts closed on another faster than
    // config().impactSpeedThreshold at any of its points.
    // A contact that persists is listed when it is struck, not while it
    // rests: once the solver has answered, the surfaces no longer close.
    // Nothing is ever dropped (the list grows to the busiest step and keeps
    // that capacity); nothing is listed for bodies that did not ask. Valid
    // until the next stepFixed().
    [[nodiscard]] std::span<const ContactImpact> impacts() const noexcept { return m_impacts; }
    [[nodiscard]] const PhysicsStepStats& lastStepStats() const noexcept { return m_stepStats; }
    // v0.6.6: kinematic bodies that could not go on in the last substep. A
    // kinematic body moves as it is told whatever is in its way; when what is
    // in its way is a dynamic body that cannot give (it is against a wall,
    // the floor, another kinematic body), the contact yields at its impulse
    // limit (PhysicsConfig::kinematicPushAcceleration) and the kinematic body
    // passes into it rather than crush it. That behaviour is unchanged. This
    // lists those contacts, so whoever drives the body (a door, a gate, a
    // lift) can stop or reverse it instead: the physics does not decide that.
    struct KinematicBlock {
        BodyHandle kinematic{};
        BodyHandle blockedBy{}; // the dynamic body that cannot give
        math::Vec3 normal{};    // unit, from the kinematic body towards it
    };
    [[nodiscard]] std::span<const KinematicBlock> kinematicBlocks() const noexcept { return m_kinematicBlocks; }

private:
    struct CachedContactPoint {
        math::Vec3 position{};
        f32        normalImpulse{0.0f};
        f32        tangentImpulse1{0.0f};
        f32        tangentImpulse2{0.0f};
    };

    // Warm-start cache entry. The key orders the two slot indices; the
    // generations make a reused slot miss instead of inheriting impulses.
    struct CachedManifold {
        std::array<CachedContactPoint, ContactManifold::kMaxPoints> points{};
        u32 pointCount{0};
        u32 generationLo{0};
        u32 generationHi{0};
    };
    struct CacheKey {
        u64 key{0};
        u32 entry{0};
        u32 feature{0}; // v0.6.6: ContactManifold::featureId (a compound has several manifolds a pair)
    };

    struct LocalSurfaceAnchor {
        std::array<math::Vec3, ContactManifold::kMaxPoints> localSurfA{};
        std::array<math::Vec3, ContactManifold::kMaxPoints> localSurfB{};
    };

    // ---- Broadphase proxies (ADR 0007) --------------------------------------
    static constexpr u8  kTreeStatic  = 0u;
    static constexpr u8  kTreeMovable = 1u;
    static constexpr u8  kTreeNone    = 0xFFu; // not inserted (new, removed or NaN bounds)
    static constexpr u32 kNoQuerier   = 0xFFFFFFFFu;

    // One record per body slot (indexed like the SlotMap slot table), so a
    // tree leaf (userData = slot) reaches everything a pair or query test
    // needs without touching the RigidBody.
    struct ProxyRecord {
        AABB            tight{};                          // bounds at the last refresh
        CollisionFilter filter{};
        u32             node{DynamicAabbTree::kNullNode}; // leaf in m_trees[tree]
        u32             generation{0};                    // 0 = slot not alive
        u32             querierIndex{kNoQuerier};         // position in m_queriers
        BodyType        bodyType{BodyType::Static};
        u8              tree{kTreeNone};
        u8              queued{0};                        // present in m_proxyQueue
        u8              watched{0};                       // present in m_watchList
    };

    // ---- Sleeping (v0.5.1) ---------------------------------------------------
    // What a body is to one substep. Bit 0 set = it moves by itself this
    // substep, so anything asleep that it overlaps must wake.
    enum Activity : u8 {
        kInert  = 0, // static, or kinematic at rest
        kMover  = 1, // kinematic with a non-zero velocity
        kAsleep = 2, // dynamic, sleeping
        kAwake  = 3  // dynamic, simulated
    };
    // State of a body that is not being simulated (static, kinematic or
    // asleep) when it was handed out for writing. The next stepFixed()
    // compares it with the body: if what could hold a sleeping body changed,
    // the sleepers around the old and the new bounds wake.
    struct WatchedBody {
        AABB            bounds{};
        CollisionFilter filter{};
        u32             slot{0};
        u32             generation{0};
        f32             gravityScale{1.0f};
        math::Vec3      gravityOverride{};
        bool            hasGravityOverride{false};
        BodyType        type{BodyType::Static};
    };
    void watchBody(u32 slot, const RigidBody& body) noexcept;
    void applyPendingWakeUps() noexcept;
    u32  wakeSleepingIn(const AABB& region, f32 margin) noexcept;
    void propagateWakeUps() noexcept;
    bool computeActivePairs();
    void updateSleeping(f32 dt);

    void queueProxy(u32 slot) noexcept {
        ProxyRecord& rec = m_proxies[slot];
        if (rec.queued == 0u) {
            rec.queued = 1u;
            m_proxyQueue.push_back(slot); // capacity >= slot count, reserved in createBody
        }
    }
    void queueProxyAt(usize denseIndex) noexcept { queueProxy(m_bodies.slotIndexAt(denseIndex)); }
    void refreshProxy(u32 slot);
    void removeQuerier(ProxyRecord& rec) noexcept;
    [[nodiscard]] AABB fatBounds(u8 tree, const AABB& tight, const RigidBody& body) const noexcept;
    [[nodiscard]] BodyHandle handleOfSlot(u32 slot) const noexcept { return BodyHandle{slot, m_proxies[slot].generation}; }
    // Dense index of a live slot, from the SlotMap slot table (8 B per slot);
    // records do not mirror it, so swap-and-pop removal touches one record.
    [[nodiscard]] u32 denseOf(u32 slot) const noexcept { return m_bodies.denseIndexOfSlot(slot); }
    [[nodiscard]] bool usesTreePairs() const noexcept {
        return m_config.broadphaseMode == BroadphaseMode::DynamicTree ||
               (m_config.broadphaseMode == BroadphaseMode::Auto && m_bodies.size() >= kAutoTreeMinBodies);
    }

    template <typename Exact>
    usize overlapQuery(const AABB& bounds, const QueryFilter& filter, std::vector<BodyHandle>& out, Exact&& exact) const;

    void stepSingleInternal(f32 dt);
    void detectCollisions();
    void limitKinematicPush(f32 dt);
    void preStepConstraints(f32 dt);
    void solveVelocityConstraints();
    void rebuildManifoldCache();
    // Continuous collision by sweep (v0.6.6, ContinuousCollision.cpp).
    struct Sweep { // a swept body that touched something: where the substep must leave it
        u32        body{0}; // dense index
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
    };
    struct SweptTouch {
        BodyHandle bodyA{};
        BodyHandle bodyB{};
        f32        impulse{0.0f};
    };
    void sweepFastBodies(f32 dt);

    // Sensors and contact events (v0.6.6, Sensors.cpp).
    void touchForSensors(u32 slot) noexcept;
    void forgetBodyInEvents(BodyHandle body) noexcept;
    void beginEventStep() noexcept;
    void trackSubstep();
    void updateSensorPairs();
    void updateContactPairs();
    void finishEventStep();

    // Joints (v0.6.6, Joints.cpp).
    void removeJointsOf(BodyHandle body) noexcept;
    void wakeJointPartners(u32 slot) noexcept;
    bool wakeIfAsleep(BodyHandle handle) noexcept;
    bool wakeThroughJoints() noexcept;
    void rebuildJointFilter();
    [[nodiscard]] bool jointsForbid(u32 denseA, u32 denseB) const noexcept;
    u32  prepareJoints();
    void warmStartJoints();
    void solveJointVelocities(f32 dt);
    void solveJointPositions();
    void accumulateJointSupport(math::Vec3* held) const noexcept;
    [[nodiscard]] const CachedManifold* findCachedManifold(BodyHandle a, BodyHandle b, u32 feature) const noexcept;
    u32 addManifold(ContactManifold& manifold, const BroadphasePair& pair);

    void markPoseDirty(BodyHandle handle) noexcept;
    // Hot path (integration/NGS): check the slot flag before building the handle.
    void markPoseDirtyAt(usize denseIndex) noexcept {
        if (m_slotDirty[m_bodies.slotIndexAt(denseIndex)] == 0u) {
            markPoseDirty(m_bodies.handleAt(denseIndex));
        }
    }
    void compactDirtyList() noexcept;
    bool applyPoseToScene(RigidBody& body, Scene& scene, PhysicsSyncStats& stats) noexcept;

    [[nodiscard]] static u64 makePairKey(BodyHandle a, BodyHandle b) noexcept {
        const u64 lo = (a.index < b.index) ? a.index : b.index;
        const u64 hi = (a.index < b.index) ? b.index : a.index;
        return (hi << 32u) | lo;
    }

    PhysicsConfig                  m_config{};
    f32                            m_timeAccumulator{0.0f};
    SlotMap<RigidBody, BodyTag>    m_bodies;
    std::vector<BroadphasePair>    m_broadphasePairs;
    std::vector<ContactManifold>   m_manifolds;
    std::vector<ContactImpact>     m_impacts;               // of this stepFixed(), all substeps
    u32                            m_kinematicManifolds{0}; // kinematic-dynamic manifolds of this substep
    PhysicsStepStats               m_stepStats{};

    // Warm-start cache: entries + keys sorted by key (binary search). Both
    // buffers are reused, so the steady state performs no heap allocation.
    std::vector<CachedManifold>    m_cacheEntries;
    std::vector<CacheKey>          m_cacheKeys;

    // Broadphase (ADR 0007). The queue holds each slot at most once (flag in
    // ProxyRecord), so its capacity never needs to exceed the slot count.
    DynamicAabbTree                m_trees[2];
    std::vector<ProxyRecord>       m_proxies;
    std::vector<u32>               m_proxyQueue;
    std::vector<u32>               m_queriers;   // slots of finite-mass bodies in a tree
    std::vector<u64>               m_pairKeys;   // (indexA << 32) | indexB, sorted per update
    BroadphaseStats                m_bpStats{};
    // Changes since each tree was last rebuilt: static counts inserts, moves
    // and removals; movable counts inserts and removals only (moving bodies
    // reinsert every few steps by design).
    u32                            m_treeChanges[2]{0u, 0u};

    // Per-step scratch (reused capacity).
    std::vector<AABB>              m_boundsScratch;
    std::vector<LocalSurfaceAnchor> m_anchorScratch;

    // Sleeping (v0.5.1). m_activity is indexed by dense index and valid only
    // inside a substep; the watch list holds each slot at most once (flag in
    // ProxyRecord), so slot-count capacity keeps its noexcept pushes safe.
    std::vector<u8>                m_activity;
    std::vector<u32>               m_activeScratch; // dense indices of the active bodies of a substep
    std::vector<u32>               m_islandParent;  // union-find over dense indices
    std::vector<f32>               m_islandTimer;  // lowest sleep timer of each island, by root
    std::vector<math::Vec3>        m_supportScratch; // contact impulse on each body, when an island is about to sleep
    std::vector<WatchedBody>       m_watchList;
    math::Vec3                     m_appliedGravity{}; // config gravity the sleeping bodies last saw
    // Bodies the world put to sleep that may still be asleep (never below the
    // real count: bodies only fall asleep inside a step, which recounts).
    u32                            m_sleepingCount{0};
    u32                            m_wokenPending{0};  // reported by the next stepFixed()

    // Sensors and contact events (v0.6.6). The sensor tree holds one leaf
    // per sensor (userData = sensor slot). Pair keys: (sensor slot, body
    // slot) and (lower body slot, higher body slot). m_sensorTouched holds
    // each body slot at most once (flag in m_slotSensorTouched).
    SlotMap<Sensor, SensorTag>     m_sensors;
    DynamicAabbTree                m_sensorTree;
    detail::PairTracker            m_sensorPairs;
    detail::PairTracker            m_contactPairs;
    std::vector<SensorEvent>       m_sensorEvents;          // of the last stepFixed()
    std::vector<SensorEvent>       m_pendingSensorEvents;   // removals since then
    std::vector<ContactEvent>      m_contactEvents;
    std::vector<ContactEvent>      m_pendingContactEvents;
    std::vector<u32>               m_sensorTouched;
    std::vector<u8>                m_slotSensorTouched;
    std::vector<u32>               m_slotSensorStamp;       // substep in which the body in the slot was looked at
    std::vector<BodyHandle>        m_sensorScratch;
    u32                            m_sensorStamp{0};
    bool                           m_contactListeners{false}; // a manifold of this substep has a body with reportContacts

    std::vector<KinematicBlock>    m_kinematicBlocks; // v0.6.6: of the last substep
    // Continuous collision by sweep (v0.6.6): scratch of one substep.
    std::vector<Sweep>             m_sweeps;
    std::vector<SweptTouch>        m_ccdTouches;   // swept impacts of reported bodies, for the contact events
    std::vector<BodyHandle>        m_sweepScratch;
    bool                           m_sweepWanted{false}; // some awake body of this step has sweptCcd

    // Joints (v0.6.6). m_activeJoints holds dense joint indices and is valid
    // inside a substep; its capacity and the filter's cover every joint, so
    // the step does not allocate. m_slotJointCount is indexed by body slot.
    SlotMap<Joint, JointTag>       m_joints;
    std::vector<u32>               m_activeJoints;
    std::vector<u16>               m_slotJointCount;
    std::vector<u64>               m_jointFilterKeys; // (slotLo << 32) | slotHi of pairs a joint keeps from colliding, sorted
    bool                           m_jointFilterDirty{false};

    // Pose change tracking (ADR 0004): one flag per slot deduplicates, the
    // list holds handles so removed/reused slots are detected at sync time.
    std::vector<u8>                m_slotDirty;
    std::vector<BodyHandle>        m_dirtyList;
};

} // namespace agi
