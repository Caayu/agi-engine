#include "agi/motion/CharacterController.hpp"
#include "agi/math/Mat3.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace agi {

using math::Vec3;

namespace {

constexpr f32 kGroundTolerance        = 0.012f; // walkable ground this close under the feet is stood on
constexpr f32 kProbeLift               = 0.10f;  // the ground probe starts this far up inside the capsule
constexpr f32 kDepenetrationSlop       = 0.001f;
constexpr int kDepenetrationIterations = 4;
constexpr f32 kCrushDepth              = 0.03f;  // overlap left after depenetration that counts as crushed
constexpr int kMaxBumps                = 5;
constexpr f32 kMinMove                 = 1.0e-6f;
constexpr f32 kProxyInset              = 0.04f;  // proxy spheres are this much smaller than the capsule
constexpr f32 kMaxProxySpeed           = 50.0f;  // faster than this the proxies are placed, not swept
constexpr f32 kSmoothedSnap            = 0.02f;  // ground snaps larger than this are eased visually
constexpr f32 kMaxStepOffset           = 0.60f;
constexpr f32 kStuckJumpTime           = 0.25f;  // wedged in the air this long: a jump is allowed
constexpr f32 kMinEdgeUp               = 0.02f;  // contact normals flatter than this are not under the feet
constexpr f32 kRecentImpactTime        = 0.30f;  // a landing this soon after meeting the ground mid-turn is that impact

[[nodiscard]] bool isFinite(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] Vec3 moveTowards(const Vec3& from, const Vec3& to, f32 maxDelta) noexcept {
    const Vec3 delta = to - from;
    const f32 dist   = delta.length();
    if (dist <= maxDelta || dist < 1.0e-9f) {
        return to;
    }
    return from + delta * (maxDelta / dist);
}

// Rodrigues rotation of v about a unit axis.
[[nodiscard]] Vec3 rotateAbout(const Vec3& v, const Vec3& axis, f32 angle) noexcept {
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);
    return v * c + Vec3::cross(axis, v) * s + axis * (Vec3::dot(axis, v) * (1.0f - c));
}

// Direction and distance that take a capsule whose axis passes through the
// body out of it (the closest-point normal does not exist in that case).
void deepSeparation(const RigidBody& body, const Capsule& capsule, const Vec3& up, Vec3& outDir, f32& outDistance) noexcept {
    const Vec3 center    = (capsule.pointA + capsule.pointB) * 0.5f;
    const f32 halfLength = 0.5f * (capsule.pointB - capsule.pointA).length();
    if (body.collider.type == ColliderType::Sphere) {
        const Vec3 off = center - body.position;
        const f32 len  = off.length();
        outDir         = (len > 1.0e-5f) ? off / len : up;
        outDistance    = body.collider.radius + capsule.radius + halfLength - len;
        return;
    }
    const math::Mat3 rot = math::Mat3::fromQuat(body.rotation);
    const Vec3 local     = rot.transpose() * (center - body.position);
    const f32 l[3]       = {local.x, local.y, local.z};
    const f32 e[3]       = {body.collider.halfExtents.x, body.collider.halfExtents.y, body.collider.halfExtents.z};
    int best      = 0;
    f32 bestDepth = std::numeric_limits<f32>::infinity();
    for (int i = 0; i < 3; ++i) {
        const f32 depth = e[i] - std::fabs(l[i]); // to the nearest face along this axis
        if (depth < bestDepth) {
            bestDepth = depth;
            best      = i;
        }
    }
    const Vec3 axis = rot.column(static_cast<usize>(best)) * (l[best] < 0.0f ? -1.0f : 1.0f);
    outDir          = axis;
    outDistance     = bestDepth + capsule.radius + halfLength * std::fabs(Vec3::dot(axis, up));
}

} // namespace

CharacterController::CharacterController(PhysicsWorld& world, const CharacterConfig& config)
    : m_world(&world), m_config(config), m_height(std::max(config.standingHeight, 2.0f * config.radius)) {}

CharacterController::~CharacterController() {
    removeProxies();
}

// ---------------------------------------------------------------------------
// External interface
// ---------------------------------------------------------------------------
void CharacterController::teleport(const Vec3& feetPosition, bool resetVelocity) {
    if (!isFinite(feetPosition)) {
        return;
    }
    m_position = feetPosition;
    if (resetVelocity) {
        m_velocity            = Vec3::zero();
        m_pendingForce        = Vec3::zero();
        m_pendingVelocity     = Vec3::zero();
        m_hasVelocityOverride = false;
    } else if (m_grounded) {
        m_velocity += m_baseVelocity; // keep the world velocity
    }
    m_baseVelocity    = Vec3::zero();
    m_grounded        = false;
    m_groundBody      = {};
    m_jumping         = false;
    m_coyoteTimer     = 0.0f;
    m_jumpBufferTimer = 0.0f;
    m_stuckTimer      = 0.0f;
    m_stepOffset      = 0.0f;
    m_steepNormal     = Vec3::zero();
    m_touchingBelow   = false;
    m_recentImpact    = 0.0f;
    m_recentImpactAge = 1.0e9f;
    m_teleported      = true;
    cancelDodge(); // placed, not dashed there
}

// ---------------------------------------------------------------------------
// Dodge (v0.6.7D)
// ---------------------------------------------------------------------------
// The profile: full speed for dodgeBurst of the duration, then down to the
// exit speed by 1 - smoothstep (no jerk where the fall begins or where it
// ends). The peak is what makes the whole cover dodgeDistance.
f32 CharacterController::dodgePeakSpeed() const noexcept {
    const f32 duration = std::max(m_config.dodgeDuration, 1.0e-3f);
    const f32 average  = std::max(m_config.dodgeDistance, 0.0f) / duration;
    const f32 burst    = std::clamp(m_config.dodgeBurst, 0.0f, 0.95f);
    const f32 exit     = std::clamp(m_config.dodgeExitSpeed, 0.0f, average);
    return (average - exit * 0.5f * (1.0f - burst)) / (0.5f * (1.0f + burst));
}

f32 CharacterController::dodgeDistanceAt(f32 t) const noexcept {
    const f32 duration = std::max(m_config.dodgeDuration, 1.0e-3f);
    const f32 average  = std::max(m_config.dodgeDistance, 0.0f) / duration;
    const f32 burst    = std::clamp(m_config.dodgeBurst, 0.0f, 0.95f);
    const f32 exit     = std::clamp(m_config.dodgeExitSpeed, 0.0f, average);
    const f32 peak     = dodgePeakSpeed();
    const f32 u        = std::clamp(std::isfinite(t) ? t / duration : 0.0f, 0.0f, 1.0f);
    if (u <= burst) {
        return peak * u * duration;
    }
    const f32 s    = (u - burst) / (1.0f - burst);
    const f32 s3   = s * s * s;
    const f32 fall = exit * s + (peak - exit) * (s - (s3 - 0.5f * s3 * s)); // integral of exit + (peak - exit)(1 - smoothstep)
    return peak * burst * duration + (1.0f - burst) * duration * fall;
}

f32 CharacterController::dodgeProgress() const noexcept {
    return m_dodging ? std::clamp(m_dodgeTime / std::max(m_config.dodgeDuration, 1.0e-3f), 0.0f, 1.0f) : 0.0f;
}

bool CharacterController::canDodge() const noexcept {
    return !m_weightless && !m_dodgeRequested && (m_grounded || m_coyoteTimer > 0.0f) &&
           (!m_dodging || m_dodgeTime >= m_config.dodgeChainTime) && m_config.dodgeDuration > 0.0f &&
           m_config.dodgeDistance > 0.0f;
}

bool CharacterController::dodge(const Vec3& direction) noexcept {
    if (!canDodge() || !isFinite(direction)) {
        return false;
    }
    const Vec3 across = horizontal(direction);
    const f32 length  = across.length();
    if (!(length > 1.0e-3f)) {
        return false;
    }
    m_dodgeRequested = true;
    m_dodgeDir       = across / length;
    return true;
}

void CharacterController::cancelDodge() noexcept {
    if (m_dodging || m_dodgeRequested) {
        m_dodgeCutPending = m_dodging;
    }
    m_dodging        = false;
    m_dodgeRequested = false;
    m_dodgeTime      = 0.0f;
}

void CharacterController::endDodge(bool interrupted) noexcept {
    if (!m_dodging) {
        return;
    }
    m_dodging                 = false;
    m_dodgeTime               = 0.0f;
    m_events.dodgeEnded       = true;
    m_events.dodgeInterrupted = interrupted;
    if (!interrupted) {
        // Ran its course: what is handed on is at most the exit speed, along
        // where it was going (the last tick moved at the average of the tick).
        const f32 exit   = std::max(m_config.dodgeExitSpeed, 0.0f) * m_modifiers.speedScale;
        const Vec3 along = horizontal(m_velocity);
        const f32 speed  = along.length();
        if (speed > exit && speed > 1.0e-6f) {
            m_velocity = m_velocity - along + along * (exit / speed);
        }
    }
}

Vec3 CharacterController::dodgeVelocity(const CharacterInput& input, f32 dt) {
    if (m_dodgeTime < m_config.dodgeSteerTime) {
        const Vec3 wish = horizontal(input.move);
        if (isFinite(wish) && wish.lengthSquared() > 0.04f) {
            m_dodgeDir = wish.normalized(); // the direction given a moment late is the one meant
        }
    }
    Vec3 dir        = horizontal(m_dodgeDir); // across up as it is now (the frame may have turned)
    const f32 len   = dir.length();
    if (!(len > 1.0e-4f)) {
        return Vec3::zero();
    }
    dir                = dir / len;
    const f32 duration = std::max(m_config.dodgeDuration, 1.0e-3f);
    const f32 from     = m_dodgeTime;
    const f32 to       = std::min(from + dt, duration);
    const f32 rest     = std::max(dt - (to - from), 0.0f); // past the end inside this tick: at the exit speed
    const f32 distance = dodgeDistanceAt(to) - dodgeDistanceAt(from) + std::max(m_config.dodgeExitSpeed, 0.0f) * rest;
    return dir * (distance * m_modifiers.speedScale / dt);
}

void CharacterController::addImpulse(const Vec3& impulse) noexcept {
    if (m_config.mass > 1.0e-4f) {
        m_pendingVelocity += impulse / m_config.mass;
    }
}

void CharacterController::setVelocity(const Vec3& velocity) noexcept {
    m_velocityOverride    = velocity;
    m_hasVelocityOverride = true;
    m_pendingVelocity     = Vec3::zero();
}

// The character's own gravity first, then where it is (the override a field
// writes), then the world's. Without a gravity of its own this is the
// expression of v0.5 to v0.6.7A, value for value.
Vec3 CharacterController::rawGravity() const noexcept {
    if (m_hasPersonalGravity) {
        return m_personalGravity;
    }
    return m_hasGravityOverride ? m_gravityOverride : m_world->config().gravity;
}

Vec3 CharacterController::gravity() const noexcept {
    return rawGravity() * m_config.gravityScale;
}

Vec3 CharacterController::ambientGravity() const noexcept {
    return (m_hasGravityOverride ? m_gravityOverride : m_world->config().gravity) * m_config.gravityScale;
}

void CharacterController::setPersonalGravity(const Vec3& gravity) noexcept {
    if (isFinite(gravity)) {
        m_personalGravity    = gravity;
        m_hasPersonalGravity = true;
    }
}

void CharacterController::setModifiers(const CharacterModifiers& modifiers) noexcept {
    auto sane = [](f32 scale) noexcept {
        return (std::isfinite(scale) && scale >= 0.0f) ? std::min(scale, CharacterModifiers::kMaxScale) : 1.0f;
    };
    m_modifiers.speedScale      = sane(modifiers.speedScale);
    m_modifiers.jumpHeightScale = sane(modifiers.jumpHeightScale);
}

void CharacterController::setUpDirection(const Vec3& up) noexcept {
    const Vec3 n = up.normalized();
    if (n.lengthSquared() < 0.5f || !isFinite(n)) {
        return;
    }
    const Vec3 pivot = center();
    m_up             = n;
    m_position       = pivot - m_up * (0.5f * m_height);
    if (m_grounded) {
        m_velocity += m_baseVelocity;
    }
    m_baseVelocity = Vec3::zero();
    m_grounded     = false;
    m_groundBody   = {};
    m_groundNormal = m_up;
}

QueryFilter CharacterController::queryFilter(u8 bodyTypes) const noexcept {
    QueryFilter filter{};
    filter.categoryBits = kCharacterCollisionCategory;
    filter.maskBits     = m_config.collisionMask & ~kCharacterCollisionCategory;
    filter.bodyTypes    = bodyTypes;
    return filter;
}

Capsule CharacterController::capsuleAt(const Vec3& feet, f32 height) const noexcept {
    const f32 r = m_config.radius;
    const f32 h = std::max(height, 2.0f * r);
    return {feet + m_up * r, feet + m_up * (h - r), r};
}

bool CharacterController::isWalkableNormal(const Vec3& normal) const noexcept {
    return Vec3::dot(normal, m_up) >= std::cos(m_config.maxSlopeAngle) - 1.0e-4f;
}

bool CharacterController::fits(const Vec3& feetPosition, f32 height) const {
    // Slightly thinner and not touching the floor, so the surfaces the
    // capsule rests against do not count; the top reaches the full height.
    constexpr f32 kMargin = 0.02f;
    const f32 r = m_config.radius;
    const f32 h = std::max(height, 2.0f * r);
    const Capsule probe{feetPosition + m_up * r, feetPosition + m_up * (h - r + kMargin), std::max(r - kMargin, 0.01f)};
    return m_world->overlapCapsule(probe, m_scratch, queryFilter(kQueryStatic | kQueryKinematic)) == 0u;
}

void CharacterController::recordContact(const SweepHit& hit, CharacterContact::Kind kind) noexcept {
    if (m_debug.contactCount < CharacterDebugInfo::kMaxContacts) {
        m_debug.contacts[m_debug.contactCount++] = CharacterContact{hit.point, hit.normal, kind, hit.body};
    }
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------
// First body the capsule meets along `direction`. Built on the v0.4 queries
// (broadphase overlapAabb + the exact SpatialQuery::castCapsule predicate)
// rather than PhysicsWorld::capsuleCast because a character rests against
// surfaces all the time: a body it already touches must block motion into it
// and be ignored for motion along or away from it, per body.
bool CharacterController::sweep(const Capsule& capsule, const Vec3& direction, f32 maxDistance, SweepHit& out,
                                BodyHandle ignore, u8 bodyTypes, std::span<const BodyHandle> alsoIgnore) const {
    out = SweepHit{};
    ++m_sweepCount;
    if (!(maxDistance >= 0.0f) || !std::isfinite(maxDistance) || !isFinite(direction) || !isFinite(capsule.pointA)) {
        return false;
    }
    AABB box          = capsule.bounds();
    const Vec3 travel = direction * maxDistance;
    box.min.x += std::min(travel.x, 0.0f);
    box.min.y += std::min(travel.y, 0.0f);
    box.min.z += std::min(travel.z, 0.0f);
    box.max.x += std::max(travel.x, 0.0f);
    box.max.y += std::max(travel.y, 0.0f);
    box.max.z += std::max(travel.z, 0.0f);
    box = box.expanded(0.01f);

    QueryFilter filter = queryFilter(bodyTypes);
    filter.ignoreBody  = ignore;
    m_world->overlapAabb(box, m_scratch, filter);

    f32 best     = maxDistance;
    f32 bestInto = 0.0f;
    for (const BodyHandle handle : m_scratch) {
        const RigidBody* body = m_world->getBody(handle);
        if (body == nullptr || std::find(alsoIgnore.begin(), alsoIgnore.end(), handle) != alsoIgnore.end()) {
            continue;
        }
        ShapeCastHit cast{};
        if (!SpatialQuery::castCapsule(*body, capsule, direction, best, cast)) {
            continue;
        }
        const f32 into = -Vec3::dot(direction, cast.normal);
        if (cast.distance <= 0.0f) {
            // Touching or overlapping before moving. The body is convex, so
            // moving along or away from the contact normal cannot hit it.
            const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBody(*body, capsule.pointA, capsule.pointB);
            if (!cp.normalValid) {
                continue; // the axis is inside the body: depenetrate() deals with it, never trap the character
            }
            if (into <= 1.0e-3f) {
                continue;
            }
        }
        if (!out.hit || cast.distance < out.distance || (cast.distance == out.distance && into > bestInto)) {
            out.hit      = true;
            out.distance = cast.distance;
            out.point    = cast.point;
            out.normal   = cast.normal;
            out.body     = handle;
            out.bodyType = body->type;
            best         = cast.distance;
            bestInto     = into;
        }
    }
    return out.hit;
}

f32 CharacterController::sweepMove(Vec3& feet, const Vec3& direction, f32 distance, SweepHit& hit, BodyHandle ignore) const {
    hit = SweepHit{};
    if (!(distance > kMinMove)) {
        return 0.0f;
    }
    if (!sweep(capsuleAt(feet, m_height), direction, distance, hit, ignore)) {
        feet += direction * distance;
        return distance;
    }
    const f32 travel = std::clamp(hit.distance, 0.0f, distance);
    feet += direction * travel;
    return travel;
}

// Decides whether what the lower cap touches can be stood on.
//
// On a face (floor, ramp) the contact normal is the surface normal and the
// slope limit decides. On the rim of a surface (a stair nosing, a ledge, the
// top edge of a crate) the cap touches with its side: the contact normal
// leans although the surface is flat, and may lean little enough to pass
// the slope limit while the capsule is in fact rolling off. A rim therefore
// counts as ground only when the surface beside the contact is walkable and
// the riser under the rim is no taller than a step (stairs, a curb). The
// rim of anything taller, or of a ledge over a drop, is not ground: the
// capsule merely hangs on it, slides off and falls.
CharacterController::Surface CharacterController::classifySurface(const SweepHit& hit) const {
    Surface result{};
    result.normal   = hit.normal;
    const f32 upDot = Vec3::dot(hit.normal, m_up);
    if (upDot < kMinEdgeUp) {
        return result; // touched from the side or from above
    }
    const Vec3 toContact = horizontal(hit.normal * -1.0f);
    const f32 reach      = toContact.length();
    if (reach < 0.02f) {
        result.walkable = true; // straight under the axis: a level face
        return result;
    }
    const QueryFilter filter = queryFilter();
    const Vec3 origin        = hit.point + m_up * 0.05f + toContact * (0.02f / reach);
    const RaycastHit surface = m_world->raycast(origin, m_up * -1.0f, 0.12f, filter);
    // A ray that starts inside a body reports distance 0 and no real face.
    if (!surface.hit || !(surface.distance > 1.0e-4f) || Vec3::dot(surface.normal, hit.normal) > 0.9995f) {
        result.walkable = isWalkableNormal(hit.normal); // a face (or nothing to compare with): the slope decides
        return result;
    }
    result.edge = true;
    if (!isWalkableNormal(surface.normal)) {
        return result;
    }
    // How tall is the riser under this rim? A ray just outside the rim, on
    // the capsule's side, must find something walkable within a step. The
    // step is measured from the rim, not from the feet: a capsule hanging
    // low on the rim of a taller ledge is no closer to standing on it.
    const Vec3 rayStart    = hit.point - toContact * (0.03f / reach) + m_up * 0.02f;
    const RaycastHit under = m_world->raycast(rayStart, m_up * -1.0f, 0.04f + std::max(m_config.stepHeight, 0.0f), filter);
    if (under.hit && under.distance > 1.0e-4f && isWalkableNormal(under.normal)) {
        result.walkable = true;
        result.normal   = surface.normal;
    }
    return result;
}

// Sphere cast of the lower cap, started a little up inside the capsule so a
// small overlap with the ground is measured instead of missed. With
// predictDt > 0 the distance is to where a moving ground body will be after
// that time (the physics step that follows the character update).
CharacterController::GroundProbe CharacterController::probeGround(const Vec3& feet, f32 maxDrop, f32 predictDt) const {
    GroundProbe ground{};
    const f32 r    = m_config.radius;
    const f32 lift = std::min(kProbeLift, std::max(m_height - 2.0f * r, 0.0f));
    const Vec3 start = feet + m_up * (r + lift);
    const f32 reach  = lift + std::max(maxDrop, 0.0f) + 0.005f;
    SweepHit hit{};
    if (!sweep(Capsule::sphere(start, r), m_up * -1.0f, reach, hit)) {
        return ground;
    }
    // The first thing the cap meets is not always what is under the feet. An
    // obstacle about as tall as the cap's radius that the character leans on
    // (a low crate, the foot of a steep rock) touches the cap's side, a little
    // before the floor does: a rim too tall to stand on, or a face too steep.
    // Taking it for the ground left the character "in the air" on a floor it
    // was standing on (v0.5.3). So look past what cannot be stood on for
    // something that can, within the same reach; when there is nothing, the
    // first contact stands, as before (hanging on the rim of a ledge).
    if (!classifySurface(hit).walkable) {
        std::array<BodyHandle, 4> passed{};
        usize passedCount = 0;
        SweepHit next     = hit;
        while (passedCount < passed.size()) {
            passed[passedCount++] = next.body;
            if (!sweep(Capsule::sphere(start, r), m_up * -1.0f, reach, next, {}, kQueryAllBodies,
                       std::span<const BodyHandle>(passed.data(), passedCount))) {
                break;
            }
            if (classifySurface(next).walkable) {
                hit = next;
                break;
            }
        }
    }
    // A moving body is probed where it will be: the cast is repeated from the
    // position the character has relative to the body after the step. On a
    // flat top this only changes the height; on a rim the sideways motion
    // changes the contact itself.
    bool predicted = false;
    Vec3 shift{};
    if (predictDt > 0.0f && hit.bodyType != BodyType::Static) {
        if (const RigidBody* body = m_world->getBody(hit.body)) {
            const Vec3 motion = body->velocityAtPoint(hit.point) * predictDt;
            if (isFinite(motion) && motion.lengthSquared() > 1.0e-12f) {
                SweepHit future{};
                if (sweep(Capsule::sphere(start - motion, r), m_up * -1.0f, reach + std::fabs(Vec3::dot(motion, m_up)), future) &&
                    future.body == hit.body) {
                    hit       = future; // expressed against the body as it stands now
                    shift     = motion;
                    predicted = true;
                }
            } else {
                predicted = true; // at rest: nothing to predict
            }
        }
    }
    ground.hit      = true;
    ground.point    = hit.point;
    ground.normal   = hit.normal;
    ground.body     = hit.body;
    ground.bodyType = hit.bodyType;
    ground.distance = hit.distance - lift;
    const Surface surface = classifySurface(hit);
    ground.walkable       = surface.walkable;
    ground.edge           = surface.edge;
    ground.normal         = surface.normal;
    ground.point          = hit.point + shift; // where the contact will be in the world
    if (predictDt > 0.0f && hit.bodyType != BodyType::Static && !predicted) {
        // The repeated cast found something else: fall back to the vertical part.
        if (const RigidBody* body = m_world->getBody(hit.body)) {
            const f32 rise = Vec3::dot(body->velocityAtPoint(hit.point), m_up) * predictDt;
            if (std::isfinite(rise)) {
                ground.distance -= rise;
            }
        }
    }
    return ground;
}

// ---------------------------------------------------------------------------
// Shape and overlap
// ---------------------------------------------------------------------------
void CharacterController::updateShape(bool wantCrouch) {
    const f32 minHeight = 2.0f * m_config.radius;
    const f32 standing  = std::max(m_config.standingHeight, minHeight);
    const f32 crouching = std::clamp(m_config.crouchingHeight, minHeight, standing);
    if (wantCrouch) {
        m_crouching = true;
    } else if (m_crouching && fits(m_position, standing)) {
        m_crouching = false; // otherwise something is overhead: stay down
    }
    m_height = m_crouching ? crouching : standing;
}

// Moves the capsule out of static and kinematic bodies that overlap it: a
// kinematic body that moved into the character, a shape or teleport change.
// Dynamic bodies are not pushed against here; the proxies keep them out.
//
// v0.6.6: static geometry has the last word. Being pushed out of a kinematic
// body is a move like any other and is swept against what is static: a slab
// that presses the character against a wall leaves it at the wall, crushed
// (events().crushed), and passes. Until v0.6.5 the push was applied whole,
// and once the capsule's axis was past the middle of a thin wall the wall
// itself pushed the character out of its far side (measured: a slab at
// 1.5 m/s put the character 1.04 m beyond a 5 cm wall).
void CharacterController::depenetrate() {
    const QueryFilter filter = queryFilter(kQueryStatic | kQueryKinematic);
    f32 residual             = 0.0f;
    for (int iter = 0; iter <= kDepenetrationIterations; ++iter) {
        if (m_world->overlapCapsule(capsuleAt(m_position, m_height), m_scratch, filter) == 0u) {
            residual = 0.0f;
            break;
        }
        const bool lastPass = iter == kDepenetrationIterations; // measures what is left
        residual            = 0.0f;
        // A copy: sweeping a push (below) queries the world into m_scratch.
        constexpr usize kMaxOverlapping = 16;
        BodyHandle overlapping[kMaxOverlapping];
        const usize overlappingCount = std::min(m_scratch.size(), kMaxOverlapping);
        std::copy_n(m_scratch.begin(), overlappingCount, overlapping);
        for (usize k = 0; k < overlappingCount; ++k) {
            const BodyHandle handle = overlapping[k];
            const RigidBody* body   = m_world->getBody(handle);
            if (body == nullptr) {
                continue;
            }
            const Capsule capsule                = capsuleAt(m_position, m_height);
            const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBody(*body, capsule.pointA, capsule.pointB);
            Vec3 direction                       = cp.normal;
            f32 depth                            = capsule.radius - cp.distance;
            if (!cp.normalValid) {
                deepSeparation(*body, capsule, m_up, direction, depth);
            }
            if (depth <= kDepenetrationSlop || !std::isfinite(depth) || !isFinite(direction)) {
                continue;
            }
            residual = std::max(residual, depth);
            if (iter == 0) {
                m_debug.penetration = std::max(m_debug.penetration, depth);
            }
            if (!lastPass) {
                f32 allowed = depth;
                if (body->type == BodyType::Kinematic) {
                    SweepHit wall{};
                    if (sweep(capsule, direction, depth, wall, {}, kQueryStatic)) {
                        allowed = std::clamp(wall.distance, 0.0f, depth);
                    }
                }
                m_position += direction * allowed;
            }
        }
        if (residual == 0.0f) {
            break;
        }
        if (!lastPass) {
            ++m_debug.depenetrationIterations;
        }
    }
    m_events.crushed = residual > kCrushDepth;
}

// ---------------------------------------------------------------------------
// Gravity frame (v0.6.7B)
// ---------------------------------------------------------------------------
// Reads the gravity the character feels in this update and turns the capsule's
// up towards its opposite. True when up changed.
//
// The turn is the shortest one, about the axis across the two directions.
// When gravity reverses exactly every axis across up is as short: the turn is
// made about where the character faces, so it rolls over and goes on facing
// what it faced (a turn about its side would leave it looking backwards).
//
// In the air the capsule pivots about its middle. On the ground it pivots
// about the centre of its lower cap: a sphere turning about its own centre
// does not move, so the contact with the ground is the one it had, and what
// the turn changes is only how steep that ground is to the character.
bool CharacterController::reorient(const CharacterInput& input, f32 dt) {
    const Vec3 g     = gravity();
    const f32 weight = g.length();
    m_weightless     = !(weight > std::max(m_config.weightlessGravity, 0.0f));
    if (m_weightless) {
        m_aligned   = false; // no direction to be aligned with: the frame is kept
        m_turnSpeed = 0.0f;
        return false;
    }
    // Is the direction of gravity itself changing (v0.6.7C-R1)? In the fading
    // edge of a field it depends on where the capsule's middle is, and the
    // turn below moves the middle.
    // For a quarter of a second after it last did, it is taken as answering.
    const Vec3 down = g / weight;
    if (m_hasDown && Vec3::cross(m_down, down).lengthSquared() > 1.0e-12f) {
        m_gravityStill = 0.0f;
    } else {
        m_gravityStill = std::min(m_gravityStill + dt, 10.0f);
    }
    const bool moving = m_gravityStill < 0.25f;
    m_down            = down;
    m_hasDown         = true;
    const Vec3 target = m_down * -1.0f;
    const Vec3 across = Vec3::cross(m_up, target);
    const f32 sine    = across.length();
    const f32 cosine  = Vec3::dot(m_up, target);
    if (sine < 1.0e-6f && cosine > 0.0f) {
        if (moving && (m_up.x != target.x || m_up.y != target.y || m_up.z != target.z)) {
            // Closed in on it by halves (below): the last millionth of a radian, so that up is the opposite of gravity to the bit.
            const f32 height = m_grounded ? m_config.radius : 0.5f * m_height;
            const Vec3 about = m_position + m_up * height;
            m_up             = target;
            m_position       = about - m_up * height;
        }
        m_aligned   = true;
        m_turnSpeed = 0.0f;
        return false;
    }
    m_aligned = false;
    if (!m_config.alignToGravity) {
        m_turnSpeed = 0.0f;
        return false;
    }
    // The turn of a body (v0.6.7C-R2): from the speed it has, faster by no
    // more than the acceleration allows, never over the rate, and no faster
    // than it can still stop from by the time it is there.
    const f32 angle   = std::atan2(sine, cosine);
    const f32 maxRate = std::max(m_config.reorientMaxRate, 0.0f);
    const f32 accel   = std::max(m_config.reorientAcceleration, 0.0f);
    Vec3 axis{};
    if (sine > 1.0e-4f) {
        axis = across / sine;
    } else {
        // Reversed: about where it faces, or failing that about how it
        // moves, or about whichever world axis lies most across up.
        Vec3 about = horizontal(input.facing);
        if (!isFinite(about) || about.lengthSquared() < 1.0e-6f) {
            about = horizontal(m_velocity);
        }
        if (about.lengthSquared() < 1.0e-6f) {
            about = horizontal(std::fabs(m_up.x) < 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f});
        }
        axis = about.normalized();
    }
    // The speed it has is about an axis: what of it goes the way now wanted
    // is kept, and a turn the other way starts from rest (a direction that
    // went past the body does not get the speed the body came with).
    const f32 carried = m_turnSpeed * std::clamp(Vec3::dot(axis, m_turnAxis), 0.0f, 1.0f);
    f32 speed         = maxRate;
    if (accel > 0.0f) {
        speed = std::min(speed, carried + accel * dt);
        speed = std::min(speed, std::max(math::stoppingSpeed(angle, accel, dt), accel * dt)); // (at least a step's worth: the last one)
    }
    f32 step = speed * dt;
    // Towards a direction that answers to the turn no step may be the last
    // of the way: standing in the edge of a field, the gravity read at the
    // capsule's middle changed by more than the step that moved it, the other
    // way, and the up went back and forth every tick for as long as the
    // character stood there (v0.6.7C-R1, measured: 470 reversals in 4 s, never
    // at rest). While gravity is changing direction (and for a quarter of a
    // second after) no step is more than half of what is left: the turn
    // closes in on it and comes to rest.
    if (moving) {
        step = std::min(step, 0.5f * angle);
    }
    if (!(step > 0.0f) || !std::isfinite(step)) {
        return false;
    }
    m_turnSpeed = std::min(step, angle) / dt;
    m_turnAxis  = axis;
    Vec3 newUp = target;
    if (step < angle) {
        newUp = rotateAbout(m_up, axis, step).normalized();
        if (!isFinite(newUp) || newUp.lengthSquared() < 0.5f) {
            return false;
        }
    }
    // What it turns about. On the ground, the centre of its lower cap; in the
    // air, its middle. And the lower cap again when the feet already rest on
    // something that holds its weight though the body does not stand yet
    // (v0.6.7C-R2: lying low over a floor when gravity came back, it gets up
    // from where its feet are, instead of turning about its middle into the
    // floor and being pushed out of it).
    f32 pivotHeight = m_grounded ? m_config.radius : 0.5f * m_height;
    if (!m_grounded) {
        const Vec3 feetCap = m_position + m_up * m_config.radius;
        SweepHit under{};
        if (sweep(Capsule::sphere(feetCap, m_config.radius * 0.98f), m_down, 0.03f + m_config.radius * 0.02f, under, {},
                  kQueryStatic | kQueryKinematic) &&
            Vec3::dot(under.normal, m_down) <= -(std::cos(m_config.maxSlopeAngle) - 1.0e-4f)) {
            pivotHeight = m_config.radius;
        }
    }
    const Vec3 pivot      = m_position + m_up * pivotHeight;
    m_up                  = newUp;
    m_position            = pivot - m_up * pivotHeight;
    m_aligned             = step >= angle;
    if (m_aligned) {
        m_turnSpeed = 0.0f;
    }
    m_events.reoriented   = true;
    return true;
}

// Whether a surface with this normal carries the character: it has weight,
// and the surface is ground for the gravity it feels as well as for the
// capsule (isWalkableNormal). The two are one question whenever up is opposite
// to gravity, which is always except while the capsule is turning; then a
// floor that gravity has just left is no longer stood on, and a wall that
// gravity now presses on is, as soon as the capsule has turned enough.
bool CharacterController::supports(const Vec3& groundNormal) const noexcept {
    if (m_weightless) {
        return false;
    }
    if (m_aligned) {
        return true;
    }
    return Vec3::dot(groundNormal, m_down) <= -(std::cos(m_config.maxSlopeAngle) - 1.0e-4f);
}

// ---------------------------------------------------------------------------
// Ground
// ---------------------------------------------------------------------------
// Moves with the body under the feet by the displacement that body will have
// in the coming physics step (exact for a rotating body: the contact point is
// rotated, not advanced along its tangent).
void CharacterController::rideGround(const GroundProbe& ground, f32 dt) {
    m_baseVelocity   = Vec3::zero();
    m_groundYawDelta = 0.0f;
    if (ground.bodyType == BodyType::Static) {
        return;
    }
    const RigidBody* body = m_world->getBody(ground.body);
    if (body == nullptr) {
        return;
    }
    Vec3 displacement = body->linearVelocity * dt;
    const f32 spin    = body->angularVelocity.length();
    if (spin > 1.0e-6f && !body->lockRotation) {
        const Vec3 arm = ground.point - body->position;
        displacement += rotateAbout(arm, body->angularVelocity / spin, spin * dt) - arm;
        m_groundYawDelta = Vec3::dot(body->angularVelocity, m_up) * dt;
    }
    const f32 distance = displacement.length();
    if (!std::isfinite(distance)) {
        m_groundYawDelta = 0.0f;
        return;
    }
    m_baseVelocity = displacement / dt;
    if (distance > kMinMove) {
        SweepHit hit{};
        sweepMove(m_position, displacement / distance, distance, hit, ground.body); // carried, unless a wall is in the way
    }
}

void CharacterController::leaveGround(bool jumped) {
    if (m_grounded) {
        m_velocity += m_baseVelocity; // keep the momentum of the ground
    }
    m_baseVelocity = Vec3::zero();
    m_grounded     = false;
    m_groundBody   = {};
    if (!jumped) {
        m_coyoteTimer       = m_config.coyoteTime;
        m_events.leftGround = true;
    }
}

void CharacterController::land(const GroundProbe& ground, f32 impactSpeed) {
    Vec3 groundVelocity{};
    if (ground.bodyType != BodyType::Static) {
        if (const RigidBody* body = m_world->getBody(ground.body)) {
            groundVelocity = body->velocityAtPoint(ground.point);
        }
    }
    const Vec3 relative   = m_velocity - groundVelocity;
    f32 speed             = std::max(impactSpeed, -Vec3::dot(relative, m_up));
    if (m_recentImpactAge < kRecentImpactTime) {
        // It met this ground while still turning to it: the capsule slid on
        // it as on a wall and the speed it arrived with was spent there.
        speed = std::max(speed, m_recentImpact);
    }
    m_recentImpact        = 0.0f;
    m_recentImpactAge     = 1.0e9f;
    m_events.landed       = true;
    m_events.landingSpeed = std::max(speed, 0.0f);
    m_velocity            = horizontal(relative);
    m_grounded            = true;
    m_jumping             = false;
    m_coyoteTimer         = 0.0f;
    m_steepNormal         = Vec3::zero();

    // Landing on a dynamic body: an inelastic hit with the reduced mass of
    // the pair, bounded so a light body is not fired into the floor.
    if (m_config.applyWeight && ground.bodyType == BodyType::Dynamic && speed > 0.5f) {
        if (RigidBody* body = m_world->getBodyMut(ground.body); body != nullptr && body->hasFiniteMass()) {
            const f32 reduced = (m_config.mass * body->mass) / (m_config.mass + body->mass);
            const f32 impulse = std::min(reduced * speed, body->mass * 3.0f);
            body->applyImpulseAtPoint(m_up * -impulse, ground.point);
        }
    }
}

void CharacterController::jump() {
    const f32 referenceGravity = m_world->config().gravity.length() * m_config.gravityScale;
    const f32 jumpHeight       = std::max(m_config.jumpHeight, 0.0f) * m_modifiers.jumpHeightScale;
    const f32 speed            = std::sqrt(2.0f * std::max(referenceGravity, 0.1f) * jumpHeight);
    if (m_grounded && m_config.applyWeight && m_groundBodyType == BodyType::Dynamic) {
        if (RigidBody* body = m_world->getBodyMut(m_groundBody); body != nullptr && body->hasFiniteMass()) {
            const f32 reduced = (m_config.mass * body->mass) / (m_config.mass + body->mass);
            body->applyImpulseAtPoint(m_up * -std::min(reduced * speed, body->mass * 3.0f), m_groundPoint); // push-off
        }
    }
    if (m_dodging || m_dodgeRequested) {
        // A jump cuts a dodge short (v0.6.7D) and takes off with what a
        // running jump would: the dash itself is not carried into the air.
        m_dodgeRequested = false;
        endDodge(true);
        const f32 limit  = std::max(m_config.sprintSpeed, m_config.dodgeExitSpeed) * m_modifiers.speedScale;
        const Vec3 along = horizontal(m_velocity);
        const f32 dashed = along.length();
        if (dashed > limit && dashed > 1.0e-6f) {
            m_velocity = m_velocity - along + along * (limit / dashed);
        }
    }
    const Vec3 world = m_grounded ? m_velocity + m_baseVelocity : m_velocity;
    // On the ground the jump adds to the ground's own vertical motion; in the
    // air (coyote time) it replaces whatever fall has started.
    const f32 carried = m_grounded ? Vec3::dot(world, m_up) : 0.0f;
    m_velocity        = horizontal(world) + m_up * (carried + speed);
    m_baseVelocity    = Vec3::zero();
    m_grounded        = false;
    m_groundBody      = {};
    m_jumping         = true;
    m_jumpBufferTimer = 0.0f;
    m_coyoteTimer     = 0.0f;
    m_stuckTimer      = 0.0f;
    m_events.jumped   = true;
}

// ---------------------------------------------------------------------------
// Velocity
// ---------------------------------------------------------------------------
void CharacterController::applyExternalVelocity(f32 dt) {
    const Vec3 delta = m_pendingVelocity + m_pendingForce * (dt / std::max(m_config.mass, 1.0e-4f));
    const bool any   = m_hasVelocityOverride || delta.lengthSquared() > 0.0f;
    if (m_dodging && any && (m_hasVelocityOverride || !isFinite(delta) ||
                             delta.lengthSquared() > m_config.dodgeInterruptSpeed * m_config.dodgeInterruptSpeed)) {
        endDodge(true); // struck or set from outside: the dodge is over and what was given stands
    }
    if (any && isFinite(delta) && (!m_hasVelocityOverride || isFinite(m_velocityOverride))) {
        const Vec3 world  = (m_hasVelocityOverride ? m_velocityOverride : velocity()) + delta;
        const Vec3 change = world - velocity();
        if (!m_grounded) {
            m_velocity = world;
        } else if (Vec3::dot(change + gravity() * dt, m_up) > 1.0e-5f) {
            // More lift than gravity takes back in this tick: off the ground.
            leaveGround(false);
            m_velocity = world;
        } else {
            m_velocity = horizontal(world - m_baseVelocity);
        }
    }
    m_pendingForce        = Vec3::zero();
    m_pendingVelocity     = Vec3::zero();
    m_hasVelocityOverride = false;
}

void CharacterController::updateGroundVelocity(const CharacterInput& input, f32 dt) {
    Vec3 wish      = horizontal(input.move);
    const f32 push = wish.length();
    if (push > 1.0f) {
        wish = wish / push;
    } else if (push < 1.0e-4f || !isFinite(wish)) {
        wish = Vec3::zero();
    }
    const bool moving  = wish.lengthSquared() > 0.0f;
    const f32 maxSpeed = m_modifiers.speedScale *
                         (m_crouching ? m_config.crouchSpeed : ((input.sprint && moving) ? m_config.sprintSpeed : m_config.walkSpeed));
    const Vec3 target  = wish * maxSpeed;
    const Vec3 current = horizontal(m_velocity);
    f32 rate           = moving ? m_config.groundAcceleration : m_config.groundDeceleration;
    if (moving && Vec3::dot(current, target) < 0.0f) {
        rate = std::max(rate, m_config.groundDeceleration); // reversing brakes at least as hard as stopping
    }
    // Grip of what is under the feet: the friction of that body, as the
    // solver would read it. Exactly 1 on every ordinary material.
    m_traction = 1.0f;
    if (const RigidBody* ground = m_world->getBody(m_groundBody)) {
        const f32 full = std::max(m_config.slipperyFriction, 1.0e-3f);
        const f32 grip = ground->material.staticFriction / full;
        m_traction     = std::isfinite(grip) ? std::clamp(grip, std::clamp(m_config.minTraction, 0.0f, 1.0f), 1.0f) : 1.0f;
    }
    m_velocity = moveTowards(current, target, std::max(rate, 0.0f) * m_traction * dt);
}

// Gravity and air control. Returns the velocity to move with in this tick
// (the average of the tick, so heights do not depend on the step length).
Vec3 CharacterController::updateAirVelocity(const CharacterInput& input, f32 dt) {
    const Vec3 before = m_velocity;
    Vec3 acceleration = gravity();
    if (m_jumping) {
        if (Vec3::dot(before, m_up) <= 0.0f) {
            m_jumping = false;
        } else if (!input.jumpHeld) {
            acceleration = acceleration * std::max(m_config.jumpCutGravityScale, 1.0f); // released early: shorter jump
        }
    }
    Vec3 after = before + acceleration * dt;
    if (m_dodging) {
        // Over an edge the dodge goes on across up as it would on the ground;
        // gravity has the rest. No steering on top of it.
        const Vec3 across = dodgeVelocity(input, dt);
        const f32 rise0   = Vec3::dot(before, m_up);
        const f32 rise1   = Vec3::dot(after, m_up);
        m_velocity        = across + m_up * rise1;
        return across + m_up * (0.5f * (rise0 + rise1));
    }

    Vec3 wish      = horizontal(input.move);
    const f32 push = wish.length();
    if (push > 1.0f) {
        wish = wish / push;
    }
    if (m_steepNormal.lengthSquared() > 0.0f) {
        // No steering up a slope that is too steep to stand on.
        const Vec3 away = horizontal(m_steepNormal).normalized();
        const f32 into  = Vec3::dot(wish, away);
        if (into < 0.0f) {
            wish -= away * into;
        }
    }
    if (wish.lengthSquared() > 1.0e-8f && isFinite(wish)) {
        const Vec3 planar   = horizontal(after);
        const f32 vertical  = Vec3::dot(after, m_up);
        const f32 speed     = planar.length();
        const f32 maxSpeed  = m_modifiers.speedScale *
                              (m_crouching ? m_config.crouchSpeed : (input.sprint ? m_config.sprintSpeed : m_config.walkSpeed));
        Vec3 steered        = planar + wish * (m_config.airAcceleration * dt);
        const f32 limit     = std::max(speed, maxSpeed);
        const f32 newSpeed  = steered.length();
        if (newSpeed > limit) {
            steered = steered * (limit / newSpeed);
        }
        after = steered + m_up * vertical;
    }
    const f32 total = after.length();
    if (total > m_config.terminalSpeed && m_config.terminalSpeed > 0.0f) {
        after = after * (m_config.terminalSpeed / total);
    }
    m_velocity = after;
    return (before + after) * 0.5f;
}

// ---------------------------------------------------------------------------
// Movement
// ---------------------------------------------------------------------------
// Removes from `velocity` what moves into the planes touched so far: along
// one plane, along the crease of two, or nothing in a corner of three.
Vec3 CharacterController::clipVelocity(const Vec3& velocity, const Vec3* planes, usize planeCount) noexcept {
    constexpr f32 kOverclip = 1.001f; // leaves the plane slightly instead of grazing it again
    for (usize i = 0; i < planeCount; ++i) {
        const f32 into = Vec3::dot(velocity, planes[i]);
        if (into >= 0.0f) {
            continue;
        }
        Vec3 clipped = velocity - planes[i] * (into * kOverclip);
        for (usize j = 0; j < planeCount; ++j) {
            if (j == i) {
                continue;
            }
            const f32 intoJ = Vec3::dot(clipped, planes[j]);
            if (intoJ >= 0.0f) {
                continue;
            }
            clipped = clipped - planes[j] * (intoJ * kOverclip);
            if (Vec3::dot(clipped, planes[i]) >= 0.0f) {
                continue;
            }
            Vec3 crease   = Vec3::cross(planes[i], planes[j]);
            const f32 len = crease.length();
            if (len < 1.0e-4f) {
                return Vec3::zero();
            }
            crease  = crease / len;
            clipped = crease * Vec3::dot(crease, velocity);
            for (usize k = 0; k < planeCount; ++k) {
                if (k != i && k != j && Vec3::dot(clipped, planes[k]) < 0.0f) {
                    return Vec3::zero();
                }
            }
        }
        return clipped;
    }
    return velocity;
}

// A dynamic body in the way gets an impulse along the push direction: the
// momentum of the first hit (reduced mass of the pair) plus pushForce for the
// tick. Returns true when that brings it up to the character's speed, so it
// is not an obstacle; a body too heavy for the push blocks like a wall and
// gains speed over the following ticks.
bool CharacterController::pushDynamicBody(const SweepHit& hit, const Vec3& worldVelocity, f32 dt) {
    RigidBody* body = m_world->getBodyMut(hit.body);
    if (body == nullptr || !body->hasFiniteMass()) {
        return false;
    }
    const Vec3 direction = hit.normal * -1.0f;
    if (Vec3::dot(direction, m_up) < -0.7f) {
        return false; // pressing down on it is the weight's job (applyGroundLoad)
    }
    const f32 closing = Vec3::dot(worldVelocity - body->velocityAtPoint(hit.point), direction);
    if (closing <= 1.0e-3f) {
        return true; // already moving away
    }
    // Pushed near the height of its centre so a shove does not tip it over.
    const Vec3 point = hit.point + m_up * (0.75f * Vec3::dot(body->position - hit.point, m_up));
    const Vec3 arm   = Vec3::cross(point - body->position, direction);
    const f32 invEff = body->invMass + (body->lockRotation ? 0.0f : Vec3::dot(arm, body->worldInvInertia * arm));
    if (!(invEff > 1.0e-8f)) {
        return false;
    }
    const f32 wanted = closing / invEff;
    // Each tick the walk acceleration presses the character against the body
    // again; only the closing speed beyond that is a hit carrying momentum.
    const f32 sustained = 2.0f * m_config.groundAcceleration * dt;
    const f32 reduced   = (m_config.mass * body->mass) / (m_config.mass + body->mass);
    const f32 limit     = std::max(m_config.pushForce, 0.0f) * dt + reduced * std::max(closing - sustained, 0.0f);
    const f32 impulse   = std::min(wanted, limit);
    if (impulse > 0.0f && std::isfinite(impulse)) {
        body->applyImpulseAtPoint(direction * impulse, point);
    }
    return impulse >= 0.9f * wanted;
}

// Walks along the ground plane with the horizontal velocity kept: slopes
// change the height, not the speed over the ground. Anything that is not
// walkable is a wall whose normal is flattened, so nothing steep is climbed.
CharacterController::SlideResult CharacterController::slideGround(Vec3& feet, const Vec3& velocity, const Vec3& groundNormal,
                                                                  f32 dt, bool push) {
    SlideResult result{};
    const Vec3 original = velocity;
    Vec3 v              = velocity;
    Vec3 normal         = isWalkableNormal(groundNormal) ? groundNormal : m_up;
    Vec3 planes[kMaxPlanes];
    usize planeCount = 0;
    f32 timeLeft     = dt;
    for (int bump = 0; bump < kMaxBumps && timeLeft > 1.0e-6f; ++bump) {
        if (v.lengthSquared() < 1.0e-8f) {
            break;
        }
        const Vec3 along = v - m_up * (Vec3::dot(v, normal) / std::max(Vec3::dot(normal, m_up), 0.2f));
        const Vec3 delta = along * timeLeft;
        const f32 dist   = delta.length();
        if (dist < kMinMove) {
            break;
        }
        SweepHit hit{};
        const f32 moved = sweepMove(feet, delta / dist, dist, hit);
        timeLeft *= 1.0f - moved / dist;
        if (!hit.hit) {
            break;
        }
        const bool dynamic = hit.bodyType == BodyType::Dynamic;
        if (!dynamic && isWalkableNormal(hit.normal)) {
            normal = hit.normal; // a ramp begins or ends: keep walking on the new plane
            recordContact(hit, CharacterContact::Kind::Ground);
            continue;
        }
        if (dynamic) {
            recordContact(hit, CharacterContact::Kind::Dynamic);
            if (push && pushDynamicBody(hit, v + m_baseVelocity, dt)) {
                break; // it gives way: nothing lost but the rest of this tick
            }
        }
        result.blocked = true;
        const f32 upDot = Vec3::dot(hit.normal, m_up);
        Vec3 wall       = horizontal(hit.normal);
        const f32 flat  = wall.length();
        if (flat < 1.0e-3f) {
            if (!dynamic) {
                recordContact(hit, CharacterContact::Kind::Ceiling);
            }
            v = Vec3::zero(); // the head meets the ceiling on the way up a ramp
            break;
        }
        if (!dynamic) {
            recordContact(hit, upDot > kMinEdgeUp ? CharacterContact::Kind::Steep : CharacterContact::Kind::Wall);
        }
        if (planeCount < kMaxPlanes) {
            planes[planeCount++] = wall / flat;
        }
        v = clipVelocity(v, planes, planeCount);
        if (Vec3::dot(v, original) <= 0.0f) {
            v = Vec3::zero(); // deflected backwards: stop instead of oscillating in a corner
            break;
        }
    }
    result.velocity = v;
    return result;
}

// Free flight: slides along whatever is hit with its real normal. Reaching
// walkable ground while descending ends the flight and the rest of the tick
// is walked.
CharacterController::SlideResult CharacterController::slideAir(Vec3& feet, const Vec3& velocity, f32 dt) {
    SlideResult result{};
    const Vec3 original = velocity;
    Vec3 v              = velocity;
    usize planeCount    = 0;
    f32 timeLeft        = dt;
    for (int bump = 0; bump < kMaxBumps && timeLeft > 1.0e-6f; ++bump) {
        const f32 speed = v.length();
        const f32 dist  = speed * timeLeft;
        if (dist < kMinMove) {
            break;
        }
        SweepHit hit{};
        const f32 moved = sweepMove(feet, v / speed, dist, hit);
        timeLeft *= 1.0f - moved / dist;
        if (!hit.hit) {
            break;
        }
        const bool dynamic = hit.bodyType == BodyType::Dynamic;
        const f32 upDot    = Vec3::dot(hit.normal, m_up);
        if (dynamic) {
            recordContact(hit, CharacterContact::Kind::Dynamic);
            if (pushDynamicBody(hit, v, dt)) {
                break;
            }
        }
        if (!m_aligned && !m_weightless && !dynamic) {
            // Ground for gravity, met before the capsule has turned to it.
            const f32 closing = -Vec3::dot(v, hit.normal);
            if (closing > result.supportImpact && supports(hit.normal)) {
                result.supportImpact = closing;
            }
        }
        if (Vec3::dot(v, m_up) <= 0.0f && upDot > kMinEdgeUp) {
            const Surface surface = classifySurface(hit);
            if (surface.walkable) {
                recordContact(hit, CharacterContact::Kind::Ground);
                const f32 impact         = -Vec3::dot(v, m_up);
                const SlideResult walked = slideGround(feet, horizontal(v), surface.normal, timeLeft, true);
                result.velocity          = walked.velocity;
                result.blocked           = walked.blocked;
                result.landed            = true;
                result.landingSpeed      = impact;
                return result;
            }
        }
        if (!dynamic) {
            recordContact(hit,
                          upDot < -kMinEdgeUp ? CharacterContact::Kind::Ceiling
                                              : (upDot > kMinEdgeUp ? CharacterContact::Kind::Steep : CharacterContact::Kind::Wall));
            if (upDot > kMinEdgeUp) {
                result.steepNormal = hit.normal;
            }
        }
        result.blocked = true;
        // Sliding along a leaning surface would turn speed into height: the
        // rim of a ledge or a steep slope would carry the character above
        // what its jump reaches. When the deflection would lift it, the
        // surface acts as a wall instead (its normal flattened).
        Vec3 plane = hit.normal;
        if (upDot > kMinEdgeUp) {
            const f32 upBefore = Vec3::dot(v, m_up);
            const Vec3 trial   = clipVelocity(v, &plane, 1);
            if (Vec3::dot(trial, m_up) > std::max(upBefore, 0.0f) + 1.0e-4f) {
                const Vec3 wall = horizontal(hit.normal);
                const f32 flat  = wall.length();
                if (flat > 1.0e-3f) {
                    plane = wall / flat;
                }
            }
        }
        if (planeCount < kMaxPlanes) {
            result.planes[planeCount++] = plane;
        }
        v = clipVelocity(v, result.planes.data(), planeCount);
        if (Vec3::dot(v, original) <= 0.0f) {
            v = Vec3::zero();
            break;
        }
    }
    result.planeCount = planeCount;
    result.velocity   = v;
    return result;
}

// The plain move was blocked: try the same move from one step higher and come
// back down. Accepted when it ends on walkable ground that is not a dynamic
// body, higher than the start and further along than the plain move.
bool CharacterController::tryStepUp(const Vec3& startFeet, const Vec3& plainFeet, const Vec3& velocity, f32 dt,
                                    Vec3& outFeet, Vec3& outVelocity) {
    const f32 stepHeight = m_config.stepHeight;
    Vec3 feet            = startFeet;
    SweepHit hit{};
    const f32 raised = sweepMove(feet, m_up, stepHeight, hit);
    if (raised < 0.02f) {
        return false; // no head room
    }
    const SlideResult over = slideGround(feet, velocity, m_up, dt, false);
    sweepMove(feet, m_up * -1.0f, raised, hit);
    if (!hit.hit || hit.bodyType == BodyType::Dynamic) {
        return false; // nothing under the raised position: it was not a step
    }
    if (!classifySurface(hit).walkable) {
        return false;
    }
    // The surface itself must be within a step of where the feet started. On
    // the rim of a taller obstacle the feet end lower than its top, and
    // accepting that would climb it in two goes.
    if (Vec3::dot(hit.point - startFeet, m_up) > stepHeight + 0.01f) {
        return false;
    }
    const f32 rise = Vec3::dot(feet - startFeet, m_up);
    if (rise < 1.0e-3f || rise > stepHeight + 1.0e-3f) {
        return false;
    }
    if (horizontal(feet - startFeet).lengthSquared() <= horizontal(plainFeet - startFeet).lengthSquared() + 1.0e-8f) {
        return false;
    }
    recordContact(hit, CharacterContact::Kind::Step);
    outFeet     = feet;
    outVelocity = over.velocity;
    return true;
}

// ---------------------------------------------------------------------------
// Dynamic bodies
// ---------------------------------------------------------------------------
void CharacterController::applyGroundLoad() {
    if (!m_grounded || !m_config.applyWeight || m_groundBodyType != BodyType::Dynamic) {
        return;
    }
    RigidBody* body = m_world->getBodyMut(m_groundBody);
    if (body == nullptr || !body->hasFiniteMass()) {
        return;
    }
    // The real weight (unscaled gravity), consumed by the next physics step.
    const Vec3 weight = rawGravity() * m_config.mass;
    if (isFinite(weight)) {
        body->applyForceAtPoint(weight, m_groundPoint);
    }
}

Vec3 CharacterController::proxyPoint(usize index, const Vec3& feet, f32 height, const Vec3& up) const noexcept {
    const f32 r   = m_config.radius;
    const f32 h   = std::max(height, 2.0f * r);
    const Vec3 a  = feet + up * r; // the capsule's axis, as capsuleAt() makes it
    const Vec3 b  = feet + up * (h - r);
    const f32 t   = static_cast<f32>(index) / static_cast<f32>(kProxyCount - 1u);
    return a + (b - a) * t;
}

void CharacterController::removeProxies() noexcept {
    for (BodyHandle& handle : m_proxies) {
        if (!handle.isNull()) {
            m_world->removeBody(handle); // false for a handle the world already dropped
            handle = {};
        }
    }
}

// The solver does not know the capsule, so kinematic spheres along its axis
// stand in for it: dynamic bodies bounce off and rest on the character, and
// the bounded kinematic push (v0.5) keeps a body squeezed between the
// character and a wall from being fired away. They are smaller than the
// capsule: what the character merely touches or walks into is handled by the
// controller's own explicit pushes, not by the proxies.
void CharacterController::ensureProxies() {
    if (!m_config.collisionProxy) {
        removeProxies();
        return;
    }
    bool alive = true;
    for (const BodyHandle handle : m_proxies) {
        alive &= m_world->isAlive(handle);
    }
    if (alive) {
        return;
    }
    removeProxies();
    PhysicsMaterial material{};
    material.name               = "Character";
    material.staticFriction     = 0.5f;
    material.dynamicFriction    = 0.4f;
    material.restitution        = 0.0f;
    material.restitutionCombine = CombineMode::Minimum;
    const f32 radius            = std::max(m_config.radius - kProxyInset, 0.05f);
    const CollisionFilter filter{kCharacterCollisionCategory, m_config.collisionMask & ~kCharacterCollisionCategory};
    for (usize i = 0; i < kProxyCount; ++i) {
        m_proxies[i] = m_world->createBody(BodyType::Kinematic, Collider::makeSphere(radius), material,
                                           proxyPoint(i, m_position, m_height, m_up));
        m_world->setCollisionFilter(m_proxies[i], filter);
    }
    m_teleported = true; // placed where the character is, not swept there
}

// The proxies start the physics step where the character was and carry the
// velocity that takes them to where it is now, so the solver sees the motion.
void CharacterController::syncProxies(const Vec3& startFeet, f32 startHeight, const Vec3& startUp, f32 dt) {
    if (!m_config.collisionProxy) {
        return;
    }
    const f32 radius = std::max(m_config.radius - kProxyInset, 0.05f);
    for (usize i = 0; i < kProxyCount; ++i) {
        RigidBody* body = m_world->getBodyMut(m_proxies[i]);
        if (body == nullptr) {
            continue;
        }
        const Vec3 from     = proxyPoint(i, startFeet, startHeight, startUp); // a turn of the capsule is motion too
        const Vec3 to       = proxyPoint(i, m_position, m_height, m_up);
        const Vec3 velocity = (to - from) / dt;
        if (m_teleported || !isFinite(velocity) || velocity.lengthSquared() > kMaxProxySpeed * kMaxProxySpeed) {
            body->position       = to;
            body->linearVelocity = Vec3::zero();
        } else {
            body->position       = from;
            body->linearVelocity = velocity;
        }
        body->collider.radius = radius;
    }
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------
void CharacterController::update(const CharacterInput& input, f32 dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    m_events            = CharacterEvents{};
    m_events.teleported = m_teleported;
    if (m_dodgeCutPending) {
        m_events.dodgeEnded       = true;
        m_events.dodgeInterrupted = true;
        m_dodgeCutPending         = false;
    }
    m_debug             = CharacterDebugInfo{};
    m_sweepCount        = 0;
    m_groundYawDelta    = 0.0f;
    m_config.radius     = std::max(m_config.radius, 0.05f);
    ensureProxies();

    const Vec3 startFeet  = m_position;
    const f32 startHeight = m_height;
    const Vec3 startUp    = m_up;

    m_jumpBufferTimer = input.jumpPressed ? m_config.jumpBufferTime : std::max(m_jumpBufferTimer - dt, 0.0f);
    m_coyoteTimer     = std::max(m_coyoteTimer - dt, 0.0f);
    m_recentImpactAge = std::min(m_recentImpactAge + dt, 1.0e9f);

    // The gravity of this tick and the frame it gives (v0.6.7B). A turn is a
    // move like any other: static geometry has the last word. If the capsule
    // as turned cannot be taken out of what it then overlaps, the turn is not
    // made and the character stays as it was, to try again next tick.
    const bool turned = reorient(input, dt);
    updateShape(input.crouch);
    depenetrate();
    if (turned && m_events.crushed) {
        m_up        = startUp;
        m_position  = startFeet;
        m_aligned   = false;
        m_turnSpeed = 0.0f; // held: it starts again from rest
        depenetrate();
        m_events.reoriented      = false;
        m_events.reorientBlocked = true;
    }

    // Ground as the physics step left it. Only what carries the character's
    // weight is ground (supports): gravity pointing away from a surface, or
    // along it, or no gravity at all, cannot hold the character on it.
    const f32 snapDistance = std::max(m_config.groundSnapDistance, kGroundTolerance);
    {
        const bool wasGrounded   = m_grounded;
        // Without weight the probe reaches as far as legs do: what is within
        // that reach under the feet can be pushed off.
        const f32 reach          = (wasGrounded || m_weightless) ? snapDistance : kGroundTolerance;
        const GroundProbe ground = probeGround(m_position, reach, 0.0f);
        m_touchingBelow          = ground.hit && ground.distance <= (m_weightless ? snapDistance : kGroundTolerance);
        bool grounded = ground.hit && ground.walkable && supports(ground.normal) &&
                        ground.distance <= (wasGrounded ? snapDistance : kGroundTolerance);
        if (grounded && !wasGrounded) {
            Vec3 groundVelocity{};
            if (const RigidBody* body = m_world->getBody(ground.body)) {
                groundVelocity = body->velocityAtPoint(ground.point);
            }
            grounded = Vec3::dot(m_velocity - groundVelocity, m_up) <= 0.01f; // not on the way up
        }
        if (grounded) {
            if (!wasGrounded) {
                land(ground, 0.0f);
            }
            if (wasGrounded && ground.distance > kSmoothedSnap) {
                m_stepOffset += ground.distance; // the ground dropped away under the feet
            }
            m_position -= m_up * ground.distance;
            m_groundNormal   = ground.normal;
            m_groundPoint    = ground.point;
            m_groundBody     = ground.body;
            m_groundBodyType = ground.bodyType;
            rideGround(ground, dt);
        } else if (wasGrounded) {
            leaveGround(false);
        }
    }

    // A dodge needs weight: it is the legs pushing off what holds it (v0.6.7D).
    if (m_weightless) {
        endDodge(true);
        m_dodgeRequested = false;
    }

    applyExternalVelocity(dt);

    // v0.6.7D: the dodge asked for begins here, at full speed in this tick.
    if (m_dodgeRequested) {
        m_dodgeRequested = false;
        if (m_dodging) {
            endDodge(false); // chained: the one before hands over its exit speed
            m_events.dodgeEnded = true;
        }
        m_dodging       = true;
        m_dodgeTime     = 0.0f;
        m_events.dodged = true;
    }

    // Without weight there is no ground, but legs still push off what the
    // feet touch. A jump pressed with a dodge waits one tick (the buffer
    // keeps it): the dodge is under way, and the jump then cuts it short.
    if (m_jumpBufferTimer > 0.0f && !m_events.dodged &&
        (m_grounded || m_coyoteTimer > 0.0f || m_stuckTimer > kStuckJumpTime || (m_weightless && m_touchingBelow))) {
        jump();
    }

    f32 airLandingSpeed = 0.0f;
    bool airLanded      = false;
    m_steepNormal       = m_grounded ? Vec3::zero() : m_steepNormal;
    if (m_grounded) {
        if (m_dodging) {
            m_velocity = dodgeVelocity(input, dt); // not eased in: the dash is at its speed in the tick it is asked
        } else {
            updateGroundVelocity(input, dt);
        }
        const Vec3 intended = m_velocity;
        Vec3 feet           = m_position;
        SlideResult walked  = slideGround(feet, intended, m_groundNormal, dt, true);
        if (walked.blocked && m_config.stepHeight > 0.0f) {
            Vec3 stepFeet{};
            Vec3 stepVelocity{};
            if (tryStepUp(m_position, feet, intended, dt, stepFeet, stepVelocity)) {
                m_stepOffset -= Vec3::dot(stepFeet - m_position, m_up); // the view catches up over a few frames
                feet               = stepFeet;
                walked.velocity    = stepVelocity;
                m_events.steppedUp = true;
            }
        }
        m_position = feet;
        m_velocity = horizontal(walked.velocity);
    } else {
        const Vec3 moveVelocity = updateAirVelocity(input, dt); // m_velocity is now the end-of-tick velocity
        const Vec3 endVelocity  = m_velocity;
        const SlideResult flown = slideAir(m_position, moveVelocity, dt);
        if (flown.supportImpact > 0.0f) {
            m_recentImpact    = m_recentImpactAge < kRecentImpactTime ? std::max(m_recentImpact, flown.supportImpact) : flown.supportImpact;
            m_recentImpactAge = 0.0f;
        }
        if (flown.landed) {
            airLanded       = true;
            airLandingSpeed = flown.landingSpeed;
            m_velocity      = flown.velocity;
        } else if (flown.blocked) {
            // The move used the tick's average velocity; what the tick added
            // on top must not point back into the surfaces just hit.
            m_velocity = clipVelocity(flown.velocity + (endVelocity - moveVelocity), flown.planes.data(), flown.planeCount);
        }
        m_steepNormal = flown.steepNormal;
    }
    if (m_dodging) {
        m_dodgeTime += dt;
        if (m_dodgeTime >= std::max(m_config.dodgeDuration, 1.0e-3f) - 1.0e-6f) {
            endDodge(false);
        }
    }

    // Ground where it will be after the physics step that follows.
    {
        const GroundProbe ground = probeGround(m_position, (m_grounded || m_weightless) ? snapDistance : kGroundTolerance, dt);
        m_touchingBelow          = ground.hit && ground.distance <= (m_weightless ? snapDistance : kGroundTolerance);
        bool grounded = ground.hit && ground.walkable && supports(ground.normal) &&
                        ground.distance <= (m_grounded ? snapDistance : kGroundTolerance);
        if (grounded && !m_grounded && !airLanded) {
            Vec3 groundVelocity{};
            if (const RigidBody* body = m_world->getBody(ground.body)) {
                groundVelocity = body->velocityAtPoint(ground.point);
            }
            grounded = Vec3::dot(m_velocity - groundVelocity, m_up) <= 0.01f;
        }
        m_debug.groundHit      = ground.hit;
        m_debug.groundEdge     = ground.edge;
        m_debug.groundPoint    = ground.point;
        m_debug.groundNormal   = ground.normal;
        m_debug.groundDistance = ground.distance;
        if (grounded) {
            if (!m_grounded) {
                land(ground, airLandingSpeed);
            } else if (ground.edge || ground.distance > kSmoothedSnap) {
                m_stepOffset += ground.distance; // going down a step: ease the view down
            }
            m_position -= m_up * ground.distance;
            m_groundNormal   = ground.normal;
            m_groundPoint    = ground.point;
            m_groundBody     = ground.body;
            m_groundBodyType = ground.bodyType;
        } else if (m_grounded) {
            leaveGround(false);
        }
    }

    applyGroundLoad();
    syncProxies(startFeet, startHeight, startUp, dt);

    // A character wedged where it can neither stand nor fall may jump out.
    // Floating still without weight is not being wedged: there it pushes off
    // what its feet touch, or nothing.
    if (!m_grounded && !m_weightless && (m_position - startFeet).lengthSquared() < 1.0e-8f) {
        m_stuckTimer += dt;
    } else {
        m_stuckTimer = 0.0f;
    }

    if (m_config.stepSmoothingRate > 0.0f) {
        m_stepOffset = std::clamp(m_stepOffset * std::exp(-m_config.stepSmoothingRate * dt), -kMaxStepOffset, kMaxStepOffset);
        if (std::fabs(m_stepOffset) < 1.0e-4f) {
            m_stepOffset = 0.0f;
        }
    } else {
        m_stepOffset = 0.0f;
    }
    if (!isFinite(m_position) || !isFinite(m_velocity)) {
        // Never propagate a non-finite state: stay where the tick started.
        m_position = isFinite(startFeet) ? startFeet : Vec3::zero();
        m_velocity = Vec3::zero();
    }

    m_debug.sweeps = m_sweepCount;
    updateMoveState(input);
    m_teleported = false;
}

void CharacterController::updateMoveState(const CharacterInput& input) {
    if (m_dodging) {
        m_moveState = CharacterMoveState::Dodging;
        return;
    }
    if (!m_grounded) {
        if (m_steepNormal.lengthSquared() > 0.0f) {
            m_moveState = CharacterMoveState::Sliding;
        } else {
            m_moveState = (m_jumping && Vec3::dot(m_velocity, m_up) > 0.0f) ? CharacterMoveState::Jumping : CharacterMoveState::Falling;
        }
        return;
    }
    const f32 speed = m_velocity.length();
    if (m_crouching) {
        m_moveState = speed > 0.1f ? CharacterMoveState::CrouchWalking : CharacterMoveState::Crouching;
    } else if (speed <= 0.1f) {
        m_moveState = CharacterMoveState::Idle;
    } else {
        m_moveState = (input.sprint && speed > m_config.walkSpeed * m_modifiers.speedScale * 1.05f)
            ? CharacterMoveState::Sprinting : CharacterMoveState::Walking;
    }
}

} // namespace agi
