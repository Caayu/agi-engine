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

math::Quat CharacterCamera::bodyOrientation() const noexcept {
    const math::Quat turn = math::Quat::fromAxisAngle(Vec3::up(), m_bodyYaw);
    return m_upright ? turn : (m_frame * turn).normalized();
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
        m_frame   = math::Quat::identity();
        m_upright = true;
    }
    if (!(target.up.x == 0.0f && target.up.y == 1.0f && target.up.z == 0.0f) || !m_upright) {
        const Vec3 unit = target.up.normalized();
        if (std::isfinite(unit.x) && std::isfinite(unit.y) && std::isfinite(unit.z) && unit.lengthSquared() > 0.5f) {
            carryFrame((unit.x == 0.0f && unit.y == 1.0f && unit.z == 0.0f) ? Vec3::up() : unit);
        }
    }

    // Posture, view blend and field of view ease towards their targets.
    const f32 eyeTarget   = target.crouching ? m_config.crouchingEyeHeight : m_config.standingEyeHeight;
    const Vec3 planarVel  = target.velocity - target.up * Vec3::dot(target.velocity, target.up);
    const f32 planarSpeed = planarVel.length();
    const f32 bobTarget   = (m_config.headBob && target.grounded && planarSpeed > 0.4f) ? std::min(planarSpeed / 4.6f, 1.5f) : 0.0f;
    const f32 kickTarget  = (target.sprinting && planarSpeed > 5.0f) ? m_config.sprintFovKick : 0.0f;
    if (m_snap) {
        m_eyeHeight     = eyeTarget;
        m_blend         = thirdPerson ? 1.0f : 0.0f;
        m_boom          = 1.0f;
        m_shoulderBlend = m_shoulderSide;
        m_bobWeight     = 0.0f;
        m_fovKick       = 0.0f;
        m_bodyYaw       = m_yaw;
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

    // Body facing: with the view in first person, towards its motion in third.
    if (blend < 0.5f) {
        m_bodyYaw = m_yaw;
    } else if (planarSpeed > 0.3f) {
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
    const Vec3 eye     = target.feetPosition + target.up * (m_eyeHeight + std::sin(2.0f * m_bobPhase) * m_config.headBobVertical * bobScale) +
                         right * (std::sin(m_bobPhase) * m_config.headBobLateral * bobScale);

    // Third-person rig, scaled by the blend so the path between the views is
    // continuous: pivot above the head, shoulder offset, then the boom.
    Vec3 pivot       = target.feetPosition + target.up * (m_eyeHeight + m_config.pivotAboveEyes * blend);
    bool obstructed  = false;
    const f32 radius = std::max(m_config.collisionRadius, 0.01f);
    const f32 margin = std::max(m_config.collisionMargin, 0.0f);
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
    if (wanted > 1.0e-4f) {
        const ShapeCastHit hit = world.sphereCast(pivot, radius, forward * -1.0f, wanted, filter);
        if (hit.hit) {
            clear      = std::clamp((hit.distance - margin) / wanted, 0.0f, 1.0f);
            obstructed = true;
        }
    }
    // In at once when something comes between (never look through a wall),
    // back out smoothly when it clears. Kept as a fraction so the view blend
    // and distance changes are not slowed by the recovery.
    if (clear < m_boom) {
        m_boom = clear;
    } else {
        m_boom += (clear - m_boom) * approach(m_config.distanceRecoveryRate, dt);
    }
    const f32 boom = wanted * m_boom;

    const f32 t      = blend;
    const Vec3 base  = eye + (pivot - eye) * t;
    m_pose.position  = base - forward * boom;
    m_pose.yaw       = m_yaw;
    m_pose.pitch     = m_pitch;
    m_pose.fovY      = m_config.firstPersonFov + (m_config.thirdPersonFov - m_config.firstPersonFov) * t + m_fovKick;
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
