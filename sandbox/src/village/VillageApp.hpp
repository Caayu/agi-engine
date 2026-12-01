#pragma once

#include "../arcana/ArcanaGame.hpp"
#include "../arcana/ArcanaVisuals.hpp"
#include "../common/CollisionDebugView.hpp"
#include "../lab/BladeLab.hpp"
#include "../lab/GravityLab.hpp"
#include "../lab/CollisionLab.hpp"
#include "../motion/CombatPresentation.hpp"
#include "../motion/VillageMotion.hpp"
#include "../physics_demo/DemoOverlay.hpp"
#include "VillageAssetBuilder.hpp"
#include "VillageProbe.hpp"
#include "../ui/PlayerUi.hpp"
#include "agi/Engine.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace agi::village {

struct VillageOptions {
    std::string perfCsv{}; // opt-in buffered export of existing instruments; no disk IO in frames
    std::string perfScenario{"walk"};
    u32 perfSeconds{8};
    u32 width{1280}, height{720};
    // Real captures of the executable. A menu opened on the first frame: magic, gravity, favorites,
    // equipment, lab, pause, and with a bench kit in the bag: inventory, armor, legacy. A short script
    // through the real input: absorber (the weapons menu, down to the absorbing sword), hud, progress,
    // pickup (the HUD with an item of the scene under the crosshair: give it a --pose).
    std::string uiPage{};
    std::string uiConfigPath{"build/saves/village_ui.cfg"};
    f32 uiScale{1};
    bool uiCheck{false}; // adversarial input/clock smoke in the real loop
    std::filesystem::path scenePath{};
    bool                  vsync{true};
    bool                  thirdPerson{false};
    bool                  collisionDebug{false}; // start with the collision view (F3) on
    u32                   reloadChecks{0};       // reload the scene this many times at start and compare
    u32                   smokeFrames{0};
    std::string           screenshotPath{};
    // With smokeFrames: instead of the walk, run this scripted Arcana scene
    // through the real input path and stop when it ends (v0.6).
    std::string           arcanaDemo{};
    f32                   demoEndTime{0.0f};     // > 0: stop (and capture) at this simulated time instead
    // Where the bench keys save and load the player's progression (v0.6.3).
    // Empty: build/saves/village_progression.agisave under the working directory.
    std::string           progressionPath{};
    // v0.6.7C-R1: a script played through the real input (VillageProbe.hpp) and
    // where its frame-by-frame measurements are written.
    std::string           scriptPath{};
    std::string           probeLog{};
    std::string           tickLog{};   // v0.6.7C-R2: one row per fixed tick (VillageProbe.hpp, ProbeTick)
    bool                  hasPose{false};
    math::Vec3            posePosition{};
    f32                   poseYawDegrees{0.0f};
    f32                   posePitchDegrees{0.0f};
    // AGI Motion: the player's animated body (third person) and the showcase.
    std::filesystem::path characterPath{};  // empty: assets/characters/villager.glb
    std::filesystem::path characterActions{}; // M7: empty: the character's own .actions
    // M7 diagnostic: draw the frame from a camera looking at the player's right
    // hand (azimuth from the aim, degrees; distance, m). Drawing only: the game's
    // camera, the aim and every rule are what they would be without it.
    bool handCamera{false};
    f32  handCameraAzimuth{90.0f};
    f32  handCameraDistance{0.8f};
    bool                  animatedCharacter{true};
    bool                  motionShowcase{true};
    bool                  cpuSkinning{false};  // scalar reference path instead of the compute kernel
    u32                   captureEvery{0};     // with --screenshot: also write <name>_NNNNN.bmp every N frames
    bool                  d3d12Validation{false}; // Debug Layer + GPU-based validation, errors reported at the end
};

// AGI Nordic Living Village (v0.5.2 Asset Foundation & Living Village; v0.5.3
// playtest fixes and collision debug view; v0.6 Arcana and sword combat, with
// the experimentation yard around the Runestone Circle; v0.6.2 Elements, with
// its own yard north of the circle).
// Loads a 150 x 150 m Nordic settlement from a text-based .scene manifest
// referencing real glTF/GLB 3D assets (Poly Haven CC0, Kenney CC0, and custom
// Nordic architectural GLBs with an accessible Longhouse interior and Arcane
// Runestone Sanctuary).
class VillageApp final : public Application {
public:
    explicit VillageApp(const VillageOptions& options);
    ~VillageApp() override = default;
    // True when --ui-check found a fault, or did not reach its last frame.
    [[nodiscard]] bool uiCheckFailed() const noexcept { return m_checkFailed || (m_options.uiCheck && !m_checkCompleted); }

protected:
    bool onInit() override;
    void onUpdate(f32 dt) override;
    void onRender() override;
    void onResize(u32 width, u32 height) override;
    void onShutdown() override;

private:
    void perfCollect(); // previous completed CPU frame, start-to-start wall cadence
    void perfScript(f32 dt);
    void perfExport(); // after Application's waitIdle, including the GPU tail
    struct PerfFrame {
        u64 submission{};
        f64 seconds{}, wallUs{}, collectUs{}, updateUs{}, renderUs{}, uiBuildUs{}, uiSubmitUs{};
        f64 physicsUs{}, characterUs{}, arcanaUs{};
        u64 ticks{};
        f32 simTime{};
        math::Vec3 feet{};
        bool paused{};
        CpuFrameProfile cpu{};
        CpuFrameMemoryStats heap{};
        RenderStats render{};
        ui::RenderStats ui{};
        PhysicsStepStats physics{};
        UploadArenaStats upload{};
        u32 casts{}, activeMagic{}, fieldBodies{}, width{}, height{};
    };
    struct PerfMemory {
        f64 seconds{}, queryUs{};
        u64 workingSet{}, privateBytes{};
        bool ramValid{};
        GraphicsMemoryStats gpu{};
    };
    static constexpr usize kPerfCapacity = 32768;
    std::vector<PerfFrame> m_perfFrames;
    std::vector<GpuFrameProfile> m_perfGpu;
    std::vector<PerfMemory> m_perfMemory;
    std::chrono::steady_clock::time_point m_perfStart{}, m_perfLast{};
    f64 m_perfElapsed{}, m_perfPhysics{}, m_perfCharacter{}, m_perfArcana{};
    u64 m_perfTicks{};
    i32 m_perfMenuStep{-1};
    bool m_perfFailed{};
    UploadArenaStats m_perfUpload{};
    struct CharacterSnapshot {
        math::Vec3 feet{};
        math::Vec3 velocity{};
        math::Vec3 ownVelocity{};
        math::Vec3 up{0.0f, 1.0f, 0.0f}; // v0.6.7B: the character's, whatever its gravity
        f32        height{1.8f};
        bool       crouching{false};
        bool       grounded{false};
        bool       sprinting{false};
        bool       dodging{false}; // v0.6.7D
        f32        dodge{0.0f};    // 0..1 through the dodge
    };

    struct PreviousBodyPose {
        math::Vec3 position{};
        math::Quat rotation{math::Quat::identity()};
        u32        generation{0};
    };

    [[nodiscard]] std::filesystem::path locateVillageAssetsDir() const;
    void setupInput();
    void handleLaboratory(sandbox::LabAction action);
    void uiCheckScript();
    void uiCaptureScript();
    void probeScript();
    void probeRecord(const CharacterCameraPose& pose);
    void probeTick(const CharacterInput& input, const math::Vec3& upBefore, f32 dt);
    [[nodiscard]] bool uiCaptureScripted() const noexcept { return m_options.uiPage == "hud" || m_options.uiPage == "progress" || m_options.uiPage == "absorber" || m_options.uiPage == "pickup" || m_options.uiPage == "social" || m_options.uiPage.starts_with("blade") || m_options.uiPage.starts_with("gravlab"); }
    void setupPlayerVisuals();
    bool reloadVillageScene(bool resetLook);
    [[nodiscard]] bool checkReloads(u32 count);
    void respawnAt(const math::Vec3& feet, f32 yawDeg, f32 pitchDeg, bool applyLook);

    void handleFrameActions(f32 dt);
    void simulate(f32 frameDt);
    void tick(f32 dt);
    [[nodiscard]] CharacterInput gatherCharacterInput();
    [[nodiscard]] CharacterSnapshot snapshot() const;
    void capturePreviousPoses();
    void syncAndInterpolateDynamicVisuals(f32 alpha);
    // v0.6.6: the Collision Integrity Lab, on a platform of its own away from
    // the village (sandbox/src/lab). The app only builds it, gives its bodies
    // something to be drawn with and calls its tick.
    void buildCollisionLab();
    void buildBladeLab();
    // v0.6.7B: the gravity bench (sandbox/src/lab/GravityLab) and the keys of
    // the player's own gravity, taken by the fixed tick like every command.
    void buildGravityLab();
    void gravityCommands();
    void addCollisionLabVisual(BodyHandle body, const math::Vec4& color, bool castsShadow = true);
    [[nodiscard]] std::shared_ptr<Mesh> collisionLabMesh(const Collider& collider);
    void updateCharacterVisual(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt);

    // v0.6: Arcana and combat. Commands are consumed per fixed tick.
    [[nodiscard]] sandbox::PlayerCommands gatherArcanaCommands();
    [[nodiscard]] sandbox::AimFrame aimFrame() const;
    void updateArcanaVisuals(const CharacterCameraTarget& target, const CharacterCameraPose& pose, f32 dt);
    void arcanaDemoScript();
    void logArcanaDemo() const;
    // v0.6.3: the player's progression to a file and back (bench keys).
    [[nodiscard]] std::filesystem::path progressionFile() const;
    void saveProgression();
    void loadProgression();
    // v0.6.4: what the player carries, wears and knows of its objects, beside the progression file.
    [[nodiscard]] std::filesystem::path inventoryFile() const;
    void saveInventoryFile();
    void loadInventoryFile();
    // v0.6.5: events, what each person knows, property and life states, beside the progression file.
    [[nodiscard]] std::filesystem::path socialFile() const;
    void saveSocialFile();
    void loadSocialFile();
    // The body and the model of an item the player dropped (ArcanaGame asks for it).
    [[nodiscard]] BodyHandle spawnDroppedItem(const sandbox::ItemDrop& drop);

    void pushAimedBody();
    void spawnDynamicArchetypeAtAim(std::string_view archetypeId);
    void cycleGravity();
    void smokeScript();
    bool writeScreenshot();
    bool writeScreenshot(const std::string& path);
    void updateOverlay(f32 dt);
    void resizeOverlay();

    VillageOptions                       m_options{};
    std::filesystem::path                m_assetsDir{};
    std::filesystem::path                m_sceneFilePath{};
    AssetCache                           m_assetCache{};
    SceneManifest                        m_manifest{};
    Scene                                m_scene{};
    PhysicsWorld                         m_physics{};
    std::unique_ptr<CharacterController> m_character;
    CharacterCamera                      m_camera{};
    physics_demo::DemoOverlay            m_overlay{};
    ui::Canvas                          m_uiCanvas;
    ui::Renderer                        m_uiRenderer;
    sandbox::PlayerUi                   m_playerUi;
    sandbox::PlayerCommands             m_labCommands{};
    sandbox::UiInputGate                 m_uiGate;
    bool                                m_uiConsumed{false};
    f64                                 m_uiBuildUs{}, m_uiSubmitUs{};
    f64                                 m_uiBuildTotal{}, m_uiSubmitTotal{};
    f64                                 m_uiGpuTotal{};
    u64                                 m_uiGpuSamples{};
    f32                                 m_checkMana{}, m_checkTime{}, m_checkAge{}, m_checkYaw{};
    math::Vec3                          m_checkPosition{};
    u32                                 m_checkAttack{};
    u64                                 m_checkTicks{};
    u32                                 m_checkWidth{}, m_checkHeight{};
    bool                                m_checkFailed{}, m_checkCompleted{}, m_checkUnfocused{}, m_checkLabLocked{};
    std::string                         m_statusShown;      // the status line the HUD was last given
    f32                                 m_statusSeen{0.0f}; // and what was left of its time then
    std::vector<DynamicVisualLink>       m_dynamicLinks;
    std::vector<SceneBodyInfo>           m_bodyInfos; // what created each body: names for the collision view
    sandbox::CollisionDebugView          m_collisionView{};
    sandbox::ArcanaGame                  m_arcanaGame{m_physics}; // after m_physics: it keeps a reference
    sandbox::ArcanaVisuals               m_arcanaVisuals{};
    VillageProbe                         m_probe{};
    u32                                  m_runtimeSpawnCount{0};

    // Input
    InputMap         m_input{0, 0};
    Gamepad          m_gamepad{0};
    LookSettings     m_look{};
    GamepadDeadzones m_deadzones{};
    bool             m_crouchToggled{false};
    bool             m_sprintToggled{false};
    bool             m_swallowClick{false};
    bool             m_gameplayInput{false}; // this frame's clicks and keys are for the game (cursor captured)
    f32              m_holdWheel{0.0f};      // wheel turned while holding a body, not yet given to a tick

    // Scripted Arcana scene (--arcana-demo)
    usize m_demoNext{0};
    bool  m_demoDone{false};
    struct DemoRelease {
        f32  time{0.0f};
        u16  code{0};
        bool mouse{false};
    };
    std::vector<DemoRelease> m_demoReleases;

    // Simulation clock
    f32  m_accumulator{0.0f};
    f32  m_simTime{0.0f};
    f32  m_timeScale{1.0f};
    bool m_paused{false};
    u32  m_ticksThisFrame{0};
    u32  m_gravityMode{0};
    CharacterSnapshot             m_previous{};
    CharacterSnapshot             m_current{};
    std::vector<PreviousBodyPose> m_previousPoses;

    // Player representation & UI
    std::shared_ptr<Mesh> m_cubeMesh;
    std::shared_ptr<Mesh> m_capsuleMesh;
    std::shared_ptr<Mesh> m_sphereMesh; // radius 0.5
    sandbox::CollisionLab m_collisionLab{};
    // v0.6.7A: the blade bench, the station the laboratory goes to next, and
    // what the sword did there (for --ui-check).
    sandbox::BladeLab     m_bladeLab{};
    u32                   m_bladeStation{0};
    u32                   m_bladeStops{0};      // cuts that ended on something, since the start
    u32                   m_bladeStrikes{0};    // bodies struck, since the start
    // v0.6.7B: the gravity bench, the station the laboratory goes to next,
    // how long ago the player was last there (where a fall out of the world
    // sends it back to), and what --ui-check measured there.
    sandbox::GravityLab   m_gravityLab{};
    u32                   m_gravityStation{0};
    f32                   m_gravityBenchAge{1.0e9f};
    math::Vec3            m_checkGravityStart{};
    f32                   m_checkGravityYaw{0.0f};
    f32                   m_checkGravityTurn{0.0f};  // largest turn of the view in one frame, radians
    math::Vec3            m_checkGravityLook{};
    bool                  m_checkGravityAir{false};
    u32                   m_checkBladeStops{0};
    u32                   m_checkBladeStrikes{0};
    f32                   m_checkBladeDepth{0.0f};
    bool                  m_checkBladeGaveWay{false};
    std::vector<BodyHandle> m_checkScratch;
    std::vector<std::shared_ptr<Mesh>> m_labMeshes; // capsules and hulls of the bench, in the order it makes them
    usize                              m_labMeshCursor{0};
    sandbox::VillageMotion m_motion;
    EntityHandle          m_bodyEntity{};
    EntityHandle          m_visorEntity{};
    EntityHandle          m_reticleEntity{};
    f32                   m_visualHeight{1.8f};
    bool                  m_motionCut{true};   // AGI Motion M6: a teleport since the body was last drawn
    sandbox::CombatPresentation m_combatShow{}; // AGI Motion M7: combat and equipment as the body shows them
    sandbox::CombatFrame  m_combatFrame{};      // M7: this frame's (what the body and the sword are drawn from)
    bool                  m_motionJumped{false};       // M6: a jump took off since the body was last updated
    bool                  m_motionLanded{false};       // M6: touched the ground since then
    f32                   m_motionLandingSpeed{0.0f};  // M6: fastest of those touches, m/s
    u32                   m_overlayMode{2};
    math::Vec3            m_renderFeet{};
    f32                   m_renderAlpha{1.0f}; // how far into the tick this frame is drawn

    // Metrics
    std::chrono::steady_clock::time_point m_frameStart{};
    u32  m_frameCap{0};
    u32  m_frameCounter{0};
    f64  m_updateUs{0.0};
    f64  m_renderUs{0.0};
    f64  m_physicsUsAccum{0.0};
    f64  m_characterUsAccum{0.0};
    f64  m_arcanaUsAccum{0.0};
    f64  m_frameUsAccum{0.0};
    f64  m_updateUsAccum{0.0};
    f64  m_renderUsAccum{0.0};
    u32  m_framesAccum{0};
    u32  m_ticksAccum{0};
    f64  m_gpuUs{-1.0};
    f32  m_overlayTimer{0.0f};
    f32  m_maxSpeedSeen{0.0f};
    f64  m_totalPhysicsUs{0.0};
    f64  m_totalCharacterUs{0.0};
    f64  m_totalArcanaUs{0.0};
    u64  m_totalTicks{0};
    std::string m_status{"WASD caminhar · M magia · X armas · Esc pausa · F10 laboratório"};
    f32  m_statusTimer{7.0f};
};

} // namespace agi::village
