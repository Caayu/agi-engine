#pragma once

#include "agi/Engine.hpp"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace agi::sandbox {

// Collision debug view (v0.5.3): draws what the physics world collides with,
// over what the renderer draws, so a collider that does not match its model
// can be seen and named. Shared by the playable sandboxes: it needs a Scene,
// a PhysicsWorld and, optionally, the character and the names of the bodies.
//
//   blue    static collider placed on its own (terrain, boundary walls)
//   green   static object with one collider
//   cyan    static object made of several colliders (compound)
//   orange  dynamic body, awake          violet  dynamic body, asleep
//   pink    kinematic body
//   white   the body under the crosshair  red    the body blocking the character
//   capsule green on the ground, amber in the air, red when crushed
// v0.6.6: capsule, hull and compound colliders are drawn as they are, and also
//   yellow  joints (the two anchors, the line between them, the axis)
//   teal    sensors (magenta while something is inside)
//   white   contact points of the last substep, each with its normal
//   amber   a path given with path() (the trajectory of a swept body)
//
// The renderer has no line path: a line is a thin stretched cube entity that
// casts no shadow, as in the Playground. They are created on demand, kept
// hidden while the view is off and cost nothing then. Colliders are listed
// through the broadphase tree, inside `range` of the viewer only.
class CollisionDebugView {
public:
    // `unitCube`: a cube of side 1 centred at the origin.
    void initialize(std::shared_ptr<Mesh> unitCube) noexcept { m_cube = std::move(unitCube); }

    // After Scene::clearEntities(): the line entities are gone.
    void reset() noexcept;

    // Names for the labels and the compound colour. Copied; call it again when
    // the scene is reloaded or a body is added. Without it, bodies are told
    // apart by type only.
    void setBodyInfos(std::span<const SceneBodyInfo> infos);

    void setEnabled(bool enabled) noexcept { m_enabled = enabled; }
    [[nodiscard]] bool enabled() const noexcept { return m_enabled; }
    void setRange(f32 metres) noexcept { m_range = metres; }

    struct Viewer {
        const CharacterController* character{nullptr}; // capsule and blocking contacts; may be null
        math::Vec3                 feetDrawn{};         // where the character is drawn this frame (interpolated)
        bool                       drawFullCapsule{true}; // false in first person: only the ring at the feet
        math::Vec3                 eye{};               // camera position
        math::Vec3                 aimOrigin{};
        math::Vec3                 aimDirection{0.0f, 0.0f, 1.0f};
        f32                        aimReach{60.0f};
        QueryFilter                aimFilter{};
    };

    // Once per frame, after the simulation. Hides every line when disabled.
    void update(Scene& scene, const PhysicsWorld& world, const Viewer& viewer, f32 dt);
    // A polyline to draw in the next update() (copied; cleared by it).
    void path(std::span<const math::Vec3> points) { m_path.assign(points.begin(), points.end()); }
    [[nodiscard]] u32 jointsDrawn() const noexcept { return m_jointsDrawn; }
    [[nodiscard]] u32 sensorsDrawn() const noexcept { return m_sensorsDrawn; }
    [[nodiscard]] u32 contactsDrawn() const noexcept { return m_contactsDrawn; }

    // What update() found; empty when there is nothing (or the view is off).
    [[nodiscard]] const std::string& aimedLabel() const noexcept { return m_aimedLabel; }
    [[nodiscard]] const std::string& blockingLabel() const noexcept { return m_blockingLabel; }
    [[nodiscard]] u32 bodiesDrawn() const noexcept { return m_bodiesDrawn; }
    [[nodiscard]] u32 linesDrawn() const noexcept { return m_lineCount; }

    // Text of one body: name, archetype, role, collider and shape.
    [[nodiscard]] std::string describe(const PhysicsWorld& world, BodyHandle body) const;

private:
    struct Info {
        std::string     name;
        std::string     archetypeId;
        SceneObjectRole role{SceneObjectRole::Static};
        u32             generation{0}; // 0: no information for this slot
        u32             colliderIndex{0};
        u32             colliderCount{1};
        bool            fittedToBounds{false};
    };
    static constexpr u32 kMaxLines = 8192;

    [[nodiscard]] const Info* infoOf(BodyHandle body) const noexcept;
    void line(Scene& scene, const math::Vec3& a, const math::Vec3& b, const math::Vec4& color, f32 thickness = 0.012f);
    void circle(Scene& scene, const math::Vec3& center, const math::Vec3& axisA, const math::Vec3& axisB, f32 radius,
                const math::Vec4& color, f32 thickness = 0.012f);
    void box(Scene& scene, const math::Vec3& center, const math::Quat& rotation, const math::Vec3& halfExtents,
             const math::Vec4& color, f32 thickness);
    void body(Scene& scene, const RigidBody& b, const math::Vec4& color, f32 thickness);
    void collider(Scene& scene, const Collider& c, const math::Vec3& position, const math::Quat& rotation,
                  const math::Vec4& color, f32 thickness);
    void extras(Scene& scene, const PhysicsWorld& world);
    void capsule(Scene& scene, const Viewer& viewer);
    void hideUnused(Scene& scene);

    std::shared_ptr<Mesh>     m_cube;
    std::vector<EntityHandle> m_lines;
    std::vector<Info>         m_infos; // by body slot index
    std::vector<BodyHandle>   m_inRange;
    math::Vec3                m_eye{};
    u32                       m_lineCount{0};
    u32                       m_linesShown{0};
    u32                       m_bodiesDrawn{0};
    f32                       m_range{45.0f};
    bool                      m_enabled{false};
    BodyHandle                m_blocking{};
    f32                       m_blockingTimer{0.0f};
    std::vector<math::Vec3>   m_path;
    std::vector<BodyHandle>   m_insideSensor;
    u32                       m_jointsDrawn{0};
    u32                       m_sensorsDrawn{0};
    u32                       m_contactsDrawn{0};
    std::string               m_aimedLabel;
    std::string               m_blockingLabel;
};

} // namespace agi::sandbox
