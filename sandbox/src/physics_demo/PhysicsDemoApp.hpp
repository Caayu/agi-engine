#pragma once

#include "DemoOverlay.hpp"
#include "agi/Engine.hpp"
#include <chrono>
#include <vector>

namespace agi::physics_demo {

struct DemoOptions {
    u32  cells{8};            // world is cells x cells terrain tiles of 40 m
    u32  propsPerCell{110};   // static props in an ordinary cell (villages get 4x)
    u32  dynamicBodies{800};  // crates and balls dropped at start
    u32  stressBatch{1000};   // bodies per N press
    bool bruteForce{false};   // start with the O(N^2) reference broadphase
    bool vsync{true};
    u32  headlessSteps{0};   // > 0: run this many fixed steps without rendering, print timings, exit
};

// Executable physics demonstration for v0.4: an open-world-like scene of
// terrain cells and props, dynamic bodies that fall and sleep, kinematic
// platforms, a view of the broadphase trees, and interactive raycasts,
// region queries and capsule casts. See docs/V0_4_SCALABLE_PHYSICS.md.
class PhysicsDemoApp final : public Application {
public:
    explicit PhysicsDemoApp(const DemoOptions& options);
    ~PhysicsDemoApp() override = default;

protected:
    bool onInit() override;
    void onUpdate(f32 dt) override;
    void onRender() override;
    void onResize(u32 width, u32 height) override;
    void onShutdown() override;

private:
    enum class Probe : u8 { None, Sphere, Box, Capsule };

    struct DemoBody {
        BodyHandle   body{};
        EntityHandle entity{};
        math::Vec4   color{1.0f, 1.0f, 1.0f, 1.0f};
        bool         spawned{false};
    };
    struct Platform {
        BodyHandle body{};
        f32        phase{0.0f};
        f32        amplitude{6.0f};
    };

    void buildWorld();
    BodyHandle addBody(BodyType type, const Collider& collider, const math::Vec3& pos, const math::Quat& rot,
                       const math::Vec4& color, bool castsShadow, bool spawned);
    void spawnBatch(u32 count, const math::Vec3& center);
    void removeSpawned();

    void updateCamera(f32 dt);
    [[nodiscard]] math::Vec3 cursorRayDirection();
    void updateQueries();
    void applyBlast();
    void recolorBodies();
    void drawBroadphaseTree();
    void drawProbe();
    void updateOverlay(f32 dt);

    // Debug lines: a pool of thin, unlit-looking boxes (the renderer has no line path).
    void linesBegin() noexcept { m_lineCount = 0; }
    void line(const math::Vec3& a, const math::Vec3& b, const math::Vec4& color, f32 thickness = -1.0f);
    void wireBox(const AABB& box, const math::Vec4& color);
    void wireOrientedBox(const math::Vec3& c, const math::Vec3& he, const math::Quat& q, const math::Vec4& color);
    void wireSphere(const math::Vec3& c, f32 r, const math::Vec4& color);
    void linesEnd();

    DemoOptions  m_options;
    Scene        m_scene{};
    PhysicsWorld m_physics{};
    DemoOverlay  m_overlay{};

    std::shared_ptr<Mesh> m_cubeMesh;
    std::shared_ptr<Mesh> m_sphereMesh;

    std::vector<DemoBody>     m_bodies;
    std::vector<Platform>     m_platforms;
    std::vector<EntityHandle> m_lines;
    usize                     m_lineCount{0};
    usize                     m_linesShown{0};
    u64                       m_rng{0x9E3779B97F4A7C15ULL};

    // Camera (free fly)
    math::Vec3 m_camPos{0.0f, 40.0f, -60.0f};
    f32        m_camYaw{0.0f};
    f32        m_camPitch{math::radians(32.0f)};
    f32        m_camSpeed{18.0f};

    // Interaction state
    bool       m_paused{false};
    Probe      m_probe{Probe::Sphere};
    f32        m_probeRadius{6.0f};
    bool       m_cursorHit{false};
    math::Vec3 m_cursorPoint{};
    RaycastHit m_clickHit{};
    math::Vec3 m_clickOrigin{};
    math::Vec3 m_clickDir{};
    bool       m_hasClick{false};
    std::vector<BodyHandle> m_probeResults;
    ShapeCastHit m_castHit{};
    Capsule      m_castStart{};
    math::Vec3   m_castDir{};
    u32        m_treeView{1};    // 0 off, 1 movable tree, 2 static tree
    i32        m_treeDepth{4};   // > tree height shows leaves
    u32        m_treeBoxesDrawn{0};

    // Metrics
    f64  m_stepUs{0.0};
    f64  m_rayUs{0.0};
    f64  m_probeUs{0.0};
    f64  m_frameUsAccum{0.0};
    f64  m_stepUsAccum{0.0};
    u32  m_framesAccum{0};
    u32  m_stepsThisFrame{0};
    f32  m_overlayTimer{0.0f};
    f32  m_time{0.0f};
    std::string m_status;
};

} // namespace agi::physics_demo
