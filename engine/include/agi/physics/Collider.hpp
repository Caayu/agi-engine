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

// What a collider is (v0.6.6: Capsule, Hull and Compound; until v0.6.5 only
// the first two). Which pairs, queries and features each one supports is the
// table in docs/V0_6_6_PHYSICS_ADVANCED.md, section 6.6D.
enum class ColliderType : u8 {
    Box      = 0, // oriented box
    Sphere   = 1,
    Capsule  = 2, // a segment along the local Y axis swept by a sphere
    Hull     = 3, // convex polyhedron, a shape of CollisionShapes (CollisionShapes.hpp)
    Compound = 4  // several convex children in fixed places, a shape of CollisionShapes
};

struct Collider;

namespace detail {
// Hull and Compound colliders refer to a shape of the registry; what they are
// is answered there (CollisionShapes.cpp). A collider whose shape was
// destroyed answers like an empty one: no volume, bounds of one point.
[[nodiscard]] f32  shapeVolume(const Collider& collider) noexcept;
[[nodiscard]] f32  shapeInnerRadius(const Collider& collider) noexcept;
[[nodiscard]] AABB shapeWorldAABB(const Collider& collider, const math::Vec3& pos, const math::Quat& rot) noexcept;
} // namespace detail

struct Collider {
    ColliderType type{ColliderType::Box};
    // Hull, Compound: which shape of the registry (index and the low bits of
    // its generation; these three bytes were padding until v0.6.5, so the
    // collider and the body are the size they were). Made by
    // CollisionShapes::collider(); do not fill by hand.
    u8           shapeGeneration{0};
    u16          shape{0};
    // Box: half extents. Capsule, Hull, Compound: half extents of the local
    // bounding box, so code that only knows boxes sees one that contains the
    // collider (a capsule: {radius, halfHeight + radius, radius}).
    math::Vec3   halfExtents{0.5f, 0.5f, 0.5f};
    // Sphere, Capsule: radius. Hull, Compound: radius of the bounding sphere
    // about the centre of mass.
    f32          radius{0.5f};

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

    // Capsule along the local Y axis: a segment of half length `halfHeight`
    // swept by a sphere of radius `r` (total height 2 * (halfHeight + r)).
    [[nodiscard]] static constexpr Collider makeCapsule(f32 r, f32 halfHeight) noexcept {
        Collider c{};
        c.type        = ColliderType::Capsule;
        c.halfExtents = {r, halfHeight + r, r};
        c.radius      = r;
        return c;
    }

    // Capsule: half length of the segment.
    [[nodiscard]] constexpr f32 capsuleHalfHeight() const noexcept {
        const f32 h = halfExtents.y - radius;
        return h > 0.0f ? h : 0.0f;
    }

    [[nodiscard]] constexpr bool usesShape() const noexcept {
        return type == ColliderType::Hull || type == ColliderType::Compound;
    }
    // A single convex volume: everything but a Compound.
    [[nodiscard]] constexpr bool isConvex() const noexcept { return type != ColliderType::Compound; }

    [[nodiscard]] f32 computeVolume() const noexcept {
        if (type == ColliderType::Sphere) {
            return (4.0f / 3.0f) * math::kPi * radius * radius * radius;
        }
        if (type != ColliderType::Box) {
            if (type == ColliderType::Capsule) {
                return math::kPi * radius * radius * (2.0f * capsuleHalfHeight() + (4.0f / 3.0f) * radius);
            }
            return detail::shapeVolume(*this);
        }
        return 8.0f * halfExtents.x * halfExtents.y * halfExtents.z;
    }

    // Radius of the largest sphere about the centre that fits inside: what a
    // discrete step must stay well under to not pass through thin things.
    [[nodiscard]] f32 minCharacteristicRadius() const noexcept {
        if (type == ColliderType::Sphere) {
            return radius;
        }
        if (type != ColliderType::Box) {
            return type == ColliderType::Capsule ? radius : detail::shapeInnerRadius(*this);
        }
        return std::min({halfExtents.x, halfExtents.y, halfExtents.z});
    }

    [[nodiscard]] AABB computeWorldAABB(const math::Vec3& pos, const math::Quat& rot) const noexcept {
        if (type == ColliderType::Sphere) {
            const math::Vec3 rVec{radius, radius, radius};
            return {pos - rVec, pos + rVec};
        }
        if (type != ColliderType::Box) {
            if (type == ColliderType::Capsule) {
                const math::Vec3 axis = rot.rotate({0.0f, capsuleHalfHeight(), 0.0f});
                const math::Vec3 half{std::fabs(axis.x) + radius, std::fabs(axis.y) + radius, std::fabs(axis.z) + radius};
                return {pos - half, pos + half};
            }
            return detail::shapeWorldAABB(*this, pos, rot);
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
static_assert(sizeof(Collider) == 20u, "the shape reference lives in what was padding: the collider must not grow");

} // namespace agi
