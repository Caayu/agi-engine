#pragma once

// AGI Motion in the village: the player's animated body (third person) and a
// small showcase of characters sharing the same asset. VillageApp only calls
// these hooks; the rules of movement stay in CharacterController and the
// rules of combat in ArcanaGame.

#include "AnimatedCharacter.hpp"

#include "agi/physics/PhysicsWorld.hpp"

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
};

// What the player's gameplay looks like this frame (all from the controller,
// the camera and the sword; nothing here is decided by the animation).
struct PlayerMotionState {
    math::Vec3 feet{};          // interpolated, as drawn
    math::Vec3 up{0, 1, 0};
    math::Vec3 velocity{};      // the controller's own velocity
    math::Quat bodyFacing{};    // the gameplay's facing (camera body orientation)
    bool grounded{true};
    bool dodging{false};
    f32  dodgeProgress{0.0f};
    bool combat{false};         // the sword is doing something: face where it aims
    bool visible{false};        // third person
    f32  dt{0.0f};              // 0 while a menu pauses the game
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
    [[nodiscard]] bool ready() const noexcept { return m_player != nullptr; }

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
    std::vector<Walker>                   m_walkers;
    std::vector<SkinnedDraw>              m_draws;
    MotionFrameStats                      m_stats{};
};

} // namespace agi::sandbox
