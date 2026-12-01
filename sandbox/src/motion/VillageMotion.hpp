#pragma once

// AGI Motion in the village: the player's animated body (third person) and a
// small showcase of characters sharing the same asset. VillageApp only calls
// these hooks; the rules of movement stay in CharacterController and the
// rules of combat in ArcanaGame.

#include "AnimatedCharacter.hpp"

#include "agi/physics/PhysicsWorld.hpp"

#include <array>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace agi::sandbox {

struct VillageMotionOptions {
    std::filesystem::path characterPath{"assets/characters/villager.glb"};
    bool enabled{true};
    bool showcase{true};
    SkinningPath path{SkinningPath::Gpu};
    // M7: the actions' manifest (empty: the character's own .actions file).
    std::filesystem::path actionsPath{};
};

// M7: the actions of the player the body can show, by meaning. The asset maps
// each one to a clip and its windows (CharacterAssetConfig::actions); the
// gameplay says which one is under way, in which phase and how far
// (sandbox/src/motion/CombatPresentation).
enum class PlayerAction : u8 {
    None,
    LightAttack,
    HeavyAttack,
    ArcaneAttack,
    Guard,
    CastRelease, // a spell left the hand (instant)
    CastSustain, // a spell is being held (telekinesis)
    Count
};
inline constexpr usize kPlayerActionCount = static_cast<usize>(PlayerAction::Count);
[[nodiscard]] const char* playerActionName(PlayerAction action) noexcept;

// M7: what the dominant hand holds this frame, in the world: the solid sword
// exactly as it is drawn (its guard and its axis; combat::BladeResolver keeps
// it). The handle is the stretch of the axis behind the guard the hand may
// hold (metres from the guard, negative towards the pommel).
struct HeldPiece {
    bool active{false};
    math::Vec3 guard{};
    math::Vec3 axis{0.0f, 0.0f, 1.0f};
    f32 holdNominal{-0.075f};
    f32 holdMin{-0.17f};
    f32 holdMax{-0.04f};
    f32 handleRadius{0.019f};
};

// What the gameplay's action is this frame (the gameplay's own clock).
struct PlayerActionState {
    PlayerAction       action{PlayerAction::None};
    motion::ActionPhase phase{motion::ActionPhase::None};
    f32                progress{0.0f};
    f32                phaseTime{0.0f};
    u32                instance{0};
};

// What the player's gameplay looks like this frame (all from the controller,
// the camera and the sword; nothing here is decided by the animation).
struct PlayerMotionState {
    math::Vec3 feet{};          // interpolated, as drawn
    math::Vec3 up{0, 1, 0};
    math::Vec3 velocity{};      // the controller's own velocity
    math::Quat bodyFacing{};    // the gameplay's facing (camera body orientation)
    math::Vec3 aim{};           // where the view (and the sword) aims; zero: bodyFacing
    bool grounded{true};
    bool dodging{false};
    f32  dodgeProgress{0.0f};
    bool combat{false};         // the sword is doing something: face where it aims
    bool visible{false};        // third person
    f32  dt{0.0f};              // 0 while a menu pauses the game
    // M6: the ground under each foot (rays from where the feet were drawn last
    // frame). Null physics: flat ground under the capsule.
    const PhysicsWorld* physics{nullptr};
    QueryFilter groundFilter{};
    bool teleported{false};     // a cut: the feet forget where they stood
    // M6, air: the controller's events since the body was last updated.
    bool jumped{false};
    bool landed{false};
    f32  landingSpeed{0.0f};
    // M7: what the hand holds, what is stowed on the body, the action.
    HeldPiece held{};
    bool stowed{false};                 // a carried piece is on the body, in its socket
    std::string_view stowSocket{"back"};
    PlayerActionState action{};
    // What is in the hand, as the asset's actions name it (an action authored
    // for it is chosen over one authored for "any").
    std::string_view equipment{"none"};
};

// M7: the player's equipment as the body shows it this frame (world space).
struct PlayerEquipmentView {
    bool drawn{false};                  // the body is drawn (third person)
    motion::GripResult grip{};          // the dominant hand (state None: it holds nothing)
    // The held piece's frame in the world while the hand holds it: guard and
    // axis are the request's (the solid sword's), the roll about the axis is the hand's.
    math::Quat heldRotation{};
    bool stowed{false};
    math::Vec3 stowOrigin{};            // the piece's guard in its socket
    math::Quat stowRotation{};
};

struct MotionFrameStats {
    f64 animateUs{0.0};   // sampling, blending, hierarchy and palettes, every character
    u32 characters{0};
    u32 failures{0};
};

class VillageMotion {
public:
    // Loads the asset once (kept across scene reloads). False: the capsule stays.
    bool load(GraphicsDevice& device, const VillageMotionOptions& options, std::string* error);
    // The same without a device (tests): the body animates, nothing is drawn.
    bool loadHeadless(const VillageMotionOptions& options, std::string* error);
    [[nodiscard]] bool ready() const noexcept { return m_player != nullptr; }
    // Where a joint of the player's body is in the world, as last updated
    // (the transform that is drawn: feet, up, visual facing, model front).
    [[nodiscard]] bool playerJointWorld(u32 joint, math::Vec3& out) const noexcept;
    [[nodiscard]] const AnimatedCharacter* player() const noexcept { return m_player.get(); }
    // M7: what the body did with the equipment this frame.
    [[nodiscard]] const PlayerEquipmentView& equipment() const noexcept { return m_equipment; }
    // M7: skeleton space <-> world, as the body is drawn this frame.
    [[nodiscard]] math::Vec3 skeletonToWorld(const math::Vec3& p) const noexcept;
    [[nodiscard]] math::Vec3 worldToSkeleton(const math::Vec3& p) const noexcept;
    [[nodiscard]] math::Quat skeletonToWorldRotation() const noexcept;

    // Showcase walkers around `centre`, feet put on the ground by `physics`.
    void placeShowcase(const PhysicsWorld& physics, const QueryFilter& ground, const math::Vec3& centre);

    // Starts a frame: forgets the last frame's draws and timings.
    void beginFrame() noexcept;
    // Returns true when the animated body is what represents the player now.
    bool updatePlayer(const PlayerMotionState& state);
    void updateShowcase(f32 dt, const PhysicsWorld& physics, const QueryFilter& ground);

    // This frame's skinned draws (valid until the next update).
    [[nodiscard]] std::span<const SkinnedDraw> draws();
    [[nodiscard]] const MotionFrameStats& stats() const noexcept { return m_stats; }
    [[nodiscard]] std::string describe() const;
    void setPath(SkinningPath path) noexcept { m_options.path = path; }
    [[nodiscard]] SkinningPath path() const noexcept { return m_options.path; }

private:
    bool loadWith(GraphicsDevice* device, const VillageMotionOptions& options, std::string* error);

    // M6: ground under a point of the player's body, asked by the animator
    // while it builds this frame's pose (a ray from above, as drawn).
    struct GroundProbe final : motion::GroundSampler {
        const PhysicsWorld* physics{nullptr};
        QueryFilter filter{};
        math::Vec3 feet{};
        math::Vec3 up{0, 1, 0};
        math::Quat rotation{};          // world rotation of the model (body facing * model front)
        math::Affine3x4 skeletonRoot{};
        [[nodiscard]] f32 groundHeight(const math::Vec3& skeletonPoint) const noexcept override;
    };

    struct Walker {
        std::unique_ptr<AnimatedCharacter> character;
        math::Vec3 centre{};
        f32 radius{0.0f};
        f32 speed{0.0f};
        f32 angle{0.0f};
        f32 yaw{0.0f};      // standing ones
        Transform world{};
    };

    VillageMotionOptions                  m_options;
    GraphicsDevice*                       m_device{nullptr};
    std::shared_ptr<const CharacterAsset> m_asset;
    std::unique_ptr<AnimatedCharacter>    m_player;
    Transform                             m_playerWorld{};
    math::Vec3                            m_playerForward{0, 0, 1};
    bool                                  m_playerVisible{false};
    f32                                   m_playerSpeed{0.0f};
    // M6: the visual turn (rad/s, critically damped, bounded) and what the
    // animator needs from one frame to the next.
    f32                                   m_turnRate{0.0f};
    math::Vec3                            m_previousVelocity{};
    bool                                  m_havePrevious{false};
    i32                                   m_toe[2]{-1, -1};
    GroundProbe                           m_groundProbe{};
    f32                                   m_holdFacing{0.0f}; // s the facing stays after a dodge
    // M7.
    PlayerEquipmentView                   m_equipment{};
    motion::GripRequest                   m_grip{};
    motion::ActionInput                   m_action{};

    std::vector<Walker>                   m_walkers;
    std::vector<SkinnedDraw>              m_draws;
    MotionFrameStats                      m_stats{};
};

} // namespace agi::sandbox
