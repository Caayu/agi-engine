#include "VillageApp.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <thread>

namespace agi::village {

namespace {

using math::Quat;
using math::Vec2;
using math::Vec3;
using math::Vec4;
using Clock = std::chrono::steady_clock;

constexpr f32 kFixedDt       = 1.0f / 120.0f;
constexpr u32 kMaxTicksFrame = 8;

enum Action : u16 {
    Jump, Sprint, SprintToggle, CrouchHold, CrouchToggle,
    ToggleView, SwapShoulder,
    Push, SpawnBarrel, SpawnCrate, SpawnStool,
    TeleportGate, TeleportSquare, TeleportLonghouse, TeleportArcane,
    Respawn, ReloadScene,
    ToggleOverlay, ToggleCulling, ToggleColliders, CycleGravity, Launch, SlowMotion, Pause,
    FovUp, FovDown, SensitivityUp, SensitivityDown, InvertY, ToggleBob,
    CycleFrameCap, ToggleVsync, Release,
    ActionCount
};

enum Axis : u16 { MoveX, MoveY, LookX, LookY, PadLookX, PadLookY, Zoom, AxisCount };

[[nodiscard]] f64 elapsedUs(Clock::time_point t0) {
    return std::chrono::duration<f64, std::micro>(Clock::now() - t0).count();
}

struct GravityMode {
    f32         gravity;
    const char* name;
};
constexpr GravityMode kGravityModes[3] = {
    {-9.81f, "normal (9,81 m/s²)"},
    {-1.62f, "lunar (1,62 m/s²)"},
    { 0.0f,  "zero"}
};

constexpr Vec4 kColorBody{0.78f, 0.82f, 0.88f, 1.0f};
constexpr Vec4 kColorVisor{0.12f, 0.16f, 0.22f, 1.0f};

} // namespace

VillageApp::VillageApp(const VillageOptions& options)
    : Application(ApplicationConfig{
          .title     = std::format("AGI v{} - Nordic Living Village", kEngineVersion),
          .width     = 1600,
          .height    = 900,
          .vsync     = options.vsync,
          .resizable = true}),
      m_options(options) {}

std::filesystem::path VillageApp::locateVillageAssetsDir() const {
    const std::filesystem::path candidates[] = {
        std::filesystem::current_path() / "assets" / "village",
        std::filesystem::current_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path().parent_path() / "assets" / "village",
    };
    for (const std::filesystem::path& dir : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "polyhaven", ec) || std::filesystem::exists(dir / "kenney", ec)) {
            return std::filesystem::weakly_canonical(dir, ec);
        }
    }
    return std::filesystem::current_path() / "assets" / "village";
}

void VillageApp::setupInput() {
    m_input = InputMap{ActionCount, AxisCount};
    auto key   = [this](Action a, Key k) { m_input.bindAction(a, ButtonBinding::key(k)); };
    auto pad   = [this](Action a, GamepadButton b) { m_input.bindAction(a, ButtonBinding::pad(b)); };
    auto mouse = [this](Action a, MouseButton b) { m_input.bindAction(a, ButtonBinding::mouse(b)); };

    m_input.bindAxis(MoveX, AxisBinding::keys(Key::A, Key::D));
    m_input.bindAxis(MoveX, AxisBinding::padAxis(GamepadAxis::LeftX));
    m_input.bindAxis(MoveY, AxisBinding::keys(Key::S, Key::W));
    m_input.bindAxis(MoveY, AxisBinding::padAxis(GamepadAxis::LeftY));
    m_input.bindAxis(LookX, AxisBinding::mouseX());
    m_input.bindAxis(LookY, AxisBinding::mouseY());
    m_input.bindAxis(PadLookX, AxisBinding::padAxis(GamepadAxis::RightX));
    m_input.bindAxis(PadLookY, AxisBinding::padAxis(GamepadAxis::RightY));
    m_input.bindAxis(Zoom, AxisBinding::mouseWheel());

    key(Jump, Key::Space);            pad(Jump, GamepadButton::A);
    key(Sprint, Key::Shift);          pad(SprintToggle, GamepadButton::LeftThumb);
    key(CrouchHold, Key::Control);
    key(CrouchToggle, Key::C);        pad(CrouchToggle, GamepadButton::B);
    key(ToggleView, Key::V);          pad(ToggleView, GamepadButton::Y);
    key(SwapShoulder, Key::Q);        pad(SwapShoulder, GamepadButton::RightThumb);

    mouse(Push, MouseButton::Left);   key(Push, Key::E);  pad(Push, GamepadButton::X);
    mouse(SpawnBarrel, MouseButton::Right);
    key(SpawnBarrel, Key::Num1);      pad(SpawnBarrel, GamepadButton::LeftShoulder);
    key(SpawnCrate, Key::Num2);       pad(SpawnCrate, GamepadButton::RightShoulder);
    key(SpawnStool, Key::Num3);

    key(TeleportGate, Key::Num6);
    key(TeleportSquare, Key::Num7);
    key(TeleportLonghouse, Key::Num8);
    key(TeleportArcane, Key::Num9);

    key(Respawn, Key::R);             pad(Respawn, GamepadButton::Start);
    key(ReloadScene, Key::Backspace); key(ReloadScene, Key::F5); pad(ReloadScene, GamepadButton::Back);

    key(ToggleOverlay, Key::F1);      pad(ToggleOverlay, GamepadButton::DpadUp);
    key(ToggleCulling, Key::F2);      pad(ToggleCulling, GamepadButton::DpadDown);
    key(CycleGravity, Key::G);        pad(CycleGravity, GamepadButton::DpadLeft);
    key(Launch, Key::F);              pad(Launch, GamepadButton::DpadRight);
    key(SlowMotion, Key::T);
    key(Pause, Key::P);
    key(FovUp, Key::PageUp);
    key(FovDown, Key::PageDown);
    key(SensitivityUp, Key::Equals);
    key(SensitivityDown, Key::Minus);
    key(InvertY, Key::Y);
    key(ToggleBob, Key::B);
    key(ToggleColliders, Key::F3);
    key(CycleFrameCap, Key::F6);
    key(ToggleVsync, Key::F4);
    key(Release, Key::Escape);
}

void VillageApp::setupPlayerVisuals() {
    m_bodyEntity = m_scene.createEntity("player-body");
    if (Entity* e = m_scene.get(m_bodyEntity)) {
        e->mesh                      = m_capsuleMesh;
        e->material.baseColor        = kColorBody;
        e->material.specularStrength = 0.22f;
        e->visible                   = false;
    }
    m_reticleEntity = m_scene.createEntity("reticle");
    if (Entity* e = m_scene.get(m_reticleEntity)) {
        e->mesh                      = m_cubeMesh;
        e->material.baseColor        = {1.0f, 1.0f, 1.0f, 1.0f};
        e->material.specularStrength = 0.0f;
        e->castsShadow               = false;
        e->visible                   = false;
    }
    m_visorEntity = m_scene.createEntity("player-visor");
    if (Entity* e = m_scene.get(m_visorEntity)) {
        e->mesh                      = m_cubeMesh;
        e->material.baseColor        = kColorVisor;
        e->material.specularStrength = 0.5f;
        e->castsShadow               = false;
        e->visible                   = false;
    }
}

bool VillageApp::onInit() {
    m_cubeMesh    = Primitives::createCube(device(), 1.0f);
    m_capsuleMesh = Primitives::createCapsule(device(), 0.35f, 0.55f);
    if (!m_cubeMesh || !m_capsuleMesh) {
        AGI_LOG_ERROR("Failed to create player primitive meshes.");
        return false;
    }

    m_assetsDir = locateVillageAssetsDir();
    std::string err;
    if (!ensureVillageAssetsOnDisk(m_assetsDir, &err)) {
        AGI_LOG_ERROR("Village asset preparation failed: {}", err);
        return false;
    }

    m_sceneFilePath = m_options.scenePath.empty()
        ? (m_assetsDir / "nordic_village.scene")
        : m_options.scenePath;

    m_physics.config().fixedDeltaTime = kFixedDt;
    renderer().setFrustumCullingEnabled(true);
    m_collisionView.initialize(m_cubeMesh);
    m_collisionView.setEnabled(m_options.collisionDebug);
    setupInput();
    m_character = std::make_unique<CharacterController>(m_physics);
    if (m_options.thirdPerson) {
        m_camera.setView(CameraView::ThirdPerson);
    }

    if (!reloadVillageScene(true)) {
        return false;
    }
    if (m_options.reloadChecks > 0u && !checkReloads(m_options.reloadChecks)) {
        return false;
    }

    if (m_options.hasPose) {
        respawnAt(m_options.posePosition, m_options.poseYawDegrees, m_options.posePitchDegrees, true);
        m_paused = true;
    }

    if (m_options.smokeFrames == 0u) {
        if (!m_overlay.create(window().nativeHandle(), 920, 134)) {
            AGI_LOG_WARN("Overlay unavailable; metrics go to the window title only.");
        }
        resizeOverlay();
        window().setCursorCaptured(true);
    }

    const AssetCacheStats& cs = m_assetCache.stats();
    AGI_LOG_INFO("=== AGI v{} — Nordic Living Village ===", kEngineVersion);
    AGI_LOG_INFO("  Scene file: {}", m_sceneFilePath.string());
    AGI_LOG_INFO("  Loaded {} unique glTF/GLB models ({} GPU meshes, {} GPU textures) across {} instances ({} entities, {} physics bodies)",
                 cs.gpuModelsLoaded, cs.uniqueMeshesUploaded, cs.uniqueTexturesUploaded,
                 cs.instancesSpawned, m_scene.entityCount(), m_physics.bodyCount());
    AGI_LOG_INFO("  Controls: WASD move | Mouse look | Space jump | Shift sprint | Ctrl/C crouch | V 1st/3rd person");
    AGI_LOG_INFO("  Interact: LMB/E push | RMB/1 spawn barrel | 2 spawn crate | 3 spawn stool | F5/Backspace hot-reload .scene");
    AGI_LOG_INFO("  Debug: F3 collision view (colliders, capsule, aimed and blocking collider) | F2 frustum culling | F6 FPS cap");
    AGI_LOG_INFO("  Landmarks: 6 South Gate | 7 Village Square | 8 Longhouse Interior | 9 Arcane Runestone Circle");
    m_frameStart = Clock::now();
    return true;
}

void VillageApp::onShutdown() {
    m_overlay.destroy();
    m_character.reset();
    m_assetCache.clear();
}

void VillageApp::onResize(u32 width, u32 height) {
    if (height > 0) {
        m_scene.camera().setAspectRatio(static_cast<f32>(width) / static_cast<f32>(height));
    }
}

bool VillageApp::reloadVillageScene(bool resetLook) {
    std::string err;
    SceneManifest loadedManifest{};
    if (!loadedManifest.loadFromFile(m_sceneFilePath, &err)) {
        AGI_LOG_ERROR("Failed to load scene '{}': {}", m_sceneFilePath.string(), err);
        return false;
    }

    m_manifest = std::move(loadedManifest);
    m_scene.clearEntities();
    m_physics.clear();
    m_dynamicLinks.clear();
    m_bodyInfos.clear();
    m_collisionView.reset(); // its line entities went with the scene
    m_previousPoses.clear();
    m_runtimeSpawnCount = 0;

    Camera& cam = m_scene.camera();
    cam.setPerspective(m_camera.config().firstPersonFov, window().aspectRatio(), 0.06f, 650.0f);

    if (!m_manifest.instantiate(device(), m_scene, m_physics, m_assetCache, m_dynamicLinks, &err, &m_bodyInfos)) {
        AGI_LOG_ERROR("Failed to instantiate scene '{}': {}", m_sceneFilePath.string(), err);
        return false;
    }
    m_collisionView.setBodyInfos(m_bodyInfos);

    setupPlayerVisuals();
    m_character = std::make_unique<CharacterController>(m_physics);
    m_simTime   = 0.0f;
    respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), resetLook);
    return true;
}

// Reloads the scene count times, with props moved and extra ones spawned in
// between, and compares what is left with the first load: a reload must not
// leave a body, an entity or a GPU resource behind, nor create any twice.
bool VillageApp::checkReloads(u32 count) {
    const usize entities = m_scene.entityCount();
    const usize bodies   = m_physics.bodyCount();
    const usize links    = m_dynamicLinks.size();
    const u32 meshes     = m_assetCache.stats().uniqueMeshesUploaded;
    const u32 textures   = m_assetCache.stats().uniqueTexturesUploaded;
    for (u32 i = 0; i < count; ++i) {
        spawnDynamicArchetypeAtAim("crate");
        spawnDynamicArchetypeAtAim("barrel");
        for (int tick = 0; tick < 30; ++tick) {
            m_physics.stepFixed(kFixedDt);
        }
        if (!reloadVillageScene(false)) {
            return false;
        }
        const bool same = m_scene.entityCount() == entities && m_physics.bodyCount() == bodies &&
                          m_dynamicLinks.size() == links && m_bodyInfos.size() == bodies &&
                          m_assetCache.stats().uniqueMeshesUploaded == meshes &&
                          m_assetCache.stats().uniqueTexturesUploaded == textures;
        if (!same) {
            AGI_LOG_ERROR("VILLAGE RELOAD CHECK FAILED at reload {}: {} entities (expected {}), {} bodies (expected {}), {} links (expected {}), {} GPU meshes (expected {}), {} GPU textures (expected {})",
                          i + 1u, m_scene.entityCount(), entities, m_physics.bodyCount(), bodies, m_dynamicLinks.size(), links,
                          m_assetCache.stats().uniqueMeshesUploaded, meshes, m_assetCache.stats().uniqueTexturesUploaded, textures);
            return false;
        }
    }
    AGI_LOG_INFO("VILLAGE RELOAD CHECK OK: {} reloads, each back to {} entities, {} bodies, {} dynamic links, {} GPU meshes, {} GPU textures",
                 count, entities, bodies, links, meshes, textures);
    return true;
}

void VillageApp::resizeOverlay() {
    m_overlay.resize(920, (m_overlayMode == 1u ? 244 : 134) + (m_collisionView.enabled() ? 66 : 0));
}

void VillageApp::respawnAt(const Vec3& feet, f32 yawDeg, f32 pitchDeg, bool applyLook) {
    m_character->teleport(feet + Vec3{0.0f, 0.02f, 0.0f});
    m_crouchToggled = false;
    m_sprintToggled = false;
    if (applyLook) {
        m_camera.setLook(math::radians(yawDeg), math::radians(pitchDeg));
    }
    m_current  = snapshot();
    m_previous = m_current;
    m_camera.snap();
}

void VillageApp::onUpdate(f32 dt) {
    if (m_frameCap > 0u) {
        std::this_thread::sleep_until(m_frameStart + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<f64>(1.0 / static_cast<f64>(m_frameCap))));
    }
    m_frameStart  = Clock::now();
    const auto t0 = Clock::now();

    const std::vector<GpuFrameProfile> gpuFrames = device().takeCompletedGpuProfiles();
    if (!gpuFrames.empty() && gpuFrames.back().valid) {
        m_gpuUs = gpuFrames.back().pass(GpuPassId::TotalFrame).gpuDurationUs;
    }

    const bool smoke = m_options.smokeFrames > 0u;
    if (smoke && !m_options.hasPose) {
        smokeScript();
    }

    const GamepadState& pad = m_gamepad.poll(dt, m_deadzones);
    m_input.update(input(), pad, dt, smoke || window().hasFocus());
    handleFrameActions(dt);
    if (window().shouldClose()) {
        return;
    }

    simulate(dt);

    const f32 alpha = m_paused ? 1.0f : std::clamp(m_accumulator / kFixedDt, 0.0f, 1.0f);
    syncAndInterpolateDynamicVisuals(alpha);

    CharacterCameraTarget target{};
    target.feetPosition = m_previous.feet + (m_current.feet - m_previous.feet) * alpha;
    target.up           = m_character->up();
    target.velocity     = m_current.ownVelocity;
    target.crouching    = m_current.crouching;
    target.grounded     = m_current.grounded;
    target.sprinting    = m_current.sprinting;
    m_renderFeet        = target.feetPosition;

    const CharacterCameraPose& pose =
        m_camera.update(target, m_physics, m_character->queryFilter(kQueryStatic | kQueryKinematic), dt);
    m_camera.apply(m_scene.camera());
    updateCharacterVisual(target, pose, dt);

    if (Entity* e = m_scene.get(m_reticleEntity)) {
        e->visible            = window().isCursorCaptured() || m_options.smokeFrames > 0u;
        e->transform.position = pose.position + m_camera.lookDirection() * 0.5f;
        e->transform.scale    = Vec3{0.0035f};
    }

    sandbox::CollisionDebugView::Viewer viewer{};
    viewer.character       = m_character.get();
    viewer.feetDrawn       = target.feetPosition;
    viewer.drawFullCapsule = pose.characterVisible;
    viewer.eye             = m_scene.camera().position();
    viewer.aimOrigin       = viewer.eye;
    viewer.aimDirection    = m_camera.lookDirection();
    viewer.aimReach        = 80.0f;
    viewer.aimFilter       = m_character->queryFilter();
    m_collisionView.update(m_scene, m_physics, viewer, dt);

    m_statusTimer = std::max(m_statusTimer - dt, 0.0f);
    m_updateUs    = elapsedUs(t0);
    updateOverlay(dt);
}

void VillageApp::onRender() {
    const auto t0   = Clock::now();
    const Vec3& fog = m_scene.environment().fogColor;
    device().beginFrame({fog.x, fog.y, fog.z, 1.0f});
    renderer().renderScene(device(), m_scene, m_renderFeet);
    device().endFrame();
    m_renderUs = elapsedUs(t0);

    ++m_frameCounter;
    if (m_options.smokeFrames > 0u && m_frameCounter >= m_options.smokeFrames) {
        const bool shot = m_options.screenshotPath.empty() || writeScreenshot();
        const Vec3 p    = m_character->position();
        const f64 ticks = static_cast<f64>(std::max<u64>(m_totalTicks, 1u));
        const RenderStats& rs = renderer().lastFrameStats();
        AGI_LOG_INFO("VILLAGE SMOKE {}: {} frames, {:.2f} s simulated, player at ({:.2f}, {:.2f}, {:.2f}) {}, {} draws ({} culled), {} bodies",
                     shot ? "OK" : "SCREENSHOT FAILED", m_frameCounter, m_simTime, p.x, p.y, p.z,
                     m_character->isGrounded() ? "grounded" : "airborne",
                     rs.drawCalls, rs.culledDraws, m_physics.bodyCount());
        AGI_LOG_INFO("VILLAGE SMOKE timings: physics {:.1f} us, character {:.1f} us (mean of {} ticks)",
                     m_totalPhysicsUs / ticks, m_totalCharacterUs / ticks, m_totalTicks);
        if (m_collisionView.enabled()) {
            AGI_LOG_INFO("VILLAGE COLLISION VIEW: {} bodies drawn with {} lines | aim: {} | blocking: {}",
                         m_collisionView.bodiesDrawn(), m_collisionView.linesDrawn(),
                         m_collisionView.aimedLabel().empty() ? std::string("nothing") : m_collisionView.aimedLabel(),
                         m_collisionView.blockingLabel().empty() ? std::string("nothing") : m_collisionView.blockingLabel());
        }
        window().requestClose();
    }
}

void VillageApp::handleFrameActions(f32 dt) {
    const bool smoke       = m_options.smokeFrames > 0u;
    const bool wasCaptured = window().isCursorCaptured();
    if (m_input.wasPressed(Release)) {
        if (wasCaptured) {
            window().setCursorCaptured(false);
            m_status      = "mouse liberado: clique na janela para voltar, Esc de novo para sair";
            m_statusTimer = 60.0f;
        } else {
            window().requestClose();
            return;
        }
    }
    if (!smoke && !wasCaptured && window().hasFocus() && input().wasMouseButtonPressed(MouseButton::Left)) {
        window().setCursorCaptured(true);
        m_swallowClick = true;
        m_statusTimer  = 0.0f;
    }
    if (m_swallowClick && !m_input.isDown(Push) && !m_input.isDown(SpawnBarrel)) {
        m_swallowClick = false;
    }

    const bool mouseLook = window().isCursorCaptured() && !m_swallowClick;
    const Vec2 mouse     = mouseLook ? Vec2{m_input.axisDelta(LookX), m_input.axisDelta(LookY)} : Vec2{0.0f, 0.0f};
    const Vec2 look      = computeLookDelta(mouse, {m_input.axis(PadLookX), m_input.axis(PadLookY)}, m_look, dt);
    m_camera.addLook(look.x, look.y);
    m_camera.addDistance(-0.5f * m_input.axisDelta(Zoom));

    auto say = [this](std::string text) {
        m_status      = std::move(text);
        m_statusTimer = 3.5f;
    };

    if (m_input.wasPressed(ToggleView)) m_camera.toggleView();
    if (m_input.wasPressed(SwapShoulder)) m_camera.toggleShoulder();
    if (m_input.wasPressed(CrouchToggle)) m_crouchToggled = !m_crouchToggled;
    if (m_input.wasPressed(SprintToggle)) m_sprintToggled = !m_sprintToggled;
    if (m_input.wasPressed(Jump)) m_crouchToggled = false;

    if (m_input.wasPressed(ToggleOverlay)) {
        m_overlayMode = (m_overlayMode + 1u) % 3u;
        m_overlay.setVisible(m_overlayMode != 2u);
        resizeOverlay();
        m_overlayTimer = 1.0f;
    }
    if (m_input.wasPressed(ToggleColliders)) {
        m_collisionView.setEnabled(!m_collisionView.enabled());
        resizeOverlay();
        m_overlayTimer = 1.0f;
        say(m_collisionView.enabled() ? "colisores físicos: visíveis (mira e bloqueio no painel)" : "colisores físicos: ocultos");
    }
    if (m_input.wasPressed(ToggleCulling)) {
        renderer().setFrustumCullingEnabled(!renderer().isFrustumCullingEnabled());
        say(renderer().isFrustumCullingEnabled() ? "frustum culling: ligado" : "frustum culling: desligado");
    }

    CharacterCameraConfig& cam = m_camera.config();
    if (m_input.wasPressed(FovUp) || m_input.wasPressed(FovDown)) {
        const f32 step     = math::radians(m_input.wasPressed(FovUp) ? 2.0f : -2.0f);
        cam.firstPersonFov = std::clamp(cam.firstPersonFov + step, math::radians(50.0f), math::radians(110.0f));
        cam.thirdPersonFov = std::clamp(cam.thirdPersonFov + step, math::radians(40.0f), math::radians(100.0f));
    }
    if (m_input.wasPressed(SensitivityUp)) m_look.mouseSensitivity = std::min(m_look.mouseSensitivity * 1.1f, 0.02f);
    if (m_input.wasPressed(SensitivityDown)) m_look.mouseSensitivity = std::max(m_look.mouseSensitivity / 1.1f, 0.0002f);
    if (m_input.wasPressed(InvertY)) {
        m_look.invertMouseY = !m_look.invertMouseY;
        m_look.invertPadY   = m_look.invertMouseY;
    }
    if (m_input.wasPressed(ToggleBob)) cam.headBob = !cam.headBob;
    if (m_input.wasPressed(CycleFrameCap)) {
        m_frameCap = m_frameCap == 0u ? 30u : (m_frameCap == 30u ? 60u : (m_frameCap == 60u ? 120u : 0u));
        say(m_frameCap == 0u ? "limite de FPS: livre" : std::format("limite de FPS: {}", m_frameCap));
    }
    if (m_input.wasPressed(ToggleVsync)) {
        device().setVSync(!device().isVSyncEnabled());
        say(device().isVSyncEnabled() ? "VSync ligado" : "VSync desligado");
    }
    if (m_input.wasPressed(SlowMotion)) {
        m_timeScale = (m_timeScale < 1.0f) ? 1.0f : 0.25f;
        say(m_timeScale < 1.0f ? "câmera lenta (0,25x)" : "tempo normal");
    }
    if (m_input.wasPressed(Pause)) {
        m_paused = !m_paused;
        say(m_paused ? "simulação pausada" : "simulação retomada");
    }
    if (m_input.wasPressed(CycleGravity)) cycleGravity();
    if (m_input.wasPressed(Launch)) {
        m_character->addImpulse(m_character->up() * (m_character->config().mass * 9.0f));
        say("impulso externo: 9 m/s para cima");
    }

    if (m_input.wasPressed(TeleportGate)) {
        respawnAt({0.0f, 0.05f, -24.0f}, 0.0f, 3.0f, true);
        say("teleporte: Entrada Sul do Vilarejo");
    }
    if (m_input.wasPressed(TeleportSquare)) {
        respawnAt({0.0f, 0.05f, -9.5f}, 0.0f, 2.0f, true);
        say("teleporte: Praça Central & Mercado");
    }
    if (m_input.wasPressed(TeleportLonghouse)) {
        respawnAt({0.0f, 2.25f, 39.2f}, 0.0f, 2.0f, true);
        say("teleporte: Interior do Salão Nórdico (Longhouse)");
    }
    if (m_input.wasPressed(TeleportArcane)) {
        respawnAt({36.0f, 2.45f, 0.0f}, 90.0f, 2.0f, true);
        say("teleporte: Círculo Rúnico da Arcana");
    }

    if (m_input.wasPressed(Respawn)) {
        respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), false);
        say("respawn na entrada do vilarejo");
    }
    if (m_input.wasPressed(ReloadScene)) {
        if (reloadVillageScene(false)) {
            say("cenário nordic_village.scene recarregado do disco");
        } else {
            say("erro ao recarregar cenário");
        }
    }

    const bool pointer = (wasCaptured || m_input.lastInputWasGamepad() || smoke) && !m_swallowClick;
    if (pointer && m_input.wasPressed(Push)) pushAimedBody();
    if (pointer && m_input.wasPressed(SpawnBarrel)) spawnDynamicArchetypeAtAim("barrel");
    if (m_input.wasPressed(SpawnCrate)) spawnDynamicArchetypeAtAim("crate");
    if (m_input.wasPressed(SpawnStool)) spawnDynamicArchetypeAtAim("stool");
}

void VillageApp::simulate(f32 frameDt) {
    m_ticksThisFrame = 0;
    if (m_paused || !std::isfinite(frameDt)) {
        return;
    }
    m_accumulator += std::clamp(frameDt, 0.0f, 0.1f) * m_timeScale;
    while (m_accumulator >= kFixedDt && m_ticksThisFrame < kMaxTicksFrame) {
        tick(kFixedDt);
        m_accumulator -= kFixedDt;
        ++m_ticksThisFrame;
    }
    if (m_accumulator > kFixedDt) {
        m_accumulator = 0.0f;
    }
}

void VillageApp::tick(f32 dt) {
    capturePreviousPoses();
    m_previous = m_current;

    const CharacterInput in = gatherCharacterInput();
    const auto t0           = Clock::now();
    m_character->update(in, dt);
    const f64 characterUs = elapsedUs(t0);
    m_characterUsAccum += characterUs;
    m_totalCharacterUs += characterUs;
    const bool teleported = m_character->events().teleported;

    const auto t1 = Clock::now();
    m_physics.stepFixed(dt);
    const f64 physicsUs = elapsedUs(t1);
    m_physicsUsAccum += physicsUs;
    m_totalPhysicsUs += physicsUs;
    m_simTime += dt;
    ++m_ticksAccum;
    ++m_totalTicks;

    m_current      = snapshot();
    m_maxSpeedSeen = std::max(m_maxSpeedSeen, m_current.velocity.length());
    if (teleported) {
        m_previous = m_current;
        m_camera.snap();
    }
    if (m_character->position().y < -25.0f) {
        respawnAt(m_manifest.spawnPosition(), m_manifest.spawnYawDegrees(), m_manifest.spawnPitchDegrees(), false);
        m_status      = "saiu dos limites: respawn";
        m_statusTimer = 3.5f;
    }
}

CharacterInput VillageApp::gatherCharacterInput() {
    CharacterInput in{};
    const f32 x   = m_input.axis(MoveX);
    const f32 y   = m_input.axis(MoveY);
    Vec3 move     = m_camera.moveRight() * x + m_camera.moveForward() * y;
    const f32 len = move.length();
    if (len > 1.0f) {
        move = move / len;
    }
    if (len < 0.15f) {
        m_sprintToggled = false;
    }
    const bool forwards = m_camera.view() == CameraView::ThirdPerson || y > 0.3f;
    in.move        = move;
    in.sprint      = (m_input.isDown(Sprint) || m_sprintToggled) && forwards;
    in.crouch      = m_input.isDown(CrouchHold) || m_crouchToggled;
    in.jumpHeld    = m_input.isDown(Jump);
    in.jumpPressed = m_input.consumePress(Jump, 0.15f);
    return in;
}

VillageApp::CharacterSnapshot VillageApp::snapshot() const {
    CharacterSnapshot s{};
    s.feet        = m_character->position() + m_character->up() * m_character->stepSmoothingOffset();
    s.velocity    = m_character->velocity();
    s.ownVelocity = m_character->relativeVelocity();
    s.height      = m_character->height();
    s.crouching   = m_character->isCrouching();
    s.grounded    = m_character->isGrounded();
    s.sprinting   = m_character->moveState() == CharacterMoveState::Sprinting;
    return s;
}

void VillageApp::capturePreviousPoses() {
    const usize slots = m_physics.bodyStore().slotCount();
    if (m_previousPoses.size() < slots) {
        m_previousPoses.resize(slots);
    }
    const std::span<const RigidBody> bodies = m_physics.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const RigidBody& b = bodies[i];
        if (b.type == BodyType::Static || b.isSleeping) {
            continue;
        }
        const BodyHandle handle       = m_physics.bodyHandleAt(i);
        m_previousPoses[handle.index] = PreviousBodyPose{b.position, b.rotation, handle.generation};
    }
}

void VillageApp::syncAndInterpolateDynamicVisuals(f32 alpha) {
    for (const DynamicVisualLink& link : m_dynamicLinks) {
        const RigidBody* body = m_physics.getBody(link.body);
        if (body == nullptr) {
            continue;
        }
        Vec3 interpPos = body->position;
        Quat interpRot = body->rotation;
        if (!body->isSleeping &&
            link.body.index < m_previousPoses.size() &&
            m_previousPoses[link.body.index].generation == link.body.generation) {
            const PreviousBodyPose& prev = m_previousPoses[link.body.index];
            interpPos = prev.position + (body->position - prev.position) * alpha;
            interpRot = Quat::slerp(prev.rotation, body->rotation, alpha);
        }
        for (const DynamicVisualLink::PartOffset& part : link.parts) {
            Entity* entity = m_scene.get(part.entity);
            if (entity == nullptr) {
                continue;
            }
            entity->transform.position = interpPos + interpRot.rotate(part.localPosition);
            entity->transform.rotation = (interpRot * part.localRotation).normalized();
            entity->transform.scale    = part.worldScale;
        }
    }
}

void VillageApp::updateCharacterVisual(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt) {
    const f32 blend = 1.0f - std::exp(-14.0f * std::max(dt, 0.0f));
    m_visualHeight += (m_current.height - m_visualHeight) * blend;
    const Quat facing  = Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, pose.bodyYaw);
    const Vec3 forward = {std::sin(pose.bodyYaw), 0.0f, std::cos(pose.bodyYaw)};
    if (Entity* e = m_scene.get(m_bodyEntity)) {
        e->visible            = pose.characterVisible;
        e->transform.position = target.feetPosition + target.up * (0.5f * m_visualHeight);
        e->transform.rotation = facing;
        e->transform.scale    = {1.0f, m_visualHeight / 1.8f, 1.0f};
    }
    if (Entity* e = m_scene.get(m_visorEntity)) {
        e->visible            = pose.characterVisible;
        e->transform.position = target.feetPosition + target.up * (m_visualHeight - 0.27f) + forward * 0.26f;
        e->transform.rotation = facing;
        e->transform.scale    = {0.40f, 0.12f, 0.24f};
    }
}

void VillageApp::pushAimedBody() {
    const Vec3 origin    = m_scene.camera().position();
    const Vec3 dir       = m_camera.lookDirection();
    const f32 reach      = 12.0f + m_camera.pose().boomDistance;
    const RaycastHit hit = m_physics.raycast(origin, dir, reach, m_character->queryFilter());
    if (!hit.hit) {
        return;
    }
    RigidBody* body = m_physics.getBodyMut(hit.body);
    if (body == nullptr || !body->hasFiniteMass()) {
        return;
    }
    const f32 impulse = std::min(body->mass * 6.5f, 2200.0f);
    body->applyImpulseAtPoint((dir + Vec3{0.0f, 0.22f, 0.0f}).normalized() * impulse, hit.point);
    m_status      = std::format("empurrão: objeto dinâmico ({:.0f} kg) a {:.1f} m", body->mass, hit.distance);
    m_statusTimer = 2.5f;
}

void VillageApp::spawnDynamicArchetypeAtAim(std::string_view archetypeId) {
    if (m_runtimeSpawnCount >= 64u) {
        m_status      = "limite de objetos dinâmicos extras atingido (Backspace/F5 reinicia)";
        m_statusTimer = 2.5f;
        return;
    }
    const SceneArchetypeDesc* arch = m_manifest.findArchetype(archetypeId);
    if (arch == nullptr) {
        return;
    }
    std::string err;
    const std::shared_ptr<const ModelAsset> model =
        m_assetCache.loadModel(device(), m_manifest.baseDirectory() / arch->modelRelativePath, &err);
    if (!model) {
        return;
    }

    const Vec3 origin    = m_scene.camera().position();
    const Vec3 dir       = m_camera.lookDirection();
    const f32 reach      = 5.5f + m_camera.pose().boomDistance;
    const RaycastHit hit = m_physics.raycast(origin, dir, reach, m_character->queryFilter());
    Vec3 point           = hit.hit ? (hit.point + hit.normal * 0.08f) : (origin + dir * reach);
    const Vec3 away      = point - m_renderFeet;
    if (std::hypot(away.x, away.z) < 1.3f) {
        const Vec3 fwd = m_camera.moveForward();
        point.x = m_renderFeet.x + fwd.x * 1.5f;
        point.z = m_renderFeet.z + fwd.z * 1.5f;
    }
    point.y += 0.35f;

    // The same path the scene loader takes, so a spawned prop gets the same
    // body as a placed one (the box fitted to its model, unless the archetype
    // declares colliders).
    ++m_runtimeSpawnCount;
    SceneObjectDesc obj{};
    obj.name           = std::format("spawned_{}_{}", archetypeId, m_runtimeSpawnCount);
    obj.archetypeId    = std::string(archetypeId);
    obj.role           = SceneObjectRole::Dynamic;
    obj.materialPreset = SceneMaterialPreset::Wood;
    obj.position       = point;
    if (m_manifest.instantiateObject(m_scene, m_physics, m_assetCache, *model, obj, m_dynamicLinks, &m_bodyInfos).isNull()) {
        return;
    }
    m_collisionView.setBodyInfos(m_bodyInfos);
    m_status      = std::format("criado modelo 3D dinâmico: {}", archetypeId);
    m_statusTimer = 2.0f;
}

void VillageApp::cycleGravity() {
    m_gravityMode              = (m_gravityMode + 1u) % 3u;
    m_physics.config().gravity = {0.0f, kGravityModes[m_gravityMode].gravity, 0.0f};
    m_status      = std::format("gravidade: {}", kGravityModes[m_gravityMode].name);
    m_statusTimer = 3.5f;
}

void VillageApp::smokeScript() {
    const f32 phase = static_cast<f32>(m_frameCounter) / static_cast<f32>(m_options.smokeFrames);
    auto hold = [this, phase](Key key, f32 from, f32 to) {
        input().onKeyStateChanged(static_cast<u16>(key), phase >= from && phase < to);
    };
    // Walk north from the south road into the central square, look around, and sprint toward the Longhouse ramp
    hold(Key::W, 0.05f, 0.92f);
    hold(Key::Shift, 0.35f, 0.85f);
    if (phase >= 0.40f && phase < 0.55f) {
        m_camera.addLook(0.008f, 0.0f);
    } else if (phase >= 0.55f && phase < 0.70f) {
        m_camera.addLook(-0.008f, 0.0f);
    }
}

bool VillageApp::writeScreenshot() {
    std::vector<u32> pixels;
    u32 width = 0, height = 0;
    if (!device().readBackbufferRGBA8(pixels, width, height) || width == 0u || height == 0u) {
        return false;
    }
    const std::filesystem::path shotPath{m_options.screenshotPath};
    if (shotPath.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(shotPath.parent_path(), ec);
    }
    std::FILE* file = nullptr;
    if (fopen_s(&file, m_options.screenshotPath.c_str(), "wb") != 0 || file == nullptr) {
        return false;
    }
    const u32 rowBytes  = (width * 3u + 3u) & ~3u;
    const u32 dataBytes = rowBytes * height;
    u8 header[54]{};
    auto put32 = [&header](usize at, u32 v) {
        header[at]     = static_cast<u8>(v);
        header[at + 1] = static_cast<u8>(v >> 8u);
        header[at + 2] = static_cast<u8>(v >> 16u);
        header[at + 3] = static_cast<u8>(v >> 24u);
    };
    header[0] = 'B';
    header[1] = 'M';
    put32(2, 54u + dataBytes);
    put32(10, 54u);
    put32(14, 40u);
    put32(18, width);
    put32(22, height);
    header[26] = 1;
    header[28] = 24;
    put32(34, dataBytes);
    bool ok = std::fwrite(header, 1, sizeof(header), file) == sizeof(header);
    std::vector<u8> row(rowBytes, 0u);
    for (u32 y = 0; y < height && ok; ++y) {
        const u32* src = pixels.data() + static_cast<usize>(height - 1u - y) * width;
        for (u32 x = 0; x < width; ++x) {
            const u32 p      = src[x];
            row[x * 3u]      = static_cast<u8>(p >> 16u);
            row[x * 3u + 1u] = static_cast<u8>(p >> 8u);
            row[x * 3u + 2u] = static_cast<u8>(p);
        }
        ok = std::fwrite(row.data(), 1, rowBytes, file) == rowBytes;
    }
    std::fclose(file);
    return ok;
}

void VillageApp::updateOverlay(f32 dt) {
    m_frameUsAccum  += static_cast<f64>(dt) * 1.0e6;
    m_updateUsAccum += m_updateUs;
    m_renderUsAccum += m_renderUs;
    ++m_framesAccum;
    m_overlayTimer += dt;
    if (m_overlayTimer < 0.20f) {
        return;
    }

    const f64 frames      = static_cast<f64>(std::max(m_framesAccum, 1u));
    const f64 ticks       = static_cast<f64>(std::max(m_ticksAccum, 1u));
    const f64 frameMs     = (m_frameUsAccum / frames) / 1000.0;
    const f64 fps         = frameMs > 0.001 ? 1000.0 / frameMs : 0.0;
    const f64 physicsUs   = m_physicsUsAccum / ticks;
    const f64 characterUs = m_characterUsAccum / ticks;
    const f64 renderUs    = m_renderUsAccum / frames;

    m_frameUsAccum     = 0.0;
    m_updateUsAccum    = 0.0;
    m_renderUsAccum    = 0.0;
    m_physicsUsAccum   = 0.0;
    m_characterUsAccum = 0.0;
    m_framesAccum      = 0;
    m_ticksAccum       = 0;
    m_overlayTimer     = 0.0f;

    const Vec3 p                = m_character->position();
    const Vec3 v                = m_character->velocity();
    const f32 horizSpeed        = std::hypot(v.x, v.z);
    const RenderStats& rs       = renderer().lastFrameStats();
    const PhysicsStepStats& ps  = m_physics.lastStepStats();
    const AssetCacheStats& cs   = m_assetCache.stats();
    const char* viewName        = (m_camera.view() == CameraView::FirstPerson) ? "1ª pessoa" : "3ª pessoa";

    window().setTitle(std::format(
        "AGI v{} — Nordic Living Village | {} | {:.0f} FPS ({:.2f} ms) | {} draws ({} culled) | phys {:.0f} us ({} awake/{} sleep)",
        kEngineVersion, viewName, fps, frameMs, rs.drawCalls, rs.culledDraws, physicsUs, ps.awakeBodies, ps.sleepingBodies));

    if (!m_overlay.visible() || m_overlayMode == 2u) {
        return;
    }

    const std::string gpuStr = m_gpuUs >= 0.0 ? std::format("{:.2f} ms", m_gpuUs / 1000.0) : std::string("n/d");
    const std::string statusLine = m_statusTimer > 0.0f
        ? ("> " + m_status)
        : std::string("F1: controles · F2: culling · F3: colisores · 6-9: teleporte · F5/Backspace: recarregar .scene");

    std::string text = std::format(
        "AGI v{} — Nordic Living Village   {:.0f} FPS   frame {:.2f} ms   render {:.0f} µs   GPU {}\n"
        "Personagem: {} | pos ({:.1f}, {:.2f}, {:.1f}) | vel {:.1f} m/s | estado: {}\n"
        "Assets glTF/GLB: {} modelos ({} malhas GPU, {} texturas GPU) -> {} entidades | draws {} (culled {}, shadow {})\n"
        "Física: {:.0f} µs/tick | personagem {:.1f} µs/tick | {} corpos ({} acordados, {} dormindo)\n"
        "{}",
        kEngineVersion, fps, frameMs, renderUs, gpuStr,
        viewName, p.x, p.y, p.z, horizSpeed, characterMoveStateName(m_character->moveState()),
        cs.gpuModelsLoaded, cs.uniqueMeshesUploaded, cs.uniqueTexturesUploaded,
        m_scene.entityCount(), rs.drawCalls, rs.culledDraws, rs.shadowDrawCalls,
        physicsUs, characterUs, m_physics.bodyCount(), ps.awakeBodies, ps.sleepingBodies,
        statusLine);

    if (m_collisionView.enabled()) {
        text += std::format(
            "\nColisores (F3): {} corpos · azul avulso/terreno · verde estático · ciano composto · laranja dinâmico · violeta dormindo"
            "\nMira: {}"
            "\nBloqueio: {}",
            m_collisionView.bodiesDrawn(),
            m_collisionView.aimedLabel().empty() ? std::string("nada") : m_collisionView.aimedLabel(),
            m_collisionView.blockingLabel().empty() ? std::string("nada") : m_collisionView.blockingLabel());
    }
    if (m_overlayMode == 1u) {
        text +=
            "\n\n"
            "WASD mover · Mouse olhar · Espaço pular · Shift correr · Ctrl/C agachar · V 1ª/3ª pessoa · Q ombro\n"
            "Esq/E empurrar objeto · Dir/1 criar barril · 2 criar caixa · 3 criar banqueta · G gravidade · F impulso\n"
            "6 Portão Sul · 7 Praça Central · 8 Interior do Longhouse · 9 Círculo Rúnico Arcana · R respawn\n"
            "F5/Backspace recarregar .scene · F1 painel · F2 culling · F3 colisores · F4 VSync · F6 FPS · Esc sair";
    }
    m_overlay.update(text);
}

} // namespace agi::village
