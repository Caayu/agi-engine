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

    // World = T * R * S (column vectors, row-major storage, HLSL mul(M, v)).
    // Built directly from the components (ADR 0005); equal to the generic
    // product for finite inputs except for the sign of zero.
    [[nodiscard]] math::Mat4 worldMatrix() const noexcept;
    // inverse(world)^T, identity when |sx*sy*sz| < 1e-8 (same contract as
    // Mat4::inverse). Built directly as R * S^-1 plus its translation row.
    [[nodiscard]] math::Mat4 normalMatrix() const noexcept;
    // Both matrices sharing one quaternion-to-rotation evaluation.
    void worldAndNormalMatrices(math::Mat4& outWorld, math::Mat4& outNormal) const noexcept;

    // v0.2 generic formulation (4x4 products + cofactor inverse), kept as the
    // equivalence oracle for tests and benchmarks. Not for runtime use.
    [[nodiscard]] math::Mat4 referenceWorldMatrix() const noexcept;
    [[nodiscard]] math::Mat4 referenceNormalMatrix() const noexcept;

    [[nodiscard]] math::Vec3 forward() const noexcept { return rotation.rotate(math::Vec3::forward()); }
    [[nodiscard]] math::Vec3 right() const noexcept   { return rotation.rotate(math::Vec3::right()); }
    [[nodiscard]] math::Vec3 up() const noexcept      { return rotation.rotate(math::Vec3::up()); }

    void translate(const math::Vec3& delta) noexcept { position += delta; }

    void rotateAroundAxis(const math::Vec3& axis, f32 angleRad) noexcept {
        rotation = (math::Quat::fromAxisAngle(axis, angleRad) * rotation).normalized();
    }
};

} // namespace agi
