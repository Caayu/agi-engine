#pragma once

#include "agi/Engine.hpp"
#include <deque>

namespace agi::sandbox {

class CubeSandboxApp final : public Application {
public:
    CubeSandboxApp();
    ~CubeSandboxApp() override = default;

protected:
    bool onInit() override;
    void onUpdate(f32 dt) override;
    void onRender() override;
    void onResize(u32 width, u32 height) override;

private:
    struct SpawnedProp {
        EntityHandle entityId{};
        BodyHandle   bodyId{};
    };

    void buildArenaScene();
    void spawnShowcaseDropRow();
    void firePhysicsProjectile(ColliderType shapeType, f32 launchSpeed);
    void applyMaterialPresetToPlayer(PhysicsMaterialPreset preset);
    [[nodiscard]] Material makeVisualMaterial(PhysicsMaterialPreset preset) const;

    void updatePlayerControls(f32 dt);
    void updateCamera(f32 dt);
    void updateLighting(f32 dt);

    Scene        m_scene{};
    PhysicsWorld m_physics{};

    // Shared GPU meshes & procedural textures
    std::shared_ptr<Mesh>      m_cubeMesh;
    std::shared_ptr<Mesh>      m_sphereMesh;
    std::shared_ptr<Mesh>      m_floorMesh;
    std::shared_ptr<Texture2D> m_floorTexture;
    std::shared_ptr<Texture2D> m_patternTexture;
    std::shared_ptr<Texture2D> m_woodTexture;

    // Key scene & physics handles
    EntityHandle          m_playerEntityId{};
    BodyHandle            m_playerBodyId{};
    EntityHandle          m_pointLightMarkerId{};
    PhysicsMaterialPreset m_activePreset{PhysicsMaterialPreset::Rubber};

    std::deque<SpawnedProp> m_spawnedProjectiles;

    // Orbit camera state
    f32        m_camYaw{math::radians(-25.0f)};
    f32        m_camPitch{math::radians(25.0f)};
    f32        m_camDistance{9.5f};
    math::Vec3 m_camFocus{0.0f, 0.8f, 0.0f};

    // Lighting animation state
    f32  m_sunAzimuth{math::radians(135.0f)};
    f32  m_sunElevation{math::radians(52.0f)};
    f32  m_pointLightAngle{0.0f};
    bool m_animatePointLight{true};
    f32  m_titleUpdateTimer{0.0f};
};

} // namespace agi::sandbox
