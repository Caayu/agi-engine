#pragma once

#include "../physics_demo/DemoOverlay.hpp"
#include "PlaygroundLevel.hpp"
#include "agi/Engine.hpp"
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace agi::playground {

struct PlaygroundOptions {
    bool        vsync{true};
    bool        thirdPerson{false};
    u32         smokeFrames{0};  // > 0: play a scripted run for this many frames and exit
    std::string screenshotPath;  // with smokeFrames: write the last frame as a BMP
    // With smokeFrames: instead of the scripted run, hold a paused first-person
    // view from this point (inspection shots of the level).
    bool        hasPose{false};
    math::Vec3  posePosition{};
    f32         poseYawDegrees{0.0f};
    f32         posePitchDegrees{0.0f};
};

// AGI Playground (v0.5): the playable test ground of the engine. A character
// (CharacterController) walks a level built from boxes and spheres, seen
// through a first/third-person CharacterCamera, driven by InputMap actions
// from keyboard, mouse and gamepad.
//
// The simulation runs on the physics fixed tick (120 Hz); every rendered
// frame interpolates the character and the moving bodies between the last
// two ticks, so motion is the same at any frame rate and shows no stepping.
class PlaygroundApp final : public Application {
public:
    explicit PlaygroundApp(const PlaygroundOptions& options);
    ~PlaygroundApp() override = default;

protected:
    bool onInit() override;
    void onUpdate(f32 dt) override;
    void onRender() override;
    void onResize(u32 width, u32 height) override;
    void onShutdown() override;

private:
    // What the renderer needs of the character at the end of a tick.
    struct CharacterSnapshot {
        math::Vec3 feet{};       // with the step smoothing offset applied
        math::Vec3 velocity{};    // world
        math::Vec3 ownVelocity{}; // relative to the ground it stands on
        f32        height{1.8f};
        f32        groundYaw{0.0f}; // rotation the ground has given the character so far
        bool       crouching{false};
        bool       grounded{false};
        bool       sprinting{false};
    };
    struct PreviousPose {
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
        u32        generation{0};
    };

    void setupInput();
    void setupScene();
    void rebuildLevel();
    void syncLevelEntities();
    void respawn(bool resetLook);

    void handleFrameActions(f32 dt);
    void simulate(f32 frameDt);
    void tick(f32 dt);
    [[nodiscard]] CharacterInput gatherCharacterInput();
    [[nodiscard]] CharacterSnapshot snapshot() const;
    void capturePreviousPoses();
    void applyInterpolatedPoses(f32 alpha);
    void updateCharacterVisual(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt);

    void pushAimedBody();
    void throwBall();
    void spawnAtAim(int kind);
    void cycleGravity();
    void smokeScript();
    bool writeScreenshot();

    void debugBegin() noexcept { m_lineCount = 0; }
    void debugLine(const math::Vec3& a, const math::Vec3& b, const math::Vec4& color, f32 thickness = 0.012f);
    void debugCircle(const math::Vec3& center, const math::Vec3& axisA, const math::Vec3& axisB, f32 radius, const math::Vec4& color);
    void debugCapsule(const math::Vec3& feet, f32 height, f32 radius, const math::Vec4& color, bool outline);
    void debugEnd();
    void drawDebug(const CharacterCameraTarget& target);
    void updateOverlay(f32 dt);

    PlaygroundOptions m_options;
    Scene             m_scene{};
    PhysicsWorld      m_physics{};
    PlaygroundLevel   m_level{};
    std::unique_ptr<CharacterController> m_character;
    CharacterCamera   m_camera{};
    physics_demo::DemoOverlay m_overlay{};

    // Input
    InputMap         m_input{0, 0};
    Gamepad          m_gamepad{0};
    LookSettings     m_look{};
    GamepadDeadzones m_deadzones{};
    bool             m_crouchToggled{false};
    bool             m_sprintToggled{false};
    bool             m_swallowClick{false}; // the click that captured the cursor is not an action

    // Simulation clock
    f32  m_accumulator{0.0f};
    f32  m_simTime{0.0f};
    f32  m_timeScale{1.0f};
    bool m_paused{false};
    u32  m_ticksThisFrame{0};
    u32  m_gravityMode{0};
    f32  m_groundYaw{0.0f};         // total yaw given by rotating ground
    f32  m_groundYawRendered{0.0f}; // part of it already applied to the camera
    CharacterSnapshot m_previous{};
    CharacterSnapshot m_current{};
    std::vector<PreviousPose> m_previousPoses; // per body slot

    // Drawing
    std::shared_ptr<Mesh> m_cubeMesh;
    std::shared_ptr<Mesh> m_sphereMesh;
    std::shared_ptr<Mesh> m_capsuleMesh;
    EntityHandle m_bodyEntity{};
    EntityHandle m_visorEntity{};
    EntityHandle m_reticleEntity{};
    f32          m_visualHeight{1.8f};
    std::vector<EntityHandle> m_lines;
    usize        m_lineCount{0};
    usize        m_linesShown{0};
    bool         m_debugDraw{false};
    u32          m_overlayMode{0};  // 0 compact metrics, 1 metrics + controls, 2 hidden
    math::Vec3   m_pushFrom{};
    math::Vec3   m_pushTo{};
    f32          m_pushTimer{0.0f};
    math::Vec3   m_renderFeet{};

    // Frame pacing and metrics
    std::chrono::steady_clock::time_point m_frameStart{};
    u32  m_frameCap{0};       // 0: uncapped (VSync decides)
    u32  m_frameCounter{0};
    f64  m_updateUs{0.0};
    f64  m_renderUs{0.0};
    f64  m_physicsUsAccum{0.0};
    f64  m_characterUsAccum{0.0};
    f64  m_frameUsAccum{0.0};
    f64  m_updateUsAccum{0.0};
    f64  m_renderUsAccum{0.0};
    u32  m_framesAccum{0};
    u32  m_ticksAccum{0};
    f64  m_gpuUs{-1.0};
    f32  m_overlayTimer{0.0f};
    f32  m_maxSpeedSeen{0.0f};
    f64  m_totalPhysicsUs{0.0};   // whole run, for the smoke summary
    f64  m_totalCharacterUs{0.0};
    u64  m_totalTicks{0};
    std::string m_status{"clique na janela para capturar o mouse"};
    f32  m_statusTimer{6.0f};
};

} // namespace agi::playground
