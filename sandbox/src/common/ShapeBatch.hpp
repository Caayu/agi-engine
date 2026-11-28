#pragma once

#include "agi/Engine.hpp"

#include <memory>
#include <vector>

namespace agi::sandbox {

// Temporary shapes for gameplay feedback (v0.6): lines, rings, wire boxes and
// solid boxes drawn with the renderer as it is. The renderer has no line or
// immediate-mode path, so each shape is a stretched cube entity that casts no
// shadow, taken from a pool that is reused every frame: begin(), draw, end()
// (which hides what the frame did not use). Nothing is allocated once the pool
// has grown to the busiest frame.
//
// It is not a debug-only tool and not an effects system: enough to show where
// a spell is and what it is doing until the engine has real VFX.
class ShapeBatch {
public:
    // `unitCube`: a cube of side 1 centred at the origin.
    void initialize(std::shared_ptr<Mesh> unitCube) noexcept { m_cube = std::move(unitCube); }
    // After Scene::clearEntities(): the pooled entities are gone.
    void reset() noexcept;

    // `eye`: lines grow slightly thicker with distance from it, to stay visible.
    void begin(const math::Vec3& eye) noexcept;
    void end(Scene& scene);

    void line(Scene& scene, const math::Vec3& a, const math::Vec3& b, const math::Vec4& color, f32 thickness = 0.02f);
    // A ring in the plane of two unit axes.
    void circle(Scene& scene, const math::Vec3& center, const math::Vec3& axisA, const math::Vec3& axisB, f32 radius,
                const math::Vec4& color, f32 thickness = 0.02f, u32 segments = 24);
    // Three rings: a sphere outline that reads from any side.
    void sphere(Scene& scene, const math::Vec3& center, f32 radius, const math::Vec4& color, f32 thickness = 0.02f, u32 segments = 24);
    void wireBox(Scene& scene, const math::Vec3& center, const math::Quat& rotation, const math::Vec3& halfExtents,
                 const math::Vec4& color, f32 thickness = 0.02f);
    void solidBox(Scene& scene, const math::Vec3& center, const math::Quat& rotation, const math::Vec3& halfExtents,
                  const math::Vec4& color, f32 specular = 0.0f);
    // A line with a head at `to`.
    void arrow(Scene& scene, const math::Vec3& from, const math::Vec3& to, const math::Vec4& color, f32 thickness = 0.03f);

    [[nodiscard]] u32 used() const noexcept { return m_count; }

    static constexpr u32 kMaxShapes = 4096;

private:
    [[nodiscard]] Entity* acquire(Scene& scene);

    std::shared_ptr<Mesh>     m_cube;
    std::vector<EntityHandle> m_pool;
    math::Vec3                m_eye{};
    u32                       m_count{0};
    u32                       m_shown{0};
};

// Rotation that takes +Z to `direction` (unit).
[[nodiscard]] math::Quat rotationFromZ(const math::Vec3& direction) noexcept;

} // namespace agi::sandbox
