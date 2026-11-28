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
    return {std::sin(m_yaw), 0.0f, std::cos(m_yaw)};
}

Vec3 CharacterCamera::moveRight() const noexcept {
    return {std::cos(m_yaw), 0.0f, -std::sin(m_yaw)};
}

Vec3 CharacterCamera::lookDirection() const noexcept {
    const f32 c = std::cos(m_pitch);
    return {std::sin(m_yaw) * c, -std::sin(m_pitch), std::cos(m_yaw) * c};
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
        const f32 wanted = std::atan2(planarVel.x, planarVel.z);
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
    return m_pose;
}

void CharacterCamera::apply(Camera& camera) const noexcept {
    camera.setPerspective(m_pose.fovY, camera.aspectRatio(), camera.nearPlane(), camera.farPlane());
    camera.setPosition(m_pose.position);
    camera.setOrientation(m_pose.pitch, m_pose.yaw);
}

} // namespace agi
