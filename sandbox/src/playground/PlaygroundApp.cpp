#include "PlaygroundApp.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <thread>

namespace agi::playground {

namespace {

using math::Quat;
using math::Vec2;
using math::Vec3;
using math::Vec4;
using Clock = std::chrono::steady_clock;

constexpr f32   kFixedDt       = 1.0f / 120.0f;
constexpr u32   kMaxTicksFrame = 8;
constexpr usize kMaxLines      = 600;

// Gameplay actions and axes. Devices are bound to them in setupInput();
// nothing below that function names a key or a button.
enum Action : u16 {
    Jump, Sprint, SprintToggle, CrouchHold, CrouchToggle,
    ToggleView, SwapShoulder,
    Push, Throw, SpawnCrate, SpawnBall, SpawnStack, SpawnHeavy,
    Respawn, ResetWorld,
    ToggleOverlay, ToggleDebug, CycleGravity, Launch, SlowMotion, Pause,
    FovUp, FovDown, SensitivityUp, SensitivityDown, InvertY, ToggleBob,
    CycleFrameCap, ToggleVsync, Release,
    ActionCount
};
enum Axis : u16 { MoveX, MoveY, LookX, LookY, PadLookX, PadLookY, Zoom, AxisCount };

[[nodiscard]] f64 elapsedUs(Clock::time_point t0) {
    return std::chrono::duration<f64, std::micro>(Clock::now() - t0).count();
}

[[nodiscard]] Quat rotationFromZ(const Vec3& dir) {
    const Vec3 z{0.0f, 0.0f, 1.0f};
    const f32 d = Vec3::dot(z, dir);
    if (d > 0.99999f) return Quat::identity();
    if (d < -0.99999f) return Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, math::kPi);
    return Quat::fromAxisAngle(Vec3::cross(z, dir), std::acos(std::clamp(d, -1.0f, 1.0f)));
}

struct GravityMode {
    f32         gravity;
    const char* name;
};
constexpr GravityMode kGravityModes[3] = {{-9.81f, "normal (9,81 m/s²)"}, {-1.62f, "lunar (1,62 m/s²)"}, {0.0f, "zero"}};

constexpr Vec4 kColorBody{0.86f, 0.90f, 0.94f, 1.0f};
constexpr Vec4 kColorVisor{0.10f, 0.14f, 0.20f, 1.0f};

} // namespace

PlaygroundApp::PlaygroundApp(const PlaygroundOptions& options)
    : Application(ApplicationConfig{
          .title     = "AGI v0.5 - Playground",
          .width     = 1600,
          .height    = 900,
          .vsync     = options.vsync,
          .resizable = true}),
      m_options(options) {}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
void PlaygroundApp::setupInput() {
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
    mouse(Throw, MouseButton::Right); pad(Throw, GamepadButton::RightShoulder);
    m_input.bindAction(Throw, ButtonBinding::padAxis(GamepadAxis::RightTrigger, 0.5f));
    key(SpawnCrate, Key::Num1);       pad(SpawnCrate, GamepadButton::LeftShoulder);
    key(SpawnBall, Key::Num2);
    key(SpawnStack, Key::Num3);
    key(SpawnHeavy, Key::Num4);
    key(Respawn, Key::R);             pad(Respawn, GamepadButton::Start);
    key(ResetWorld, Key::Backspace);  pad(ResetWorld, GamepadButton::Back);
    key(ToggleOverlay, Key::F1);      pad(ToggleOverlay, GamepadButton::DpadUp);
    key(ToggleDebug, Key::F2);        pad(ToggleDebug, GamepadButton::DpadDown);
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
    key(CycleFrameCap, Key::F3);
    key(ToggleVsync, Key::F4);
    key(Release, Key::Escape);
}

void PlaygroundApp::setupScene() {
    Camera& cam = m_scene.camera();
    cam.setPerspective(m_camera.config().firstPersonFov, window().aspectRatio(), 0.06f, 600.0f);

    EnvironmentSettings& env = m_scene.environment();
    env.skyColor         = {0.46f, 0.62f, 0.82f};
    env.groundColor      = {0.20f, 0.19f, 0.17f};
    env.ambientIntensity = 0.62f;
    env.fogColor         = {0.60f, 0.70f, 0.82f};
    env.fogStart         = 90.0f;
    env.fogEnd           = 320.0f;

    DirectionalLight& sun = m_scene.directionalLight();
    sun.direction       = Vec3{0.38f, -0.82f, 0.42f}.normalized();
    sun.color           = {1.0f, 0.96f, 0.88f};
    sun.intensity       = 1.25f;
    sun.castsShadows    = true;
    sun.shadowOrthoSize = 48.0f;
    sun.shadowDistance  = 70.0f;
    m_scene.pointLight().enabled = false;

    // Provisional body: a capsule with a visor that shows where it faces.
    m_bodyEntity = m_scene.createEntity("player-body");
    if (Entity* e = m_scene.get(m_bodyEntity)) {
        e->mesh                      = m_capsuleMesh;
        e->material.baseColor        = kColorBody;
        e->material.specularStrength = 0.25f;
        e->visible                   = false;
    }
    // Aiming dot: a tiny cube just in front of the camera (there is no 2D path yet).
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
        e->material.specularStrength = 0.6f;
        e->castsShadow               = false;
        e->visible                   = false;
    }
}

bool PlaygroundApp::onInit() {
    m_cubeMesh    = Primitives::createCube(device(), 1.0f);
    m_sphereMesh  = Primitives::createSphere(device(), 0.5f, 24, 16);
    m_capsuleMesh = Primitives::createCapsule(device(), 0.35f, 0.55f);
    if (!m_cubeMesh || !m_sphereMesh || !m_capsuleMesh) {
        AGI_LOG_ERROR("Failed to create playground meshes.");
        return false;
    }
    m_physics.config().fixedDeltaTime = kFixedDt;
    setupInput();
    setupScene();
    m_character = std::make_unique<CharacterController>(m_physics);
    if (m_options.thirdPerson) {
        m_camera.setView(CameraView::ThirdPerson);
    }
    rebuildLevel();
    if (m_options.hasPose) {
        m_character->teleport(m_options.posePosition);
        m_camera.setLook(math::radians(m_options.poseYawDegrees), math::radians(m_options.posePitchDegrees));
        m_current  = snapshot();
        m_previous = m_current;
        m_paused   = true;
    }

    if (m_options.smokeFrames == 0u) {
        if (!m_overlay.create(window().nativeHandle(), 880, 134)) {
            AGI_LOG_WARN("Overlay unavailable; metrics go to the window title only.");
        }
        window().setCursorCaptured(true); // no effect unless the window is in front
    }
    AGI_LOG_INFO("=== AGI v{} Playground ===", kEngineVersion);
    AGI_LOG_INFO("  WASD move | mouse look | Space jump | Shift sprint | Ctrl/C crouch | V first/third person");
    AGI_LOG_INFO("  LMB/E push | RMB throw | 1 crate 2 ball 3 stack 4 heavy crate | wheel camera distance");
    AGI_LOG_INFO("  R respawn | Backspace reset | G gravity | F launch | T slow motion | P pause");
    AGI_LOG_INFO("  F1 overlay | F2 debug | F3 FPS cap | F4 VSync | PgUp/PgDn FOV | +/- sensitivity | Y invert | B bob | Q shoulder");
    AGI_LOG_INFO("  Esc releases the mouse (Esc again quits) | gamepad: sticks, A jump, B crouch, LS sprint, Y view, X push");
    m_frameStart = Clock::now();
    return true;
}

void PlaygroundApp::onShutdown() {
    m_overlay.destroy();
    m_character.reset(); // before the world it points to
}

void PlaygroundApp::onResize(u32 width, u32 height) {
    if (height > 0) {
        m_scene.camera().setAspectRatio(static_cast<f32>(width) / static_cast<f32>(height));
    }
}

void PlaygroundApp::rebuildLevel() {
    m_level.build(m_physics);
    syncLevelEntities();
    m_previousPoses.clear();
    m_simTime = 0.0f;
    respawn(false);
}

// Creates the entity of every piece that has none and destroys the entities
// of pieces the level dropped.
void PlaygroundApp::syncLevelEntities() {
    for (const EntityHandle handle : m_level.releasedEntities()) {
        m_scene.destroyEntity(handle);
    }
    m_level.releasedEntities().clear();
    for (LevelPiece& piece : m_level.pieces()) {
        if (!piece.entity.isNull()) {
            continue;
        }
        const EntityHandle handle = m_scene.createEntity();
        Entity* e                 = m_scene.get(handle);
        if (e == nullptr) {
            continue;
        }
        const bool sphere       = piece.collider.type == ColliderType::Sphere;
        e->mesh                 = sphere ? m_sphereMesh : m_cubeMesh;
        e->transform.position   = piece.position;
        e->transform.rotation   = piece.rotation;
        e->transform.scale      = sphere ? Vec3{piece.collider.radius * 2.0f} : piece.collider.halfExtents * 2.0f;
        e->material.baseColor   = piece.color;
        e->material.specularStrength = 0.12f;
        e->material.shininess   = 18.0f;
        e->castsShadow          = piece.castsShadow;
        piece.entity            = handle;
        if (!piece.body.isNull()) {
            m_physics.setLinkedEntity(piece.body, handle);
        }
    }
}

void PlaygroundApp::respawn(bool resetLook) {
    m_character->teleport(m_level.spawnPoint() + Vec3{0.0f, 0.02f, 0.0f});
    m_crouchToggled = false;
    m_sprintToggled = false;
    if (resetLook) {
        m_camera.setLook(0.0f, 0.0f);
    }
    m_current  = snapshot();
    m_previous = m_current;
    m_camera.snap();
}

// ---------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------
void PlaygroundApp::onUpdate(f32 dt) {
    // Optional frame cap, to check that motion does not depend on the frame rate.
    if (m_frameCap > 0u) {
        std::this_thread::sleep_until(m_frameStart + std::chrono::duration_cast<Clock::duration>(
                                                         std::chrono::duration<f64>(1.0 / static_cast<f64>(m_frameCap))));
    }
    m_frameStart = Clock::now();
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
    syncLevelEntities();

    // Everything drawn is a blend of the last two ticks.
    const f32 alpha = m_paused ? 1.0f : std::clamp(m_accumulator / kFixedDt, 0.0f, 1.0f);
    m_physics.syncToScene(m_scene);
    applyInterpolatedPoses(alpha);

    CharacterCameraTarget target{};
    target.feetPosition = m_previous.feet + (m_current.feet - m_previous.feet) * alpha;
    target.up           = m_character->up();
    target.velocity     = m_current.ownVelocity; // riding a platform is not walking: no bob, no turning
    target.crouching    = m_current.crouching;
    target.grounded     = m_current.grounded;
    target.sprinting    = m_current.sprinting;
    m_renderFeet        = target.feetPosition;

    // Rotating ground turns the view with it, at the interpolated time.
    const f32 groundYaw = m_previous.groundYaw + (m_current.groundYaw - m_previous.groundYaw) * alpha;
    m_camera.addLook(groundYaw - m_groundYawRendered, 0.0f);
    m_groundYawRendered = groundYaw;

    const CharacterCameraPose& pose =
        m_camera.update(target, m_physics, m_character->queryFilter(kQueryStatic | kQueryKinematic), dt);
    m_camera.apply(m_scene.camera());
    updateCharacterVisual(target, pose, dt);
    if (Entity* e = m_scene.get(m_reticleEntity)) {
        e->visible            = window().isCursorCaptured() || m_options.smokeFrames > 0u;
        e->transform.position = pose.position + m_camera.lookDirection() * 0.5f;
        e->transform.scale    = math::Vec3{0.0035f};
    }

    debugBegin();
    if (m_debugDraw) {
        drawDebug(target);
    }
    debugEnd();

    m_pushTimer   = std::max(m_pushTimer - dt, 0.0f);
    m_statusTimer = std::max(m_statusTimer - dt, 0.0f);
    m_updateUs    = elapsedUs(t0);
    updateOverlay(dt);
}

void PlaygroundApp::onRender() {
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
        AGI_LOG_INFO("SMOKE {}: {} frames, {:.2f} s simulated, player at ({:.2f}, {:.2f}, {:.2f}) {}, {} bodies, top speed {:.2f} m/s",
                     shot ? "OK" : "SCREENSHOT FAILED", m_frameCounter, m_simTime, p.x, p.y, p.z,
                     m_character->isGrounded() ? "grounded" : "airborne", m_physics.bodyCount(), m_maxSpeedSeen);
        AGI_LOG_INFO("SMOKE timings: physics step {:.1f} us, character update {:.1f} us (mean of {} ticks)", m_totalPhysicsUs / ticks,
                     m_totalCharacterUs / ticks, m_totalTicks);
        window().requestClose();
    }
}

// Actions that belong to the frame, not to the simulation tick: the cursor,
// the camera, tools and one-shot interactions.
void PlaygroundApp::handleFrameActions(f32 dt) {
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
        m_swallowClick = true; // this click only takes the mouse back
        m_statusTimer  = 0.0f;
    }
    if (m_swallowClick && !m_input.isDown(Push) && !m_input.isDown(Throw)) {
        m_swallowClick = false;
    }

    // Look: applied every frame, before the ticks, so movement uses the newest view.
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
        // Compact metrics, metrics with the control list, hidden.
        m_overlayMode = (m_overlayMode + 1u) % 3u;
        m_overlay.setVisible(m_overlayMode != 2u);
        m_overlay.resize(880, m_overlayMode == 1u ? 244 : 134);
        m_overlayTimer = 1.0f; // refresh at once
    }
    if (m_input.wasPressed(ToggleDebug)) m_debugDraw = !m_debugDraw;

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
        // External impulse on the character: what a spell or a blast will do.
        m_character->addImpulse(m_character->up() * (m_character->config().mass * 9.0f));
        say("impulso externo: 9 m/s para cima");
    }
    if (m_input.wasPressed(Respawn)) {
        respawn(false);
        say("respawn");
    }
    if (m_input.wasPressed(ResetWorld)) {
        rebuildLevel();
        say("ambiente reiniciado");
    }

    // Pointer actions need the mouse captured (or come from the gamepad).
    const bool pointer = (wasCaptured || m_input.lastInputWasGamepad() || smoke) && !m_swallowClick;
    if (pointer && m_input.wasPressed(Push)) pushAimedBody();
    if (pointer && m_input.wasPressed(Throw)) throwBall();
    if (m_input.wasPressed(SpawnCrate)) spawnAtAim(0);
    if (m_input.wasPressed(SpawnBall)) spawnAtAim(1);
    if (m_input.wasPressed(SpawnStack)) spawnAtAim(2);
    if (m_input.wasPressed(SpawnHeavy)) spawnAtAim(3);
}

// ---------------------------------------------------------------------------
// Simulation: fixed ticks, independent of the frame rate
// ---------------------------------------------------------------------------
void PlaygroundApp::simulate(f32 frameDt) {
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
        m_accumulator = 0.0f; // cannot keep up: drop the backlog instead of spiralling
    }
}

void PlaygroundApp::tick(f32 dt) {
    capturePreviousPoses();
    m_previous = m_current;

    // 1. kinematic bodies get their velocity for this step; 2. the character
    // moves against the world as it is, riding whatever it stands on;
    // 3. the physics step moves everything else.
    m_level.update(m_physics, m_simTime, dt);
    const CharacterInput in = gatherCharacterInput();
    const auto t0           = Clock::now();
    m_character->update(in, dt);
    const f64 characterUs = elapsedUs(t0);
    m_characterUsAccum += characterUs;
    m_totalCharacterUs += characterUs;
    m_groundYaw += m_character->groundYawDelta();
    const bool teleported = m_character->events().teleported;

    const auto t1 = Clock::now();
    m_physics.stepFixed(dt);
    const f64 physicsUs = elapsedUs(t1);
    m_physicsUsAccum += physicsUs;
    m_totalPhysicsUs += physicsUs;
    m_simTime += dt;
    ++m_ticksAccum;
    ++m_totalTicks;

    m_current = snapshot();
    m_maxSpeedSeen = std::max(m_maxSpeedSeen, m_current.velocity.length());
    if (teleported) {
        m_previous = m_current; // nothing to blend across a teleport
        m_camera.snap();
    }
    if (m_character->position().y < m_level.killHeight()) {
        respawn(false);
        m_status      = "caiu do mundo: respawn";
        m_statusTimer = 3.5f;
    }
}

CharacterInput PlaygroundApp::gatherCharacterInput() {
    CharacterInput in{};
    const f32 x  = m_input.axis(MoveX);
    const f32 y  = m_input.axis(MoveY);
    Vec3 move    = m_camera.moveRight() * x + m_camera.moveForward() * y;
    const f32 len = move.length();
    if (len > 1.0f) {
        move = move / len;
    }
    if (len < 0.15f) {
        m_sprintToggled = false; // the stick came back: stop sprinting
    }
    // First person sprints forwards only; in third person the body turns to
    // face its motion, so any direction is forwards for it.
    const bool forwards = m_camera.view() == CameraView::ThirdPerson || y > 0.3f;
    in.move        = move;
    in.sprint      = (m_input.isDown(Sprint) || m_sprintToggled) && forwards;
    in.crouch      = m_input.isDown(CrouchHold) || m_crouchToggled;
    in.jumpHeld    = m_input.isDown(Jump);
    in.jumpPressed = m_input.consumePress(Jump, 0.15f); // one press, one tick, even if no tick ran that frame
    return in;
}

PlaygroundApp::CharacterSnapshot PlaygroundApp::snapshot() const {
    CharacterSnapshot s{};
    s.feet      = m_character->position() + m_character->up() * m_character->stepSmoothingOffset();
    s.velocity  = m_character->velocity();
    s.ownVelocity = m_character->relativeVelocity();
    s.height    = m_character->height();
    s.groundYaw = m_groundYaw;
    s.crouching = m_character->isCrouching();
    s.grounded  = m_character->isGrounded();
    s.sprinting = m_character->moveState() == CharacterMoveState::Sprinting;
    return s;
}

void PlaygroundApp::capturePreviousPoses() {
    const usize slots = m_physics.bodyStore().slotCount();
    if (m_previousPoses.size() < slots) {
        m_previousPoses.resize(slots);
    }
    const std::span<const RigidBody> bodies = m_physics.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const RigidBody& b = bodies[i];
        if (b.type == BodyType::Static || b.isSleeping || b.linkedEntity.isNull()) {
            continue;
        }
        const BodyHandle handle       = m_physics.bodyHandleAt(i);
        m_previousPoses[handle.index] = PreviousPose{b.position, b.rotation, handle.generation};
    }
}

void PlaygroundApp::applyInterpolatedPoses(f32 alpha) {
    const std::span<const RigidBody> bodies = m_physics.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        const RigidBody& b = bodies[i];
        if (b.type == BodyType::Static || b.isSleeping || b.linkedEntity.isNull()) {
            continue;
        }
        const BodyHandle handle = m_physics.bodyHandleAt(i);
        if (handle.index >= m_previousPoses.size() || m_previousPoses[handle.index].generation != handle.generation) {
            continue; // created in the last tick: drawn where it is
        }
        Entity* e = m_scene.get(b.linkedEntity);
        if (e == nullptr) {
            continue;
        }
        const PreviousPose& prev = m_previousPoses[handle.index];
        e->transform.position    = prev.position + (b.position - prev.position) * alpha;
        e->transform.rotation    = Quat::slerp(prev.rotation, b.rotation, alpha);
    }
}

void PlaygroundApp::updateCharacterVisual(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt) {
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

// ---------------------------------------------------------------------------
// Interactions
// ---------------------------------------------------------------------------
void PlaygroundApp::pushAimedBody() {
    const Vec3 origin    = m_scene.camera().position();
    const Vec3 dir       = m_camera.lookDirection();
    const f32 reach      = 14.0f + m_camera.pose().boomDistance;
    const RaycastHit hit = m_physics.raycast(origin, dir, reach, m_character->queryFilter());
    m_pushFrom           = m_renderFeet + Vec3{0.0f, 1.3f, 0.0f};
    m_pushTo             = hit.hit ? hit.point : origin + dir * reach;
    m_pushTimer          = 0.3f;
    if (!hit.hit) {
        return;
    }
    RigidBody* body = m_physics.getBodyMut(hit.body);
    if (body == nullptr || !body->hasFiniteMass()) {
        return;
    }
    // A shove of 7 m/s for anything up to about 340 kg, less for heavier bodies.
    const f32 impulse = std::min(body->mass * 7.0f, 2400.0f);
    body->applyImpulseAtPoint((dir + Vec3{0.0f, 0.25f, 0.0f}).normalized() * impulse, hit.point);
    m_status      = std::format("empurrão: corpo de {:.0f} kg a {:.1f} m", body->mass, hit.distance);
    m_statusTimer = 2.5f;
}

void PlaygroundApp::throwBall() {
    const Vec3 dir   = m_camera.lookDirection();
    const Vec3 eye   = m_renderFeet + m_character->up() * (m_current.crouching ? 0.95f : 1.55f);
    const Vec3 start = eye + dir * 0.9f;
    m_level.spawnBall(m_physics, start, 0.14f, dir * 22.0f + m_current.velocity);
}

void PlaygroundApp::spawnAtAim(int kind) {
    const Vec3 origin    = m_scene.camera().position();
    const Vec3 dir       = m_camera.lookDirection();
    const f32 reach      = 7.0f + m_camera.pose().boomDistance;
    const RaycastHit hit = m_physics.raycast(origin, dir, reach, m_character->queryFilter());
    Vec3 point           = hit.hit ? hit.point + hit.normal * 0.05f : origin + dir * reach;
    // Never on top of the player.
    const Vec3 away = point - m_renderFeet;
    const f32 flat  = std::sqrt(away.x * away.x + away.z * away.z);
    if (flat < 1.4f) {
        const Vec3 forward = m_camera.moveForward();
        point.x = m_renderFeet.x + forward.x * 1.6f;
        point.z = m_renderFeet.z + forward.z * 1.6f;
    }
    switch (kind) {
        case 0: m_level.spawnBox(m_physics, point + Vec3{0.0f, 0.8f, 0.0f}, 0.25f); break;
        case 1: m_level.spawnBall(m_physics, point + Vec3{0.0f, 0.9f, 0.0f}, 0.30f); break;
        case 2: m_level.spawnStack(m_physics, point, 5, 0.25f); break;
        default: m_level.spawnBox(m_physics, point + Vec3{0.0f, 1.0f, 0.0f}, 0.5f); break;
    }
    m_status      = std::format("corpos de teste: {}/{}", m_level.spawnedCount(), PlaygroundLevel::kMaxSpawned);
    m_statusTimer = 2.0f;
}

// Gravity is a parameter of the world, not a constant of the character:
// bodies and character follow whatever it is set to.
void PlaygroundApp::cycleGravity() {
    m_gravityMode              = (m_gravityMode + 1u) % 3u;
    m_physics.config().gravity = {0.0f, kGravityModes[m_gravityMode].gravity, 0.0f};
    const std::span<const RigidBody> bodies = m_physics.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        if (bodies[i].type == BodyType::Dynamic && bodies[i].isSleeping) {
            if (RigidBody* b = m_physics.getBodyMut(m_physics.bodyHandleAt(i))) {
                b->wakeUp(); // resting bodies must feel the change
            }
        }
    }
    m_status      = std::format("gravidade: {}", kGravityModes[m_gravityMode].name);
    m_statusTimer = 3.5f;
}

// ---------------------------------------------------------------------------
// Scripted run (--smoke-frames): exercises the real input path without a person
// ---------------------------------------------------------------------------
void PlaygroundApp::smokeScript() {
    const f32 phase = static_cast<f32>(m_frameCounter) / static_cast<f32>(m_options.smokeFrames);
    auto hold = [this, phase](Key key, f32 from, f32 to) {
        input().onKeyStateChanged(static_cast<u16>(key), phase >= from && phase < to);
    };
    hold(Key::W, 0.08f, 0.92f);
    hold(Key::Shift, 0.30f, 0.45f);
    hold(Key::Space, 0.20f, 0.23f);
    hold(Key::D, 0.55f, 0.70f);
    hold(Key::V, 0.50f, 0.52f);
    hold(Key::Num1, 0.60f, 0.62f);
    hold(Key::Num3, 0.66f, 0.68f);
    hold(Key::Control, 0.74f, 0.80f);
    hold(Key::F2, 0.40f, 0.42f);
    input().onMouseButtonChanged(MouseButton::Right, phase >= 0.72f && phase < 0.73f);
    if (phase >= 0.55f && phase < 0.70f) {
        m_camera.addLook(0.012f, 0.0f);
    }
}

bool PlaygroundApp::writeScreenshot() {
    std::vector<u32> pixels;
    u32 width = 0, height = 0;
    if (!device().readBackbufferRGBA8(pixels, width, height) || width == 0u || height == 0u) {
        return false;
    }
    std::FILE* file = nullptr;
    if (fopen_s(&file, m_options.screenshotPath.c_str(), "wb") != 0 || file == nullptr) {
        return false;
    }
    // 24-bit bottom-up BMP.
    const u32 rowBytes  = (width * 3u + 3u) & ~3u;
    const u32 dataBytes = rowBytes * height;
    u8 header[54]{};
    auto put32 = [&header](usize at, u32 v) {
        header[at] = static_cast<u8>(v); header[at + 1] = static_cast<u8>(v >> 8u);
        header[at + 2] = static_cast<u8>(v >> 16u); header[at + 3] = static_cast<u8>(v >> 24u);
    };
    header[0] = 'B'; header[1] = 'M';
    put32(2, 54u + dataBytes);
    put32(10, 54u);
    put32(14, 40u);
    put32(18, width);
    put32(22, height);
    header[26] = 1; header[28] = 24;
    put32(34, dataBytes);
    bool ok = std::fwrite(header, 1, sizeof(header), file) == sizeof(header);
    std::vector<u8> row(rowBytes, 0u);
    for (u32 y = 0; y < height && ok; ++y) {
        const u32* src = pixels.data() + static_cast<usize>(height - 1u - y) * width;
        for (u32 x = 0; x < width; ++x) {
            const u32 p    = src[x]; // R in the low byte
            row[x * 3u]      = static_cast<u8>(p >> 16u);
            row[x * 3u + 1u] = static_cast<u8>(p >> 8u);
            row[x * 3u + 2u] = static_cast<u8>(p);
        }
        ok = std::fwrite(row.data(), 1, rowBytes, file) == rowBytes;
    }
    std::fclose(file);
    return ok;
}

// ---------------------------------------------------------------------------
// Debug drawing: thin boxes (the renderer has no line path)
// ---------------------------------------------------------------------------
void PlaygroundApp::debugLine(const Vec3& a, const Vec3& b, const Vec4& color, f32 thickness) {
    if (m_lineCount >= kMaxLines) return;
    const Vec3 d  = b - a;
    const f32 len = d.length();
    if (!(len > 1.0e-4f)) return;
    if (m_lineCount == m_lines.size()) {
        const EntityHandle handle = m_scene.createEntity();
        if (Entity* e = m_scene.get(handle)) {
            e->mesh                      = m_cubeMesh;
            e->castsShadow               = false;
            e->material.specularStrength = 0.0f;
        }
        m_lines.push_back(handle);
    }
    Entity* e = m_scene.get(m_lines[m_lineCount++]);
    if (e == nullptr) return;
    const Vec3 mid        = (a + b) * 0.5f;
    const f32 scale       = thickness * (1.0f + 0.12f * (mid - m_scene.camera().position()).length());
    e->visible            = true;
    e->transform.position = mid;
    e->transform.rotation = rotationFromZ(d / len);
    e->transform.scale    = {scale, scale, len};
    e->material.baseColor = color;
}

void PlaygroundApp::debugCircle(const Vec3& center, const Vec3& axisA, const Vec3& axisB, f32 radius, const Vec4& color) {
    constexpr int kSegments = 16;
    Vec3 previous = center + axisA * radius;
    for (int i = 1; i <= kSegments; ++i) {
        const f32 a     = math::kTwoPi * static_cast<f32>(i) / static_cast<f32>(kSegments);
        const Vec3 next = center + (axisA * std::cos(a) + axisB * std::sin(a)) * radius;
        debugLine(previous, next, color);
        previous = next;
    }
}

void PlaygroundApp::debugCapsule(const Vec3& feet, f32 height, f32 radius, const Vec4& color, bool outline) {
    const Vec3 up{0.0f, 1.0f, 0.0f}, x{1.0f, 0.0f, 0.0f}, z{0.0f, 0.0f, 1.0f};
    const Vec3 low  = feet + up * radius;
    const Vec3 high = feet + up * (height - radius);
    debugCircle(low, x, z, radius, color);
    if (!outline) {
        return; // first person: the camera is inside it, only the ring at the feet
    }
    debugCircle(high, x, z, radius, color);
    for (const Vec3& side : {x, z, x * -1.0f, z * -1.0f}) {
        debugLine(low + side * radius, high + side * radius, color);
    }
    debugLine(feet, low - x * radius, color);
    debugLine(feet, low + x * radius, color);
    debugLine(high + x * radius, feet + up * height, color);
    debugLine(high - x * radius, feet + up * height, color);
}

void PlaygroundApp::debugEnd() {
    for (usize i = m_lineCount; i < m_linesShown; ++i) {
        if (Entity* e = m_scene.get(m_lines[i])) e->visible = false;
    }
    m_linesShown = m_lineCount;
}

void PlaygroundApp::drawDebug(const CharacterCameraTarget& target) {
    const CharacterController& c  = *m_character;
    const CharacterDebugInfo& info = c.debugInfo();
    const Vec4 capsuleColor = c.events().crushed ? Vec4{1.0f, 0.1f, 0.1f, 1.0f}
                            : (c.isGrounded() ? Vec4{0.2f, 1.0f, 0.3f, 1.0f} : Vec4{1.0f, 0.6f, 0.1f, 1.0f});
    // The capsule where it is drawn (interpolated); contacts where the last tick found them.
    debugCapsule(target.feetPosition, c.height(), c.radius(), capsuleColor, m_camera.pose().viewBlend > 0.5f);
    if (info.groundHit) {
        debugLine(info.groundPoint, info.groundPoint + info.groundNormal * 0.6f,
                  info.groundEdge ? Vec4{1.0f, 0.9f, 0.1f, 1.0f} : Vec4{0.1f, 0.9f, 1.0f, 1.0f}, 0.02f);
    }
    for (u32 i = 0; i < info.contactCount; ++i) {
        const CharacterContact& contact = info.contacts[i];
        Vec4 color{1.0f, 0.2f, 0.2f, 1.0f};
        switch (contact.kind) {
            case CharacterContact::Kind::Wall:    color = {1.0f, 0.2f, 0.2f, 1.0f}; break;
            case CharacterContact::Kind::Ground:  color = {0.2f, 1.0f, 0.3f, 1.0f}; break;
            case CharacterContact::Kind::Steep:   color = {1.0f, 0.5f, 0.1f, 1.0f}; break;
            case CharacterContact::Kind::Ceiling: color = {1.0f, 0.2f, 1.0f, 1.0f}; break;
            case CharacterContact::Kind::Dynamic: color = {0.3f, 0.5f, 1.0f, 1.0f}; break;
            case CharacterContact::Kind::Step:    color = {1.0f, 1.0f, 0.2f, 1.0f}; break;
        }
        debugLine(contact.point, contact.point + contact.normal * 0.45f, color, 0.018f);
    }
    const Vec3 center = target.feetPosition + Vec3{0.0f, 0.5f * c.height(), 0.0f};
    debugLine(center, center + m_current.velocity * 0.25f, {1.0f, 1.0f, 1.0f, 1.0f}, 0.015f);
    if (m_pushTimer > 0.0f) {
        debugLine(m_pushFrom, m_pushTo, {1.0f, 0.9f, 0.2f, 1.0f}, 0.02f);
    }
}

// ---------------------------------------------------------------------------
// Overlay
// ---------------------------------------------------------------------------
void PlaygroundApp::updateOverlay(f32 dt) {
    m_frameUsAccum += static_cast<f64>(dt) * 1.0e6;
    m_updateUsAccum += m_updateUs;
    m_renderUsAccum += m_renderUs;
    ++m_framesAccum;
    m_overlayTimer += dt;
    if (m_overlayTimer < 0.25f) {
        return;
    }
    const f64 frames    = static_cast<f64>(std::max(m_framesAccum, 1u));
    const f64 ticks     = static_cast<f64>(std::max(m_ticksAccum, 1u));
    const f64 frameMs   = m_frameUsAccum / frames / 1000.0;
    const f64 updateMs  = m_updateUsAccum / frames / 1000.0;
    const f64 renderMs  = m_renderUsAccum / frames / 1000.0;
    const f64 physicsMs = m_physicsUsAccum / ticks / 1000.0;
    const f64 charUs    = m_characterUsAccum / ticks;
    const f64 ticksPerFrame = static_cast<f64>(m_ticksAccum) / frames;
    m_overlayTimer = 0.0f;
    m_frameUsAccum = m_updateUsAccum = m_renderUsAccum = m_physicsUsAccum = m_characterUsAccum = 0.0;
    m_framesAccum = m_ticksAccum = 0;

    u32 awake = 0, dynamic = 0;
    for (const RigidBody& b : m_physics.bodies()) {
        if (b.type != BodyType::Dynamic) continue;
        ++dynamic;
        awake += b.isSleeping ? 0u : 1u;
    }
    const CharacterController& c = *m_character;
    const Vec3 v       = c.velocity();
    const f32 vertical = Vec3::dot(v, c.up());
    const f32 planar   = (v - c.up() * vertical).length();
    const char* ground = "não";
    if (c.isGrounded()) {
        const RigidBody* body = m_physics.getBody(c.groundBody());
        ground = (body == nullptr || body->type == BodyType::Static) ? "sim (estático)"
               : (body->type == BodyType::Kinematic ? "sim (plataforma)" : "sim (corpo dinâmico)");
    }
    const f32 slope = math::degrees(std::acos(std::clamp(Vec3::dot(c.groundNormal(), c.up()), -1.0f, 1.0f)));
    const CharacterCameraPose& pose = m_camera.pose();
    const std::string gpu = m_gpuUs >= 0.0 ? std::format("{:.2f} ms", m_gpuUs / 1000.0) : std::string("n/d");
    const std::string cap = m_frameCap == 0u ? std::string("livre") : std::to_string(m_frameCap);
    const Vec3 p = c.position();

    const std::string status = m_statusTimer > 0.0f ? "> " + m_status
                             : (m_overlayMode == 0u ? std::string("F1: lista de controles · F2: debug do personagem") : std::string{});
    std::string text = std::format(
        "AGI v{} Playground   {:.0f} FPS   frame {:.2f} ms   CPU {:.2f} + {:.2f} ms (update + render)   GPU {}\n"
        "Física: passo {:.3f} ms x {:.2f}/frame | personagem {:.1f} µs | corpos {} ({} de {} acordados) | pares {} | contatos {}\n"
        "Personagem: {:.2f} m/s (horizontal {:.2f}, vertical {:+.2f}) | no chão: {} | estado: {}\n"
        "  posição ({:.1f}, {:.2f}, {:.1f}) | chão a {:.0f}° | consultas {}/tick | pico {:.1f} m/s{}\n"
        "Câmera: {} | FOV {:.0f}° | sensibilidade {:.2f}x | eixo Y {} | head bob {} | distância {:.2f} m{}\n"
        "Mundo: gravidade {} | tempo {:.2f}x{} | VSync {} | limite de FPS {} | corpos de teste {}/{}\n"
        "{}",
        kEngineVersion, 1000.0 / std::max(frameMs, 1.0e-3), frameMs, updateMs, renderMs, gpu,
        physicsMs, ticksPerFrame, charUs, m_physics.bodyCount(), awake, dynamic, m_physics.lastBroadphaseStats().pairs,
        m_physics.activeManifolds().size(),
        v.length(), planar, vertical, ground, characterMoveStateName(c.moveState()),
        p.x, p.y, p.z, slope, c.debugInfo().sweeps, m_maxSpeedSeen, c.events().crushed ? " | ESMAGADO" : "",
        m_camera.view() == CameraView::FirstPerson ? "1ª pessoa" : "3ª pessoa", math::degrees(pose.fovY),
        m_look.mouseSensitivity / LookSettings{}.mouseSensitivity, m_look.invertMouseY ? "invertido" : "normal",
        m_camera.config().headBob ? "ligado" : "desligado", pose.boomDistance, pose.obstructed ? " (obstruída)" : "",
        kGravityModes[m_gravityMode].name, m_timeScale, m_paused ? " [PAUSADO]" : "",
        device().isVSyncEnabled() ? "ligado" : "desligado", cap, m_level.spawnedCount(), PlaygroundLevel::kMaxSpawned, status);
    if (m_overlayMode == 1u) {
        text +=
            "\n\n"
            "WASD mover · Mouse olhar · Espaço pular · Shift correr · Ctrl/C agachar · V 1ª/3ª pessoa · Q ombro\n"
            "LMB/E empurrar · RMB arremessar · 1 caixa · 2 esfera · 3 pilha · 4 caixa pesada · Scroll distância\n"
            "R respawn · Backspace reiniciar ambiente · G gravidade · F impulso externo · T câmera lenta · P pausa\n"
            "F1 painel · F2 debug · F3 limite FPS · F4 VSync · PgUp/PgDn FOV · +/- sensibilidade · Y inverter · B bob\n"
            "Esc libera o mouse (Esc de novo sai) · Controle: LS mover, RS olhar, A pular, B agachar, LS correr, Y câmera";
    }
    m_overlay.update(text);
    window().setTitle(std::format("AGI v{} Playground | {:.0f} FPS | {} | {:.1f} m/s | {}", kEngineVersion,
                                  1000.0 / std::max(frameMs, 1.0e-3), characterMoveStateName(c.moveState()), v.length(),
                                  m_camera.view() == CameraView::FirstPerson ? "1a pessoa" : "3a pessoa"));
}

} // namespace agi::playground
