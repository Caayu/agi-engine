#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"

namespace agi {

struct Transform {
    math::Vec3 position{0.0f, 0.0f, 0.0f};
    math::Quat rotation{math::Quat::identity()};
    math::Vec3 scale{1.0f, 1.0f, 1.0f};

    [[nodiscard]] math::Mat4 worldMatrix() const noexcept;
    [[nodiscard]] math::Mat4 normalMatrix() const noexcept;

    [[nodiscard]] math::Vec3 forward() const noexcept { return rotation.rotate(math::Vec3::forward()); }
    [[nodiscard]] math::Vec3 right() const noexcept   { return rotation.rotate(math::Vec3::right()); }
    [[nodiscard]] math::Vec3 up() const noexcept      { return rotation.rotate(math::Vec3::up()); }

    void translate(const math::Vec3& delta) noexcept { position += delta; }

    void rotateAroundAxis(const math::Vec3& axis, f32 angleRad) noexcept {
        rotation = (math::Quat::fromAxisAngle(axis, angleRad) * rotation).normalized();
    }
};

} // namespace agi
