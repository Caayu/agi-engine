#include "agi/motion/CharacterCamera.hpp"
#include <algorithm>
#include <cmath>

namespace agi {

using math::Vec3;

namespace {

// Fraction of the way to a target covered in dt at `rate` (1/s), frame-rate independent.
[[nodiscard]] f32 approach(f32 rate, f32 dt) noexcept {
    return 1.0f - std::exp(-std::max(rate, 0.0f) * dt);
}

[[nodiscard]] f32 smoothstep(f32 t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// One frame of a critically damped approach of x (with speed v) to 0, exact
// for any dt: from rest it leaves smoothly and it never overshoots.
template <typename T>
void dampToZero(T& x, T& v, f32 omega, f32 dt) noexcept {
    const f32 e = std::exp(-std::max(omega, 0.0f) * dt);
    const T x0  = x;
    const T v0  = v;
    const T k   = v0 + x0 * omega;
    x           = (x0 + k * dt) * e;
    v           = (v0 - k * (omega * dt)) * e;
}

[[nodiscard]] f32 wrapAngle(f32 a) noexcept {
    a = std::fmod(a + math::kPi, math::kTwoPi);
    if (a < 0.0f) {
        a += math::kTwoPi;
    }
    return a - math::kPi;
}

} // namespace

void CharacterCamera::addLook(f32 yawDelta, f32 pitchDelta) noexcept {
    if (!std::isfinite(yawDelta) || !std::isfinite(pitchDelta)) {
        return;
    }
    setLook(m_yaw + yawDelta, m_pitch + pitchDelta);
}

void CharacterCamera::setLook(f32 yaw, f32 pitch) noexcept {
    if (!std::isfinite(yaw) || !std::isfinite(pitch)) {
        return;
    }
    m_yaw   = wrapAngle(yaw);
    m_pitch = std::clamp(pitch, m_config.minPitch, m_config.maxPitch);
}

Vec3 CharacterCamera::moveForward() const noexcept {
    return toWorld({std::sin(m_yaw), 0.0f, std::cos(m_yaw)});
}

Vec3 CharacterCamera::moveRight() const noexcept {
    return toWorld({std::cos(m_yaw), 0.0f, -std::sin(m_yaw)});
}

Vec3 CharacterCamera::lookDirection() const noexcept {
    const f32 c = std::cos(m_pitch);
    return toWorld({std::sin(m_yaw) * c, -std::sin(m_pitch), std::cos(m_yaw) * c});
}

Vec3 CharacterCamera::up() const noexcept {
    return toWorld(Vec3::up());
}

math::Quat CharacterCamera::heading() const noexcept {
    const math::Quat turn = math::Quat::fromAxisAngle(Vec3::up(), m_yaw);
    return m_upright ? turn : (m_frame * turn).normalized();
}

// The body stands along ITS up, which the view's frame may still be on its
// way to (v0.6.7C-R2): the facing is an angle of the view's frame, carried to
// the body's up by the shortest turn.
math::Quat CharacterCamera::bodyOrientation() const noexcept {
    const math::Quat turn = math::Quat::fromAxisAngle(Vec3::up(), m_bodyYaw);
    if (m_upright && m_bodyUp.x == 0.0f && m_bodyUp.y == 1.0f && m_bodyUp.z == 0.0f) {
        return turn;
    }
    const math::Quat facing = m_upright ? turn : (m_frame * turn).normalized();
    const Vec3 viewUp = m_upright ? Vec3::up() : m_frame.rotate(Vec3::up());
    const Vec3 across = Vec3::cross(viewUp, m_bodyUp);
    const f32 sine    = across.length();
    const f32 cosine  = Vec3::dot(viewUp, m_bodyUp);
    if (sine > 1.0e-6f) {
        return (math::Quat::fromAxisAngle(across / sine, std::atan2(sine, cosine)) * facing).normalized();
    }
    if (cosine < 0.0f) {
        return (math::Quat::fromAxisAngle(facing.rotate({0.0f, 0.0f, 1.0f}), math::kPi) * facing).normalized();
    }
    return facing;
}

// The view's up on its way to the body's (v0.6.7C-R2). The body turns as
// fast as it must (it has a landing to make); the view follows by the
// shortest way at a rate and with an acceleration of its own, so the horizon
// rolls over smoothly instead of being thrown. Nothing here touches yaw or
// pitch: what the player asks is applied where it is asked.
Vec3 CharacterCamera::followUp(const Vec3& bodyUp, f32 dt, bool atOnce) noexcept {
    const f32 maxRate = m_config.viewTurnMaxRate;
    const Vec3 across = Vec3::cross(m_viewUp, bodyUp);
    const f32 sine    = across.length();
    const f32 cosine  = Vec3::dot(m_viewUp, bodyUp);
    const f32 angle   = std::atan2(sine, cosine);
    if (atOnce || !(maxRate > 0.0f) || !(dt > 0.0f) || !std::isfinite(angle)) {
        if (atOnce || !(maxRate > 0.0f)) {
            m_viewUp        = bodyUp;
            m_viewTurnSpeed = 0.0f;
        }
        return m_viewUp;
    }
    const f32 accel = std::max(m_config.viewTurnAcceleration, 0.0f);
    f32 speed       = maxRate;
    if (accel > 0.0f) {
        speed = std::min(speed, m_viewTurnSpeed + accel * dt);
        speed = std::min(speed, std::max(math::stoppingSpeed(angle, accel, dt), accel * dt)); // it arrives at rest
    }
    const f32 step = speed * dt;
    if (!(angle > 1.0e-6f) || step >= angle) {
        // There (to the bit: upright again, the frame is the world's).
        m_viewTurnSpeed = angle > 1.0e-6f ? std::min(angle / dt, speed) : std::max(m_viewTurnSpeed - accel * dt, 0.0f);
        m_viewUp        = bodyUp;
        return m_viewUp;
    }
    Vec3 axis{};
    if (sine > 1.0e-5f) {
        axis = across / sine;
    } else {
        // Opposite (the body was put on a ceiling in one frame): rolled over
        // about where the view points on its own ground, which stays ahead.
        axis = toWorld({std::sin(m_yaw), 0.0f, std::cos(m_yaw)});
    }
    m_viewUp        = math::Quat::fromAxisAngle(axis, step).rotate(m_viewUp).normalized();
    m_viewTurnSpeed = speed;
    return m_viewUp;
}

// Carries the frame to a new up by the shortest rotation from the up it has.
// The rotation is always measured from the frame as it is, so what rounding
// leaves in one frame is taken out by the next: the frame's Y does not drift
// away from the character's up.
void CharacterCamera::carryFrame(const Vec3& up) noexcept {
    const Vec3 current = m_upright ? Vec3::up() : m_frame.rotate(Vec3::up());
    const Vec3 across  = Vec3::cross(current, up);
    const f32 sine     = across.length();
    const f32 cosine   = Vec3::dot(current, up);
    if (sine > 1.0e-7f) {
        m_frame   = (math::Quat::fromAxisAngle(across / sine, std::atan2(sine, cosine)) * m_frame).normalized();
        m_upright = false;
    } else if (cosine < 0.0f) {
        // Reversed within one frame (a snap onto a ceiling): rolled over about
        // where the view points on the ground plane, which stays ahead.
        const Vec3 ahead = toWorld({std::sin(m_yaw), 0.0f, std::cos(m_yaw)});
        m_frame          = (math::Quat::fromAxisAngle(ahead, math::kPi) * m_frame).normalized();
        m_upright        = false;
    }
    if (!m_upright && up.x == 0.0f && up.y == 1.0f && up.z == 0.0f) {
        // Upright in the world again. What is left of the frame is a turn
        // about +Y: it goes into the angles, where it means the same thing.
        const Vec3 ahead = m_frame.rotate({0.0f, 0.0f, 1.0f});
        const f32 twist  = std::atan2(ahead.x, ahead.z);
        m_yaw            = wrapAngle(m_yaw + twist);
        m_bodyYaw        = wrapAngle(m_bodyYaw + twist);
        m_frame          = math::Quat::identity();
        m_upright        = true;
    }
}

void CharacterCamera::addDistance(f32 delta) noexcept {
    if (std::isfinite(delta)) {
        m_distance = std::clamp(m_distance + delta, m_config.minDistance, m_config.maxDistance);
    }
}

const CharacterCameraPose& CharacterCamera::update(const CharacterCameraTarget& target, const PhysicsWorld& world,
                                                   const QueryFilter& filter, f32 frameDt) {
    const f32 dt = (std::isfinite(frameDt) && frameDt > 0.0f) ? std::min(frameDt, 0.25f) : 0.0f;
    m_distance   = std::clamp(m_distance, m_config.minDistance, m_config.maxDistance);
    const bool thirdPerson = m_view == CameraView::ThirdPerson;

    // The frame follows the character's up (v0.6.7B). With +Y up, as given,
    // nothing here runs and the frame stays the identity.
    if (m_snap) {
        m_frame         = math::Quat::identity();
        m_upright       = true;
        m_viewUp        = Vec3::up();
        m_viewTurnSpeed = 0.0f;
    }
    if (!(target.up.x == 0.0f && target.up.y == 1.0f && target.up.z == 0.0f) || !m_upright) {
        const Vec3 unit = target.up.normalized();
        if (std::isfinite(unit.x) && std::isfinite(unit.y) && std::isfinite(unit.z) && unit.lengthSquared() > 0.5f) {
            m_bodyUp = (unit.x == 0.0f && unit.y == 1.0f && unit.z == 0.0f) ? Vec3::up() : unit;
            // v0.6.7C-R2: the view's frame goes to the body's up at its own
            // pace (followUp); the frame is carried to where the view's up is.
            carryFrame(followUp(m_bodyUp, dt, m_snap));
        }
    } else {
        m_bodyUp        = Vec3::up();
        m_viewTurnSpeed = 0.0f;
    }

    // Posture, view blend and field of view ease towards their targets.
    const f32 eyeTarget   = target.crouching ? m_config.crouchingEyeHeight : m_config.standingEyeHeight;
    const Vec3 planarVel  = target.velocity - target.up * Vec3::dot(target.velocity, target.up);
    const f32 planarSpeed = planarVel.length();
    const f32 bobTarget   = (m_config.headBob && target.grounded && planarSpeed > 0.4f) ? std::min(planarSpeed / 4.6f, 1.5f) : 0.0f;
    const f32 kickTarget  = (target.sprinting && planarSpeed > 5.0f) ? m_config.sprintFovKick : 0.0f;
    const bool snapping = m_snap;
    if (m_snap) {
        m_eyeHeight     = eyeTarget;
        m_blend         = thirdPerson ? 1.0f : 0.0f;
        m_boom          = 1.0f;
        m_shoulderBlend = m_shoulderSide;
        m_bobWeight     = 0.0f;
        m_fovKick       = 0.0f;
        m_bodyYaw       = m_yaw;
        m_boomSpeed     = 0.0f;
        m_occluded      = 0.0f;
        m_trail         = Vec3::zero();
        m_trailSpeed    = Vec3::zero();
        m_hasLastFeet   = false;
        m_snap          = false;
    } else {
        m_eyeHeight += (eyeTarget - m_eyeHeight) * approach(m_config.eyeHeightRate, dt);
        const f32 blendStep = (m_config.viewBlendTime > 1.0e-3f) ? dt / m_config.viewBlendTime : 1.0f;
        m_blend             = std::clamp(m_blend + (thirdPerson ? blendStep : -blendStep), 0.0f, 1.0f);
        m_shoulderBlend += (m_shoulderSide - m_shoulderBlend) * approach(8.0f, dt);
        m_bobWeight += (bobTarget - m_bobWeight) * approach(8.0f, dt);
        m_fovKick += (kickTarget - m_fovKick) * approach(m_config.fovRate, dt);
    }
    const f32 blend = smoothstep(m_blend);

    // v0.6.7D: a dodge, as the sine of how far into it (0 at both ends).
    const f32 dodgeWave = (target.dodging && std::isfinite(target.dodge)) ? std::sin(math::kPi * std::clamp(target.dodge, 0.0f, 1.0f)) : 0.0f;
    // The third-person rig trails a dodge by a share of each frame's motion
    // and catches up, critically damped. Out of a dodge it is not touched.
    {
        const Vec3 moved = (m_hasLastFeet && !snapping) ? target.feetPosition - m_lastFeet : Vec3::zero();
        m_lastFeet       = target.feetPosition;
        m_hasLastFeet    = true;
        if (target.dodging && blend > 0.0f && moved.lengthSquared() < 1.0f && std::isfinite(moved.x) && std::isfinite(moved.y) &&
            std::isfinite(moved.z)) {
            m_trail -= moved * std::clamp(m_config.dodgeTrail, 0.0f, 1.0f);
        }
        if (dt > 0.0f && (m_trail.lengthSquared() > 1.0e-12f || m_trailSpeed.lengthSquared() > 1.0e-12f)) {
            dampToZero(m_trail, m_trailSpeed, m_config.dodgeTrailRate, dt);
        } else if (m_trail.lengthSquared() <= 1.0e-12f) {
            m_trail      = Vec3::zero();
            m_trailSpeed = Vec3::zero();
        }
    }

    // Body facing: with the view in first person, towards its motion in third
    // (not in a dodge: a step aside or back is not a turn to run, v0.6.7D).
    if (blend < 0.5f) {
        m_bodyYaw = m_yaw;
    } else if (planarSpeed > 0.3f && !target.dodging) {
        const Vec3 local = m_upright ? planarVel : m_frame.conjugate().rotate(planarVel); // bodyYaw is an angle of the frame
        const f32 wanted = std::atan2(local.x, local.z);
        const f32 diff   = wrapAngle(wanted - m_bodyYaw);
        const f32 step   = m_config.bodyTurnRate * dt;
        m_bodyYaw        = wrapAngle(m_bodyYaw + std::clamp(diff, -step, step));
    }

    const Vec3 forward = lookDirection();
    const Vec3 right   = moveRight();

    // First-person eye: a discreet sway tied to the distance walked, faded
    // out as the camera leaves the head.
    if (m_bobWeight > 1.0e-3f && m_config.headBobStride > 0.1f) {
        m_bobPhase = std::fmod(m_bobPhase + planarSpeed * dt / m_config.headBobStride * math::kTwoPi, math::kTwoPi);
    }
    const f32 bobScale = m_bobWeight * (1.0f - blend);
    const f32 dip      = std::max(m_config.dodgeEyeDip, 0.0f) * dodgeWave * (1.0f - blend); // v0.6.7D
    Vec3 eye           = target.feetPosition +
                         target.up * (m_eyeHeight - dip + std::sin(2.0f * m_bobPhase) * m_config.headBobVertical * bobScale) +
                         right * (std::sin(m_bobPhase) * m_config.headBobLateral * bobScale);
    const f32 dodgeFov = m_config.dodgeFovKick * dodgeWave;

    // Third-person rig, scaled by the blend so the path between the views is
    // continuous: pivot above the head, shoulder offset, then the boom.
    Vec3 pivot       = target.feetPosition + m_trail * blend + target.up * (m_eyeHeight + m_config.pivotAboveEyes * blend);
    bool obstructed  = false;
    const f32 radius = std::max(m_config.collisionRadius, 0.01f);
    const f32 margin = std::max(m_config.collisionMargin, 0.0f);

    // The view's guard (v0.6.7C-R1; CharacterCameraConfig::viewGuard). The eye
    // and the rig's pivot are wanted at heights the capsule may not reach:
    // the eyes of a character that has just crouched are still coming down
    // from standing, the pivot is over the head. Each is reached from a point
    // of the capsule's own axis (inside its cylinder: nothing solid is within
    // the capsule's radius of it) by a sphere that holds the near plane, and
    // stops where that sphere would touch something. In the open nothing is
    // touched and both are, bit for bit, where they were wanted.
    if (m_config.viewGuard && target.radius > 0.05f && target.height >= 2.0f * target.radius) {
        const f32 fov     = m_config.firstPersonFov + (m_config.thirdPersonFov - m_config.firstPersonFov) * blend + m_fovKick + dodgeFov;
        const f32 tangent = std::tan(std::clamp(0.5f * fov, 0.01f, 1.5f));
        const f32 aspect  = std::max(m_config.aspectRatio, 0.1f);
        const f32 corner  = std::max(m_config.nearPlane, 0.0f) * std::sqrt(1.0f + tangent * tangent * (1.0f + aspect * aspect));
        const f32 limit   = std::max(target.radius - 0.02f, 0.01f);
        const f32 held    = std::min(corner + std::max(m_config.viewGuardMargin, 0.0f), limit);
        const Vec3 anchor = target.feetPosition +
                            target.up * std::clamp(m_eyeHeight, target.radius, std::max(target.height - target.radius, target.radius));
        // How far short of `wanted` the sphere stops, from an anchor moved by `shift`.
        const auto shortBy = [&](const Vec3& wanted, f32 sphere, const Vec3& shift) {
            const Vec3 to    = wanted - anchor;
            const f32 length = to.length();
            if (!(length > 1.0e-5f)) {
                return 0.0f;
            }
            const ShapeCastHit hit = world.sphereCast(anchor + shift, sphere, to / length, length, filter);
            return hit.hit ? length - std::clamp(hit.distance, 0.0f, length) : 0.0f;
        };
        // Where the character will be a moment from now, as far as its body can
        // get there: a wall it runs at stops it, and the eyes do not dip for a
        // place it will not reach.
        Vec3 ahead        = target.velocity * std::max(m_config.viewGuardLookAhead, 0.0f);
        const f32 stride  = ahead.length();
        const bool moving = stride > 0.01f;
        if (moving) {
            const ShapeCastHit way = world.sphereCast(anchor, limit, ahead / stride, stride, filter);
            if (way.hit) {
                ahead = ahead * (std::clamp(way.distance, 0.0f, stride) / stride);
            }
        }
        const auto reach = [&](const Vec3& wanted, f32 sphere, f32& drop) {
            const f32 now  = shortBy(wanted, sphere, Vec3::zero());
            const f32 soon = moving ? shortBy(wanted, sphere, ahead) : 0.0f;
            if (drop < now || snapping) {
                drop = now; // what must be, at once: the near plane is never in something
            } else if (drop < soon) {
                drop = std::min(soon, drop + std::max(m_config.viewGuardLowerSpeed, 0.0f) * dt); // on the way to where it will have to be
            } else {
                drop = std::max(std::max(now, soon), drop - std::max(m_config.viewGuardRaiseSpeed, 0.0f) * dt);
            }
            if (!(drop > 0.0f)) {
                return wanted; // in the open: where it was wanted, to the last bit
            }
            obstructed       = true;
            const Vec3 to    = wanted - anchor;
            const f32 length = to.length();
            return length > 1.0e-5f ? anchor + to * (std::max(length - drop, 0.0f) / length) : wanted;
        };
        if (blend < 1.0f) {
            eye = reach(eye, held, m_eyeDrop);
        } else {
            m_eyeDrop = 0.0f;
        }
        if (blend > 0.0f) {
            pivot = reach(pivot, std::min(std::max(radius, held), limit), m_pivotDrop);
        } else {
            m_pivotDrop = 0.0f;
        }
    } else {
        m_eyeDrop   = 0.0f;
        m_pivotDrop = 0.0f;
    }
    const f32 side   = m_config.shoulderOffset * m_shoulderBlend * blend;
    if (std::fabs(side) > 1.0e-4f) {
        // The shoulder point must not be pushed through a wall beside the character.
        const Vec3 dir         = right * (side < 0.0f ? -1.0f : 1.0f);
        const f32 length       = std::fabs(side);
        const ShapeCastHit hit = world.sphereCast(pivot, radius, dir, length, filter);
        pivot += dir * (hit.hit ? std::clamp(hit.distance - margin, 0.0f, length) : length);
        obstructed |= hit.hit;
    }
    const f32 wanted = m_distance * blend;
    f32 clear        = 1.0f; // fraction of the wanted boom that is free
    f32 firstHit     = wanted;
    if (wanted > 1.0e-4f) {
        const ShapeCastHit hit = world.sphereCast(pivot, radius, forward * -1.0f, wanted, filter);
        if (hit.hit) {
            clear      = std::clamp((hit.distance - margin) / wanted, 0.0f, 1.0f);
            firstHit   = hit.distance;
            obstructed = true;
        }
    }
    // In at once when something comes between (never look through a wall,
    // never from inside one), back out smoothly when it clears. Kept as a
    // fraction so the view blend and distance changes are not slowed by the
    // recovery. v0.6.7D: a thin thing crossing the line to a camera that is
    // itself in the open may stand there a moment (occlusionTolerance); the
    // way back out is critically damped (distanceRecoveryRate).
    if (clear < m_boom) {
        bool letStand       = false;
        const f32 tolerance = std::max(m_config.occlusionTolerance, 0.0f);
        if (tolerance > 0.0f && m_occluded < tolerance && !snapping && wanted > 1.0e-4f && dt > 0.0f) {
            const f32 now  = wanted * m_boom; // where the camera is along the line
            const f32 back = now - firstHit;  // from it back to what the pivot's cast met
            if (back > 1.0e-3f) {
                // From the camera towards the pivot: the far side of what is in
                // the way. Touching anything where it is: not in the open.
                const ShapeCastHit from = world.sphereCast(pivot - forward * now, radius + margin, forward, back, filter);
                // Its depth along the line: from its near face (the pivot's
                // sphere touched it) to its far face (the camera's touched it).
                const f32 depth = (now - from.distance - radius - margin) - (firstHit + radius);
                letStand = from.hit && !from.startPenetrating && from.distance > 1.0e-3f && depth <= std::max(m_config.thinOccluder, 0.0f);
            }
        }
        if (letStand) {
            m_occluded += dt;
        } else {
            m_boom      = clear;
            m_boomSpeed = 0.0f;
            m_occluded  = 0.0f;
        }
    } else {
        m_occluded = 0.0f;
        if (dt > 0.0f) {
            f32 gap = m_boom - clear; // at most 0: the boom is in front of where it may be
            dampToZero(gap, m_boomSpeed, m_config.distanceRecoveryRate, dt);
            m_boom = std::min(clear + gap, clear);
            if (m_boom >= clear) {
                m_boomSpeed = 0.0f;
            }
        }
    }
    const f32 boom = wanted * m_boom;

    const f32 t      = blend;
    const Vec3 base  = eye + (pivot - eye) * t;
    m_pose.position  = base - forward * boom;
    m_pose.yaw       = m_yaw;
    m_pose.pitch     = m_pitch;
    m_pose.fovY      = m_config.firstPersonFov + (m_config.thirdPersonFov - m_config.firstPersonFov) * t + m_fovKick + dodgeFov;
    m_pose.bodyYaw   = m_bodyYaw;
    m_pose.boomDistance     = boom;
    m_pose.viewBlend        = t;
    m_pose.obstructed       = obstructed;
    m_pose.characterVisible = t > 0.35f && boom > m_config.hideCharacterDistance;
    m_pose.frame            = m_frame;
    m_pose.up               = up();
    return m_pose;
}

void CharacterCamera::apply(Camera& camera) const noexcept {
    camera.setPerspective(m_pose.fovY, camera.aspectRatio(), camera.nearPlane(), camera.farPlane());
    camera.setPosition(m_pose.position);
    camera.setFrame(m_pose.frame);
    camera.setOrientation(m_pose.pitch, m_pose.yaw);
}

} // namespace agi
