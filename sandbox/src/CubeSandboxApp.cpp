#include "CubeSandboxApp.hpp"
#include <cmath>
#include <format>

namespace agi::sandbox {

namespace {
constexpr usize kMaxProjectiles = 48;
constexpr f32   kTargetSpeed    = 7.5f;
constexpr f32   kSprintMult     = 1.65f;
constexpr f32   kJumpSpeed      = 6.8f;
} // namespace

CubeSandboxApp::CubeSandboxApp()
    : Application(ApplicationConfig{
          .title     = "AGI (Advanced Graphics & Interaction) - Física 3D, Colisões & Materiais",
          .width     = 1280,
          .height    = 720,
          .vsync     = true,
          .resizable = true
      }) {}

bool CubeSandboxApp::onInit() {
    m_floorTexture = Texture2D::createCheckerboard(
        device(),
        512,
        8,
        math::Vec4{0.76f, 0.79f, 0.84f, 1.0f},
        math::Vec4{0.45f, 0.48f, 0.54f, 1.0f},
        true
    );

    m_patternTexture = Texture2D::createCheckerboard(
        device(),
        256,
        2,
        math::Vec4{1.0f, 1.0f, 1.0f, 1.0f},
        math::Vec4{0.86f, 0.88f, 0.92f, 1.0f},
        true
    );

    m_woodTexture = Texture2D::createCheckerboard(
        device(),
        256,
        4,
        math::Vec4{0.96f, 0.86f, 0.72f, 1.0f},
        math::Vec4{0.82f, 0.68f, 0.50f, 1.0f},
        true
    );

    m_cubeMesh   = Primitives::createCube(device(), 1.0f);
    m_sphereMesh = Primitives::createSphere(device(), 0.5f, 28, 18);
    m_floorMesh  = Primitives::createPlane(device(), 40.0f, 40.0f, 40, 10.0f);

    if (!m_cubeMesh || !m_sphereMesh || !m_floorMesh) {
        AGI_LOG_ERROR("Failed to create GPU primitive meshes.");
        return false;
    }

    m_scene.camera().setPerspective(math::radians(60.0f), window().aspectRatio(), 0.1f, 160.0f);

    EnvironmentSettings& env = m_scene.environment();
    env.skyColor             = {0.24f, 0.36f, 0.56f};
    env.groundColor          = {0.12f, 0.11f, 0.10f};
    env.ambientIntensity     = 0.42f;
    env.fogColor             = {0.14f, 0.20f, 0.32f};
    env.fogStart             = 24.0f;
    env.fogEnd               = 68.0f;

    DirectionalLight& sun = m_scene.directionalLight();
    sun.color             = {1.0f, 0.96f, 0.88f};
    sun.intensity         = 1.35f;
    sun.castsShadows      = true;
    sun.shadowOrthoSize   = 28.0f;
    sun.shadowDistance    = 36.0f;

    PointLight& pt = m_scene.pointLight();
    pt.color       = {0.30f, 0.78f, 1.0f};
    pt.intensity   = 3.0f;
    pt.range       = 13.0f;
    pt.enabled     = true;

    buildArenaScene();

    AGI_LOG_INFO("=== {} ({}) v{} ===", kEngineAcronym, kEngineFullName, kEngineVersion);
    AGI_LOG_INFO("  [1..5] Material : 1=Borracha | 2=Metal | 3=Madeira | 4=Gelo | 5=Concreto");
    AGI_LOG_INFO("  W / A / S / D   : Mover o cubo com fisica real (+ Left Shift para correr)");
    AGI_LOG_INFO("  Espaco          : Pular (em cima do chao, rampa ou caixas)");
    AGI_LOG_INFO("  Q / E           : Aplicar torque de giro no cubo");
    AGI_LOG_INFO("  Clique Esquerdo : Disparar esfera fisica do material atual (V=Esfera, C=Cubo)");
    AGI_LOG_INFO("  T               : Soltar linha comparativa (Borracha, Metal, Madeira, Gelo)");
    AGI_LOG_INFO("  Botao Direito   : Orbitar camera | Scroll : Zoom | Setas : Sol | G : Sombras");
    AGI_LOG_INFO("  Home/Backspace  : Reconstruir arena completa | Esc : Sair");

    return true;
}

Material CubeSandboxApp::makeVisualMaterial(PhysicsMaterialPreset preset) const {
    Material mat{};
    switch (preset) {
        case PhysicsMaterialPreset::Rubber:
            mat.albedoTexture    = m_patternTexture;
            mat.baseColor        = {0.95f, 0.30f, 0.20f, 1.0f}; // Matte elastomer red-coral
            mat.specularStrength = 0.20f;
            mat.shininess        = 18.0f;
            break;

        case PhysicsMaterialPreset::Metal:
            mat.albedoTexture    = m_patternTexture;
            mat.baseColor        = {0.72f, 0.77f, 0.85f, 1.0f}; // Brushed steel
            mat.specularStrength = 0.95f;
            mat.shininess        = 160.0f;
            break;

        case PhysicsMaterialPreset::Wood:
            mat.albedoTexture    = m_woodTexture;
            mat.baseColor        = {0.82f, 0.56f, 0.30f, 1.0f}; // Warm oak crate
            mat.specularStrength = 0.22f;
            mat.shininess        = 24.0f;
            break;

        case PhysicsMaterialPreset::Ice:
            mat.albedoTexture    = m_patternTexture;
            mat.baseColor        = {0.66f, 0.92f, 1.00f, 1.0f}; // Glossy glacial ice
            mat.specularStrength = 0.92f;
            mat.shininess        = 196.0f;
            break;

        case PhysicsMaterialPreset::Stone:
            mat.albedoTexture    = m_floorTexture;
            mat.baseColor        = {0.58f, 0.60f, 0.64f, 1.0f}; // Heavy slate concrete
            mat.specularStrength = 0.16f;
            mat.shininess        = 16.0f;
            break;
    }
    return mat;
}

void CubeSandboxApp::buildArenaScene() {
    m_scene = Scene{};
    m_scene.camera().setPerspective(math::radians(60.0f), window().aspectRatio(), 0.1f, 160.0f);

    EnvironmentSettings& env = m_scene.environment();
    env.skyColor             = {0.24f, 0.36f, 0.56f};
    env.groundColor          = {0.12f, 0.11f, 0.10f};
    env.ambientIntensity     = 0.42f;
    env.fogColor             = {0.14f, 0.20f, 0.32f};
    env.fogStart             = 24.0f;
    env.fogEnd               = 68.0f;

    DirectionalLight& sun = m_scene.directionalLight();
    sun.color             = {1.0f, 0.96f, 0.88f};
    sun.intensity         = 1.35f;
    sun.castsShadows      = true;
    sun.shadowOrthoSize   = 28.0f;
    sun.shadowDistance    = 36.0f;

    PointLight& pt = m_scene.pointLight();
    pt.color       = {0.30f, 0.78f, 1.0f};
    pt.intensity   = 3.0f;
    pt.range       = 13.0f;
    pt.enabled     = true;

    m_physics.clear();
    m_spawnedProjectiles.clear();

    // 1. Visual 40x40 Architectural Floor + Non-Overlapping Flush Floor Colliders
    //    Partitioned cleanly around the Ice Rink [3.5..11.5] x [-6.5..1.5] so y = 0.000m is 100% flush!
    {
        const EntityHandle floorHandle = m_scene.createEntity("Floor");
        Entity& floor                   = *m_scene.get(floorHandle);
        floor.mesh                      = m_floorMesh;
        floor.castsShadow               = false;
        floor.material.albedoTexture    = m_floorTexture;
        floor.material.specularStrength = 0.20f;
        floor.material.shininess        = 32.0f;

        // West Stone section: x in [-20.0, +3.5], z in [-20.0, +20.0]
        m_physics.createBody(
            BodyType::Static,
            Collider::makeBox({11.75f, 1.0f, 20.0f}),
            PhysicsMaterial::stone(),
            {-8.25f, -1.0f, 0.0f}
        );
        // East Stone section: x in [+11.5, +20.0], z in [-20.0, +20.0]
        m_physics.createBody(
            BodyType::Static,
            Collider::makeBox({4.25f, 1.0f, 20.0f}),
            PhysicsMaterial::stone(),
            {15.75f, -1.0f, 0.0f}
        );
        // North Stone strip: x in [+3.5, +11.5], z in [+1.5, +20.0]
        m_physics.createBody(
            BodyType::Static,
            Collider::makeBox({4.0f, 1.0f, 9.25f}),
            PhysicsMaterial::stone(),
            {7.5f, -1.0f, 10.75f}
        );
        // South Stone strip: x in [+3.5, +11.5], z in [-20.0, -6.5]
        m_physics.createBody(
            BodyType::Static,
            Collider::makeBox({4.0f, 1.0f, 6.75f}),
            PhysicsMaterial::stone(),
            {7.5f, -1.0f, -13.25f}
        );

        // Flush Ice Rink Zone: x in [+3.5, +11.5], z in [-6.5, +1.5], exact top at y = 0.000m!
        const EntityHandle iceVisualHandle = m_scene.createEntity("IceRinkVisual");
        Entity& iceVisual            = *m_scene.get(iceVisualHandle);
        iceVisual.mesh               = m_cubeMesh;
        iceVisual.castsShadow        = false;
        iceVisual.transform.position = {7.5f, 0.003f, -2.5f};
        iceVisual.transform.scale    = {8.0f, 0.006f, 8.0f};
        iceVisual.material           = makeVisualMaterial(PhysicsMaterialPreset::Ice);

        m_physics.createBody(
            BodyType::Static,
            Collider::makeBox({4.0f, 1.0f, 4.0f}),
            PhysicsMaterial::ice(),
            {7.5f, -1.0f, -2.5f},
            math::Quat::identity()
        );
    }

    // 2. Perimeter Arena Curbs (keep bouncing & sliding bodies inside the 40x40 arena)
    auto addStaticBox = [&](const char* name,
                            const math::Vec3& pos,
                            const math::Vec3& scale,
                            const math::Quat& rot,
                            PhysicsMaterialPreset matPreset) {
        const EntityHandle eHandle = m_scene.createEntity(name);
        Entity& e            = *m_scene.get(eHandle);
        e.mesh               = m_cubeMesh;
        e.castsShadow        = true;
        e.transform.position = pos;
        e.transform.scale    = scale;
        e.transform.rotation = rot;
        e.material           = makeVisualMaterial(matPreset);

        m_physics.createBody(
            BodyType::Static,
            Collider::makeBox(scale * 0.5f),
            PhysicsMaterial::fromPreset(matPreset),
            pos,
            rot,
            eHandle
        );
    };

    addStaticBox("WallNorth", { 0.0f, 0.6f,  19.7f}, {40.0f, 1.2f, 0.6f}, math::Quat::identity(), PhysicsMaterialPreset::Stone);
    addStaticBox("WallSouth", { 0.0f, 0.6f, -19.7f}, {40.0f, 1.2f, 0.6f}, math::Quat::identity(), PhysicsMaterialPreset::Stone);
    addStaticBox("WallEast",  { 19.7f, 0.6f,  0.0f}, {0.6f, 1.2f, 38.8f}, math::Quat::identity(), PhysicsMaterialPreset::Stone);
    addStaticBox("WallWest",  {-19.7f, 0.6f,  0.0f}, {0.6f, 1.2f, 38.8f}, math::Quat::identity(), PhysicsMaterialPreset::Stone);

    // 3. Flush 20-Degree Friction Test Ramp (entry lip meets y = 0.000m seamlessly with zero step!)
    //    For halfExtents = (3.75, 0.60, 2.25) tilted -20° around Z:
    //    entry lip y = pos.y - 3.75*sin(20°) + 0.60*cos(20°) == 0 => pos.y = 0.7188f
    const math::Quat rampRot = math::Quat::fromAxisAngle(math::Vec3::unitZ(), math::radians(-20.0f));
    addStaticBox("FrictionRamp", {-7.0f, 0.7188f, 2.5f}, {7.5f, 1.2f, 4.5f}, rampRot, PhysicsMaterialPreset::Stone);

    // 5. Player Controllable Dynamic Cube
    {
        const EntityHandle playerHandle = m_scene.createEntity("PlayerCube");
        Entity& player       = *m_scene.get(playerHandle);
        player.mesh          = m_cubeMesh;
        player.castsShadow   = true;
        player.material      = makeVisualMaterial(m_activePreset);
        m_playerEntityId     = playerHandle;

        const BodyHandle bodyHandle = m_physics.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.5f, 0.5f, 0.5f}),
            PhysicsMaterial::fromPreset(m_activePreset),
            {0.0f, 2.2f, -3.5f}, // Drops onto the floor with initial material bounce!
            math::Quat::identity(),
            playerHandle
        );
        m_physics.getBodyMut(bodyHandle)->canSleep = false; // Keep player cube always responsive
        m_playerBodyId = bodyHandle;
    }

    // 6. Destructible Pyramid of Wooden Crates + Heavy Metal & Bouncy Rubber Props
    auto addDynamicProp = [&](const char* name,
                              ColliderType shape,
                              f32 uniformSize,
                              const math::Vec3& pos,
                              PhysicsMaterialPreset preset) {
        const EntityHandle eHandle = m_scene.createEntity(name);
        Entity& e            = *m_scene.get(eHandle);
        e.mesh               = (shape == ColliderType::Sphere) ? m_sphereMesh : m_cubeMesh;
        e.castsShadow        = true;
        e.transform.position = pos;
        e.transform.scale    = {uniformSize, uniformSize, uniformSize};
        e.material           = makeVisualMaterial(preset);

        const Collider col = (shape == ColliderType::Sphere)
            ? Collider::makeSphere(uniformSize * 0.5f)
            : Collider::makeBox({uniformSize * 0.5f, uniformSize * 0.5f, uniformSize * 0.5f});

        m_physics.createBody(
            BodyType::Dynamic,
            col,
            PhysicsMaterial::fromPreset(preset),
            pos,
            math::Quat::identity(),
            eHandle
        );
    };

    // 3-tier Wooden Crate Pyramid at z = +5.5
    for (int row = 0; row < 3; ++row) {
        const int count   = 3 - row;
        const f32 startX  = -0.55f * static_cast<f32>(count - 1);
        const f32 heightY = 0.5f + static_cast<f32>(row) * 1.0f;
        for (int i = 0; i < count; ++i) {
            addDynamicProp(
                "WoodCrate",
                ColliderType::Box,
                1.0f,
                {startX + static_cast<f32>(i) * 1.10f, heightY, 5.5f},
                PhysicsMaterialPreset::Wood
            );
        }
    }

    // Heavy Metal Anvil Cube & Bouncy Rubber Spheres
    addDynamicProp("HeavyMetalBlock", ColliderType::Box,    1.2f, { 3.2f, 0.6f, 2.5f}, PhysicsMaterialPreset::Metal);
    addDynamicProp("RubberBallA",     ColliderType::Sphere, 1.0f, {-2.5f, 4.2f, 1.5f}, PhysicsMaterialPreset::Rubber);
    addDynamicProp("MetalSphere",     ColliderType::Sphere, 0.9f, { 2.5f, 3.0f, 5.5f}, PhysicsMaterialPreset::Metal);
    addDynamicProp("IceCube",         ColliderType::Box,    1.0f, { 7.5f, 0.6f, -2.5f}, PhysicsMaterialPreset::Ice);

    // 7. Point Light Visual Marker
    const EntityHandle orbHandle = m_scene.createEntity("PointLightMarker");
    Entity& orb                 = *m_scene.get(orbHandle);
    orb.mesh                    = m_sphereMesh;
    orb.castsShadow             = false;
    orb.transform.scale         = {0.35f, 0.35f, 0.35f};
    orb.material.baseColor      = {0.55f, 0.88f, 1.0f, 1.0f};
    orb.material.specularStrength = 0.95f;
    orb.material.shininess      = 128.0f;
    m_pointLightMarkerId        = orbHandle;

    // Initial side-by-side ramp drop showcase
    spawnShowcaseDropRow();
    m_physics.syncToScene(m_scene);
}

void CubeSandboxApp::applyMaterialPresetToPlayer(PhysicsMaterialPreset preset) {
    m_activePreset = preset;
    if (RigidBody* body = m_physics.getBodyMut(m_playerBodyId)) {
        body->material = PhysicsMaterial::fromPreset(preset);
        body->recalculateMassProperties();
        body->wakeUp();
        AGI_LOG_INFO("Cubo do jogador alterado para '{}' (massa = {:.0f} kg, restituicao = {:.2f}, atrito = {:.2f})",
                     body->material.name,
                     body->mass,
                     body->material.restitution,
                     body->material.staticFriction);
    }
    if (Entity* entity = m_scene.get(m_playerEntityId)) {
        entity->material = makeVisualMaterial(preset);
    }
}

void CubeSandboxApp::spawnShowcaseDropRow() {
    constexpr PhysicsMaterialPreset presets[4] = {
        PhysicsMaterialPreset::Rubber,
        PhysicsMaterialPreset::Wood,
        PhysicsMaterialPreset::Metal,
        PhysicsMaterialPreset::Ice
    };

    // Drop 4 cubes onto the 20° inclined ramp so the user immediately sees
    // Rubber bounce & grip, Wood bounce & settle, Metal thud & slide, and Ice zip down!
    for (usize i = 0; i < 4; ++i) {
        if (m_spawnedProjectiles.size() >= kMaxProjectiles) {
            const SpawnedProp oldest = m_spawnedProjectiles.front();
            m_spawnedProjectiles.pop_front();
            m_physics.removeBody(oldest.bodyId);
            m_scene.destroyEntity(oldest.entityId);
        }

        const f32 zOffset = 0.9f + static_cast<f32>(i) * 1.05f;
        const math::Vec3 dropPos{-8.2f, 4.6f, zOffset};

        const EntityHandle entHandle = m_scene.createEntity("DropTestCube");
        Entity& ent            = *m_scene.get(entHandle);
        ent.mesh               = m_cubeMesh;
        ent.castsShadow        = true;
        ent.transform.position = dropPos;
        ent.transform.scale    = {0.75f, 0.75f, 0.75f};
        ent.material           = makeVisualMaterial(presets[i]);

        const BodyHandle bodyHandle = m_physics.createBody(
            BodyType::Dynamic,
            Collider::makeBox({0.375f, 0.375f, 0.375f}),
            PhysicsMaterial::fromPreset(presets[i]),
            dropPos,
            math::Quat::identity(),
            entHandle
        );

        m_spawnedProjectiles.push_back(SpawnedProp{entHandle, bodyHandle});
    }
}

void CubeSandboxApp::firePhysicsProjectile(ColliderType shapeType, f32 launchSpeed) {
    if (m_spawnedProjectiles.size() >= kMaxProjectiles) {
        const SpawnedProp oldest = m_spawnedProjectiles.front();
        m_spawnedProjectiles.pop_front();
        m_physics.removeBody(oldest.bodyId);
        m_scene.destroyEntity(oldest.entityId);
    }

    const Camera& cam        = m_scene.camera();
    const math::Vec3 dir     = cam.forward();
    const math::Vec3 spawnPos = cam.position() + dir * 1.6f;
    const f32 size           = 0.70f;

    const EntityHandle entHandle = m_scene.createEntity("Projectile");
    Entity& ent            = *m_scene.get(entHandle);
    ent.mesh               = (shapeType == ColliderType::Sphere) ? m_sphereMesh : m_cubeMesh;
    ent.castsShadow        = true;
    ent.transform.position = spawnPos;
    ent.transform.scale    = {size, size, size};
    ent.material           = makeVisualMaterial(m_activePreset);

    const Collider col = (shapeType == ColliderType::Sphere)
        ? Collider::makeSphere(size * 0.5f)
        : Collider::makeBox({size * 0.5f, size * 0.5f, size * 0.5f});

    const BodyHandle bodyHandle = m_physics.createBody(
        BodyType::Dynamic,
        col,
        PhysicsMaterial::fromPreset(m_activePreset),
        spawnPos,
        math::Quat::identity(),
        entHandle
    );
    m_physics.getBodyMut(bodyHandle)->linearVelocity = dir * launchSpeed;

    m_spawnedProjectiles.push_back(SpawnedProp{entHandle, bodyHandle});
}

void CubeSandboxApp::onResize(u32 width, u32 height) {
    if (height > 0) {
        m_scene.camera().setAspectRatio(static_cast<f32>(width) / static_cast<f32>(height));
    }
}

void CubeSandboxApp::onUpdate(f32 dt) {
    if (input().wasKeyPressed(Key::Escape)) {
        window().requestClose();
        return;
    }

    if (input().wasKeyPressed(Key::Home) || input().wasKeyPressed(Key::Backspace)) {
        buildArenaScene();
        return;
    }

    // Material preset hotkeys [1..5]
    if (input().wasKeyPressed(Key::Num1)) applyMaterialPresetToPlayer(PhysicsMaterialPreset::Rubber);
    if (input().wasKeyPressed(Key::Num2)) applyMaterialPresetToPlayer(PhysicsMaterialPreset::Metal);
    if (input().wasKeyPressed(Key::Num3)) applyMaterialPresetToPlayer(PhysicsMaterialPreset::Wood);
    if (input().wasKeyPressed(Key::Num4)) applyMaterialPresetToPlayer(PhysicsMaterialPreset::Ice);
    if (input().wasKeyPressed(Key::Num5)) applyMaterialPresetToPlayer(PhysicsMaterialPreset::Stone);

    // Projectile launchers & Drop Showcase
    const f32 shotSpeed = input().isKeyDown(Key::Shift) ? 34.0f : 19.0f;
    if (input().wasMouseButtonPressed(MouseButton::Left) || input().wasKeyPressed(Key::V)) {
        firePhysicsProjectile(ColliderType::Sphere, shotSpeed);
    }
    if (input().wasKeyPressed(Key::C)) {
        firePhysicsProjectile(ColliderType::Box, shotSpeed);
    }
    if (input().wasKeyPressed(Key::T)) {
        spawnShowcaseDropRow();
    }

    if (input().wasKeyPressed(Key::F)) {
        m_animatePointLight = !m_animatePointLight;
    }
    if (input().wasKeyPressed(Key::G)) {
        auto& sun = m_scene.directionalLight();
        sun.castsShadows = !sun.castsShadows;
    }
    if (input().wasKeyPressed(Key::F3)) {
        device().setVSync(!device().isVSyncEnabled());
        AGI_LOG_INFO("VSync {}", device().isVSyncEnabled() ? "ATIVADO" : "DESATIVADO");
    }
    if (input().wasKeyPressed(Key::F2)) {
        const CpuFrameProfile cpuProf   = CpuProfiler::lastFrameProfile();
        const GpuFrameProfile gpuProf   = device().lastCompletedGpuProfile();
        const CpuFrameMemoryStats cMem  = MemoryTracker::lastFrameStats();
        const GraphicsMemoryStats gMem  = device().queryMemoryStats();
        AGI_LOG_INFO(
            "[Perf] CPU Frame={:.2f} us (PhysBroad={:.2f}, PhysNarrow={:.2f}, Solver={:.2f}, Sync={:.2f}, Shadow={:.2f}, Fwd={:.2f}) | "
            "GPU Frame={:.2f} us (Shadow={:.2f}, Fwd={:.2f}) | Allocs/f={} ({} B) | Upload={}/{} B | SRV={}/{}",
            cpuProf.zone(ProfileZoneId::Frame).totalUs,
            cpuProf.zone(ProfileZoneId::PhysicsBroadphase).totalUs,
            cpuProf.zone(ProfileZoneId::PhysicsNarrowphase).totalUs,
            cpuProf.zone(ProfileZoneId::PhysicsSolver).totalUs,
            cpuProf.zone(ProfileZoneId::PhysicsSync).totalUs,
            cpuProf.zone(ProfileZoneId::ShadowPass).totalUs,
            cpuProf.zone(ProfileZoneId::ForwardPass).totalUs,
            gpuProf.valid ? gpuProf.pass(GpuPassId::TotalFrame).gpuDurationUs : 0.0,
            gpuProf.valid ? gpuProf.pass(GpuPassId::ShadowPass).gpuDurationUs : 0.0,
            gpuProf.valid ? gpuProf.pass(GpuPassId::ForwardPass).gpuDurationUs : 0.0,
            cMem.frameAllocations,
            cMem.frameBytesAllocated,
            gMem.activeUploadArena.usedBytes,
            gMem.activeUploadArena.capacityBytes,
            gMem.srvUsed,
            gMem.srvCapacity
        );
    }

    updatePlayerControls(dt);

    // Step deterministic 120 Hz Rigid-Body Physics & sync poses to Scene Entities
    m_physics.step(dt);
    m_physics.syncToScene(m_scene);

    updateLighting(dt);
    updateCamera(dt);

    m_titleUpdateTimer += dt;
    if (m_titleUpdateTimer >= 0.20f) {
        m_titleUpdateTimer = 0.0f;
        const RigidBody* player = m_physics.getBody(m_playerBodyId);
        const std::string_view matName = player ? std::string_view(player->material.name) : "Borracha";
        const f32 playerMass           = player ? player->mass : 0.0f;

        const auto title = std::format(
            "AGI D3D12 | {:.0f} FPS | Material [1-5]: {} ({:.0f} kg) | WASD+Espaço: Mover/Pular | Clique/C/V: Atirar | T: Teste Rampa",
            clock().fps(),
            matName,
            playerMass
        );
        window().setTitle(title);
    }
}

void CubeSandboxApp::updatePlayerControls(f32 /*dt*/) {
    RigidBody* player = m_physics.getBodyMut(m_playerBodyId);
    if (player == nullptr) {
        return;
    }

    const bool grounded = m_physics.isGrounded(m_playerBodyId);

    // Determine effective surface grip from active ground contact (so Ice Rink reduces traction!)
    f32 surfaceGrip = grounded ? player->material.staticFriction : 0.25f;
    for (const ContactManifold& m : m_physics.activeManifolds()) {
        if (m.bodyA == m_playerBodyId || m.bodyB == m_playerBodyId) {
            const f32 upDot = (m.bodyB == m_playerBodyId) ? m.normal.y : (-m.normal.y);
            if (upDot >= 0.55f) {
                surfaceGrip = m.materialProps.staticFriction;
                break;
            }
        }
    }

    const math::Vec3 camForwardXZ{std::sin(m_camYaw), 0.0f, std::cos(m_camYaw)};
    const math::Vec3 camRightXZ{std::cos(m_camYaw), 0.0f, -std::sin(m_camYaw)};

    math::Vec3 moveDir = math::Vec3::zero();
    if (input().isKeyDown(Key::W)) moveDir += camForwardXZ;
    if (input().isKeyDown(Key::S)) moveDir -= camForwardXZ;
    if (input().isKeyDown(Key::D)) moveDir += camRightXZ;
    if (input().isKeyDown(Key::A)) moveDir -= camRightXZ;

    if (moveDir.lengthSquared() > 1.0e-4f) {
        moveDir = moveDir.normalized();
        const f32 maxSpeed = kTargetSpeed * (input().isKeyDown(Key::Shift) ? kSprintMult : 1.0f);
        const math::Vec3 desiredVelXZ = moveDir * maxSpeed;
        const math::Vec3 currentVelXZ{player->linearVelocity.x, 0.0f, player->linearVelocity.z};
        const math::Vec3 velError = desiredVelXZ - currentVelXZ;

        // Acceleration scales physically with surface grip (snappy on Rubber, slippery drift on Ice!)
        const f32 maxAccel = std::clamp(surfaceGrip * 36.0f, 3.0f, 34.0f);
        math::Vec3 accel   = velError * 10.0f;
        if (accel.length() > maxAccel) {
            accel = accel.normalized() * maxAccel;
        }
        player->applyForce(accel * player->mass);
    }

    // Physical Jump Impulse (works on floor, ramp, and stacked crates!)
    if (grounded && input().wasKeyPressed(Key::Space)) {
        player->applyImpulse({0.0f, player->mass * kJumpSpeed, 0.0f});
    }

    // Yaw Torque Control (Q / E)
    const f32 yawTorqueMag = player->mass * 6.5f;
    if (input().isKeyDown(Key::Q)) {
        player->wakeUp();
        player->torqueAccumulator.y -= yawTorqueMag;
    }
    if (input().isKeyDown(Key::E)) {
        player->wakeUp();
        player->torqueAccumulator.y += yawTorqueMag;
    }
}

void CubeSandboxApp::updateLighting(f32 dt) {
    constexpr f32 kSunSpeed = math::radians(55.0f);
    if (input().isKeyDown(Key::Left))  m_sunAzimuth   -= kSunSpeed * dt;
    if (input().isKeyDown(Key::Right)) m_sunAzimuth   += kSunSpeed * dt;
    if (input().isKeyDown(Key::Up))    m_sunElevation += kSunSpeed * 0.6f * dt;
    if (input().isKeyDown(Key::Down))  m_sunElevation -= kSunSpeed * 0.6f * dt;
    m_sunElevation = math::clamp(m_sunElevation, math::radians(15.0f), math::radians(82.0f));

    const f32 cosElev = std::cos(m_sunElevation);
    m_scene.directionalLight().direction = math::Vec3{
        std::cos(m_sunAzimuth) * cosElev,
        -std::sin(m_sunElevation),
        std::sin(m_sunAzimuth) * cosElev
    }.normalized();

    if (m_animatePointLight) {
        m_pointLightAngle += dt * 1.15f;
    }

    math::Vec3 anchor = math::Vec3::zero();
    if (const Entity* cube = m_scene.get(m_playerEntityId)) {
        anchor = {cube->transform.position.x, 0.0f, cube->transform.position.z};
    }

    const math::Vec3 ptPos{
        anchor.x + std::cos(m_pointLightAngle) * 3.2f,
        2.1f + std::sin(m_pointLightAngle * 2.0f) * 0.35f,
        anchor.z + std::sin(m_pointLightAngle) * 3.2f
    };
    m_scene.pointLight().position = ptPos;

    if (Entity* orb = m_scene.get(m_pointLightMarkerId)) {
        orb->transform.position = ptPos;
    }
}

void CubeSandboxApp::updateCamera(f32 dt) {
    if (input().isMouseButtonDown(MouseButton::Right)) {
        const math::Vec2 delta = input().mouseDelta();
        m_camYaw   += delta.x * 0.0045f;
        m_camPitch += delta.y * 0.0045f;
    }

    constexpr f32 kKeyOrbitSpeed = math::radians(85.0f);
    if (input().isKeyDown(Key::J)) m_camYaw   -= kKeyOrbitSpeed * dt;
    if (input().isKeyDown(Key::L)) m_camYaw   += kKeyOrbitSpeed * dt;
    if (input().isKeyDown(Key::I)) m_camPitch += kKeyOrbitSpeed * 0.7f * dt;
    if (input().isKeyDown(Key::K)) m_camPitch -= kKeyOrbitSpeed * 0.7f * dt;

    m_camPitch = math::clamp(m_camPitch, math::radians(8.0f), math::radians(80.0f));

    const f32 wheel = input().scrollDelta();
    if (std::fabs(wheel) > 1.0e-4f) {
        m_camDistance = math::clamp(m_camDistance - wheel * 0.9f, 3.5f, 26.0f);
    }

    math::Vec3 targetFocus{0.0f, 0.8f, 0.0f};
    if (const Entity* cube = m_scene.get(m_playerEntityId)) {
        targetFocus = {
            cube->transform.position.x,
            cube->transform.position.y * 0.35f + 0.6f,
            cube->transform.position.z
        };
    }

    const f32 followSmoothing = 1.0f - std::exp(-10.0f * dt);
    m_camFocus = math::lerp(m_camFocus, targetFocus, followSmoothing);

    Camera& cam = m_scene.camera();
    cam.setOrientation(m_camPitch, m_camYaw);
    cam.setPosition(m_camFocus - cam.forward() * m_camDistance);
}

void CubeSandboxApp::onRender() {
    const math::Vec3& fog = m_scene.environment().fogColor;
    device().beginFrame({fog.x, fog.y, fog.z, 1.0f});

    math::Vec3 shadowFocus = math::Vec3::zero();
    if (const Entity* cube = m_scene.get(m_playerEntityId)) {
        shadowFocus = {cube->transform.position.x, 0.0f, cube->transform.position.z};
    }

    renderer().renderScene(device(), m_scene, shadowFocus);
    device().endFrame();
}

} // namespace agi::sandbox
