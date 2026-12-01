#include "agi/scene/Camera.hpp"
#include <cmath>

namespace agi {

void Camera::setPerspective(f32 fovYRadians, f32 aspectRatio, f32 nearPlane, f32 farPlane) noexcept {
    m_fovY        = fovYRadians;
    m_aspectRatio = (aspectRatio > 1.0e-4f) ? aspectRatio : (16.0f / 9.0f);
    m_nearPlane   = nearPlane;
    m_farPlane    = farPlane;
}

void Camera::setAspectRatio(f32 aspectRatio) noexcept {
    if (aspectRatio > 1.0e-4f) {
        m_aspectRatio = aspectRatio;
    }
}

void Camera::setOrientation(f32 pitchRad, f32 yawRad) noexcept {
    constexpr f32 kMaxPitch = math::radians(89.0f);
    m_pitch = math::clamp(pitchRad, -kMaxPitch, kMaxPitch);
    m_yaw   = yawRad;
}

void Camera::setFrame(const math::Quat& frame) noexcept {
    m_worldFrame = frame.x == 0.0f && frame.y == 0.0f && frame.z == 0.0f && frame.w == 1.0f;
    m_frame      = m_worldFrame ? math::Quat::identity() : frame.normalized();
}

math::Vec3 Camera::referenceUp() const noexcept {
    return m_worldFrame ? math::Vec3::up() : m_frame.rotate(math::Vec3::up());
}

void Camera::lookAt(const math::Vec3& target) noexcept {
    math::Vec3 dir = (target - m_position).normalized();
    if (dir.lengthSquared() < 1.0e-6f) {
        return;
    }
    if (!m_worldFrame) {
        dir = m_frame.conjugate().rotate(dir); // pitch and yaw are angles of the frame
    }
    // forward = (sin(yaw)*cos(pitch), -sin(pitch), cos(yaw)*cos(pitch))
    m_pitch = std::asin(math::clamp(-dir.y, -1.0f, 1.0f));
    m_yaw   = std::atan2(dir.x, dir.z);
    setOrientation(m_pitch, m_yaw);
}

math::Vec3 Camera::forward() const noexcept {
    const f32 cosPitch = std::cos(m_pitch);
    const math::Vec3 local = math::Vec3{
        std::sin(m_yaw) * cosPitch,
        -std::sin(m_pitch),
        std::cos(m_yaw) * cosPitch
    }.normalized();
    return m_worldFrame ? local : m_frame.rotate(local).normalized();
}

math::Vec3 Camera::right() const noexcept {
    return math::Vec3::cross(referenceUp(), forward()).normalized();
}

math::Vec3 Camera::up() const noexcept {
    return math::Vec3::cross(forward(), right()).normalized();
}

math::Mat4 Camera::viewMatrix() const noexcept {
    return math::Mat4::lookAtLH(m_position, m_position + forward(), referenceUp());
}

math::Mat4 Camera::projectionMatrix() const noexcept {
    return math::Mat4::perspectiveFovLH(m_fovY, m_aspectRatio, m_nearPlane, m_farPlane);
}

math::Mat4 Camera::viewProjectionMatrix() const noexcept {
    return projectionMatrix() * viewMatrix();
}

} // namespace agi
