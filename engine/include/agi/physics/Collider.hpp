#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat3.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include <cmath>

namespace agi {

struct AABB {
    math::Vec3 min{0.0f, 0.0f, 0.0f};
    math::Vec3 max{0.0f, 0.0f, 0.0f};

    [[nodiscard]] constexpr bool overlaps(const AABB& other) const noexcept {
        return (min.x <= other.max.x && max.x >= other.min.x) &&
               (min.y <= other.max.y && max.y >= other.min.y) &&
               (min.z <= other.max.z && max.z >= other.min.z);
    }

    [[nodiscard]] constexpr AABB expanded(f32 margin) const noexcept {
        const math::Vec3 m{margin, margin, margin};
        return {min - m, max + m};
    }
};

enum class ColliderType : u8 {
    Box    = 0,
    Sphere = 1
};

struct Collider {
    ColliderType type{ColliderType::Box};
    math::Vec3   halfExtents{0.5f, 0.5f, 0.5f}; // Used for Box (OBB)
    f32          radius{0.5f};                  // Used for Sphere

    [[nodiscard]] static constexpr Collider makeBox(const math::Vec3& halfExt) noexcept {
        Collider c{};
        c.type        = ColliderType::Box;
        c.halfExtents = halfExt;
        return c;
    }

    [[nodiscard]] static constexpr Collider makeSphere(f32 r) noexcept {
        Collider c{};
        c.type   = ColliderType::Sphere;
        c.radius = r;
        return c;
    }

    [[nodiscard]] f32 computeVolume() const noexcept {
        if (type == ColliderType::Sphere) {
            return (4.0f / 3.0f) * math::kPi * radius * radius * radius;
        }
        return 8.0f * halfExtents.x * halfExtents.y * halfExtents.z;
    }

    [[nodiscard]] f32 minCharacteristicRadius() const noexcept {
        if (type == ColliderType::Sphere) {
            return radius;
        }
        return std::min({halfExtents.x, halfExtents.y, halfExtents.z});
    }

    [[nodiscard]] AABB computeWorldAABB(const math::Vec3& pos, const math::Quat& rot) const noexcept {
        if (type == ColliderType::Sphere) {
            const math::Vec3 rVec{radius, radius, radius};
            return {pos - rVec, pos + rVec};
        }

        const math::Mat3 rotMat = math::Mat3::fromQuat(rot);
        math::Vec3 worldHalf{};
        worldHalf.x = std::fabs(rotMat.m[0][0]) * halfExtents.x +
                      std::fabs(rotMat.m[0][1]) * halfExtents.y +
                      std::fabs(rotMat.m[0][2]) * halfExtents.z;
        worldHalf.y = std::fabs(rotMat.m[1][0]) * halfExtents.x +
                      std::fabs(rotMat.m[1][1]) * halfExtents.y +
                      std::fabs(rotMat.m[1][2]) * halfExtents.z;
        worldHalf.z = std::fabs(rotMat.m[2][0]) * halfExtents.x +
                      std::fabs(rotMat.m[2][1]) * halfExtents.y +
                      std::fabs(rotMat.m[2][2]) * halfExtents.z;
        return {pos - worldHalf, pos + worldHalf};
    }
};

} // namespace agi
