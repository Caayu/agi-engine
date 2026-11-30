#pragma once

#include "agi/assets/SceneManifest.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace agi {
struct GltfModelData;
}

namespace agi::village {

// What a scene draws, on the CPU (v0.6.7C-R1): the triangles of the models of
// its objects, in the world, behind a tree of boxes. It exists to measure, not
// to play: the physics collides with colliders, and this says how far those
// are from what the player sees (docs/V0_6_7C_R1_WORLD_COLLISION.md).
//
// Nothing here is used by the game's rules, and nothing of it is built unless
// a test or a diagnostic of the executable asks for it.
struct VisualHit {
    bool       hit{false};
    f32        distance{0.0f};
    math::Vec3 point{};
    math::Vec3 normal{0.0f, 1.0f, 0.0f}; // of the triangle, towards the ray's origin
    u32        object{0};                // index for objectName()
};

struct VisualNearest {
    bool       found{false};
    f32        distance{0.0f};   // 0 when the segment crosses a triangle
    math::Vec3 point{};          // on the triangle
    u32        object{0};
};

class VisualWorld {
public:
    // Which objects of a manifest are taken.
    struct Selection {
        bool statics{true};
        bool decor{true};
        // An archetype id to leave out (the far mountains), or empty.
        std::vector<std::string> skipArchetypes{};
        // Only this object (by name), or empty for all.
        std::string onlyObject{};
    };

    void clear();
    // Adds the triangles of one model at one transform, under one name.
    bool addModel(const std::filesystem::path& modelFile, std::string_view name, const math::Vec3& position, const math::Quat& rotation,
                  const math::Vec3& scale, std::string* error = nullptr);
    // Adds the objects of a manifest (models are read once per archetype).
    bool addManifest(const SceneManifest& manifest, const Selection& selection, std::string* error = nullptr);
    // Builds the tree. Call once after the last add.
    void finish();

    [[nodiscard]] usize triangleCount() const noexcept { return m_triangles.size(); }
    [[nodiscard]] usize objectCount() const noexcept { return m_names.size(); }
    [[nodiscard]] std::string_view objectName(u32 object) const noexcept;
    [[nodiscard]] const AABB& bounds() const noexcept { return m_bounds; }

    // The first triangle a ray meets, from either side.
    [[nodiscard]] VisualHit raycast(const math::Vec3& origin, const math::Vec3& direction, f32 maxDistance) const noexcept;
    // The triangle nearest a segment, among those within `reach` of it.
    [[nodiscard]] VisualNearest nearest(const math::Vec3& a, const math::Vec3& b, f32 reach) const noexcept;

private:
    struct Triangle {
        math::Vec3 a{}, b{}, c{};
        u32        object{0};
    };
    struct Node {
        AABB bounds{};
        u32  left{0};   // inner: children left and left + 1; leaf: first triangle
        u32  count{0};  // 0: inner
    };
    void append(const GltfModelData& data, u32 object, const math::Vec3& position, const math::Quat& rotation, const math::Vec3& scale);
    void split(u32 node, u32 first, u32 count, u32 depth);

    std::vector<Triangle>    m_triangles;
    std::vector<Node>        m_nodes;
    std::vector<std::string> m_names;
    AABB                     m_bounds{};
};

// Distance from a segment to a triangle (0 when they cross), and the point of
// the triangle that is nearest.
[[nodiscard]] f32 segmentTriangleDistance(const math::Vec3& p, const math::Vec3& q, const math::Vec3& a, const math::Vec3& b,
                                          const math::Vec3& c, math::Vec3* onTriangle = nullptr) noexcept;

} // namespace agi::village
