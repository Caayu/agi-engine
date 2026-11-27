#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Vec3.hpp"

namespace agi {

class Camera {
public:
    Camera() = default;

    void setPerspective(f32 fovYRadians, f32 aspectRatio, f32 nearPlane, f32 farPlane) noexcept;
    void setAspectRatio(f32 aspectRatio) noexcept;

    void setPosition(const math::Vec3& pos) noexcept { m_position = pos; }
    void setOrientation(f32 pitchRad, f32 yawRad) noexcept;
    void lookAt(const math::Vec3& target) noexcept;

    [[nodiscard]] const math::Vec3& position() const noexcept { return m_position; }
    [[nodiscard]] f32 pitch() const noexcept { return m_pitch; }
    [[nodiscard]] f32 yaw() const noexcept { return m_yaw; }
    [[nodiscard]] f32 fovY() const noexcept { return m_fovY; }
    [[nodiscard]] f32 aspectRatio() const noexcept { return m_aspectRatio; }
    [[nodiscard]] f32 nearPlane() const noexcept { return m_nearPlane; }
    [[nodiscard]] f32 farPlane() const noexcept { return m_farPlane; }

    [[nodiscard]] math::Vec3 forward() const noexcept;
    [[nodiscard]] math::Vec3 right() const noexcept;
    [[nodiscard]] math::Vec3 up() const noexcept;

    [[nodiscard]] math::Mat4 viewMatrix() const noexcept;
    [[nodiscard]] math::Mat4 projectionMatrix() const noexcept;
    [[nodiscard]] math::Mat4 viewProjectionMatrix() const noexcept;

private:
    math::Vec3 m_position{0.0f, 3.0f, -6.5f};
    f32        m_pitch{math::radians(22.0f)}; // Positive pitch looks downward when forward uses -sin(pitch) or explicit convention
    f32        m_yaw{0.0f};
    f32        m_fovY{math::radians(60.0f)};
    f32        m_aspectRatio{16.0f / 9.0f};
    f32        m_nearPlane{0.1f};
    f32        m_farPlane{200.0f};
};

} // namespace agi
