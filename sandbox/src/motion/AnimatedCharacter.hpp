#pragma once

// AGI Motion in the game: one immutable CharacterAsset per file (skinned
// data, GPU mesh, textures, the measured locomotion set), shared by every
// AnimatedCharacter that uses it; an AnimatedCharacter is one character's
// animator, palette and GPU instance. Movement is the gameplay's: update()
// takes the controller's speed, the draw takes the controller's position.
// Headless (no device) works for tests: the animation runs, nothing is drawn.

#include "agi/assets/GltfSkinnedModel.hpp"
#include "agi/motion/ActionManifest.hpp"
#include "agi/motion/CharacterAnimator.hpp"
#include "agi/renderer/SkinnedMesh.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace agi {
class GraphicsDevice;
}

namespace agi::sandbox {

struct CharacterAssetConfig {
    std::string idleClip{"Idle_Loop"};
    std::vector<std::string> gaitClips{"Walk_Loop", "Jog_Loop", "Run_Loop", "Sprint_Loop"};
    // Clips that travel another way than forward (backward, sideways), played
    // while the facing is held by the aim. Optional: missing ones are skipped.
    std::vector<std::string> strafeClips{"Walk_Bwd_Loop", "Walk_Left_Loop", "Walk_Right_Loop", "Jog_Bwd_Loop",
                                         "Jog_Left_Loop", "Jog_Right_Loop", "Run_Bwd_Loop", "Run_Left_Loop",
                                         "Run_Right_Loop"};
    // Joints of the procedural layers (warp, lean, feet), game_engine names.
    std::string rootJoint{"Root"};
    std::string pelvisJoint{"pelvis"};
    std::vector<std::string> spineJoints{"spine_01", "spine_02", "spine_03"};
    std::vector<std::string> legJoints{"thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r"};
    // Optional: a clip shown by the gameplay's dodge progress. Empty in the
    // village: the UAL roll lasts 1.47 s and the dodge 0.32 s (see the docs);
    // the animator's procedural dodge shows instead.
    std::string dodgeClip{};
    // M6, optional: captured jumps (CMU), each measured by analyseJump. The
    // running one and its mirror take off from opposite feet.
    std::string jumpStandClip{"Jump_Stand"};
    std::vector<std::string> jumpRunClips{"Jump_Run", "Jump_Run_Mirror"};
    // Contact joint of each foot, first name found (game_engine, Rigify/UAL,
    // Mixamo-like). The toe, not the ankle: it stays on the ground until the
    // foot leaves it, so its backward slide is the gait's ground speed.
    std::vector<std::string> leftFoot{"ball_l", "DEF-toe.L", "LeftToeBase", "mixamorig:LeftToeBase", "foot_l", "DEF-foot.L"};
    std::vector<std::string> rightFoot{"ball_r", "DEF-toe.R", "RightToeBase", "mixamorig:RightToeBase", "foot_r", "DEF-foot.R"};

    // ---- M7: equipment and actions ------------------------------------------
    // The dominant hand's chain (clavicle, upper arm, forearm, wrist) and the
    // finger joints its hold is measured from (index, middle, little finger,
    // thumb, first phalanges). Any missing: the hand holds nothing.
    std::vector<std::string> handJoints{"clavicle_r", "upperarm_r", "lowerarm_r", "hand_r"};
    std::vector<std::string> handMeasure{"index_01_r", "middle_01_r", "pinky_01_r", "thumb_01_r"};
    // The phalanges that close on a grip (index, middle, ring, little; three each).
    std::vector<std::string> gripFingers{"index_01_r",  "index_02_r",  "index_03_r",  "middle_01_r", "middle_02_r", "middle_03_r",
                                         "ring_01_r",   "ring_02_r",   "ring_03_r",   "pinky_01_r",  "pinky_02_r",  "pinky_03_r"};
    // Which way the elbow goes when the animation's says nothing (character frame).
    math::Vec3 elbowHint{0.35f, -1.0f, -0.25f};
    // A clip whose dominant hand is closed on a grip (its fingers are used).
    // Optional: without it the fingers keep the animation's.
    std::string gripClip{"Sword_Idle"};
    f32 gripClipTime{0.0f};
    // Regions of the body, as subtrees of these joints (masks of the layers).
    std::string upperBodyRoot{"spine_01"};                   // the trunk and everything above it
    std::vector<std::string> armRoots{"clavicle_l", "clavicle_r"};
    std::string offArmRoot{"clavicle_l"};                   // the arm that does not hold
    std::vector<std::string> torsoJoints{"spine_01", "spine_02", "spine_03", "neck_01", "head"};
    std::string dominantHandRoot{"hand_r"};
    // Places for equipment on the body, written in the character's frame
    // (+X right, +Y up, +Z front) relative to the joint as it stands in the
    // bind pose, so they can be authored without knowing the rig's bone axes.
    // axis: where the piece points (a blade: guard to tip); across: its width.
    struct SocketSpec {
        std::string name;
        std::string joint;
        math::Vec3 position{};
        math::Vec3 axis{0.0f, -1.0f, 0.0f};
        math::Vec3 across{1.0f, 0.0f, 0.0f};
    };
    // A long blade across the back: the guard over the right shoulder blade,
    // the tip down by the left hip (the sword is 1.35 m of blade: at the hip
    // its tip would be in the ground).
    std::vector<SocketSpec> sockets{{"back", "spine_03", {0.15f, 0.34f, -0.17f}, {-0.22f, -0.97f, -0.05f}, {0.0f, 0.0f, -1.0f}}};
    // The skeleton family of this asset: a clip authored on another rig is refused.
    std::string rigName{"game_engine"};
    // The actions (agi/motion/ActionManifest.hpp). Empty: the asset's own
    // file with the extension .actions, if there is one.
    std::filesystem::path actionsPath{};
};

struct GaitReport {
    std::string  name;
    motion::GaitAnalysis analysis;
};

class CharacterAsset {
public:
    // device == nullptr: CPU only (tests). Fails with a message on any clip,
    // joint or upload problem; never half-built.
    [[nodiscard]] static std::shared_ptr<const CharacterAsset> load(GraphicsDevice* device,
                                                                   const std::filesystem::path& path,
                                                                   const CharacterAssetConfig& config,
                                                                   std::string* error);

    const SkinnedModelData&             data() const noexcept { return m_data; }
    const motion::LocomotionSet&        locomotion() const noexcept { return m_set; }
    // M7: actions, masks, the dominant hand (valid() false: no grip, no actions).
    const motion::ActionSet&            actions() const noexcept { return m_actions; }
    // A socket by name (null if the asset has none of that name).
    const motion::Socket*               socket(std::string_view name) const noexcept;
    // An action by its meaning (CharacterAssetConfig::actions), kNoAction if none.
    u16                                 actionIndex(std::string_view name) const noexcept;
    // The same for what is in the hand: the action authored for that
    // equipment, else the one authored for any.
    u16                                 actionIndex(std::string_view name, std::string_view equipment) const noexcept;
    // What the manifest said of each action (index = action id), and why it
    // was refused if it was (empty: accepted or none).
    std::span<const motion::ActionClipSpec> actionSpecs() const noexcept { return m_actionSpecs; }
    const std::string&                  actionsError() const noexcept { return m_actionsError; }
    // Rotation part of the skeleton's root transform (a plain rotation: checked at load).
    const math::Quat&                   skeletonRootRotation() const noexcept { return m_rootRotation; }
    const SkinnedMesh*                  gpuMesh() const noexcept { return m_gpu.get(); }
    std::span<const Material>           materials() const noexcept { return m_materials; }
    std::span<const GaitReport>         gaits() const noexcept { return m_gaits; }
    f32                                 height() const noexcept { return m_height; }
    // Turns the model's own front (found by analyseGait) onto the character's
    // +Z, the front the gameplay uses. Identity for a glTF that faces +Z.
    const math::Quat&                   modelToCharacter() const noexcept { return m_modelToCharacter; }
    u64                                 gpuBytes() const noexcept;

private:
    SkinnedModelData                    m_data;
    motion::LocomotionSet               m_set;
    std::unique_ptr<SkinnedMesh>        m_gpu;
    std::vector<std::shared_ptr<Texture2D>> m_textures;
    std::vector<Material>               m_materials;
    std::vector<GaitReport>             m_gaits;
    f32                                 m_height{0.0f};
    math::Quat                          m_modelToCharacter{};
    // M7.
    motion::ActionSet                   m_actions;
    std::vector<motion::JointMask>      m_masks;   // fixed once built: m_actions points into it
    std::vector<std::pair<std::string, motion::Socket>> m_sockets;
    std::vector<std::string>            m_actionNames; // index = action id
    std::vector<motion::ActionClipSpec> m_actionSpecs; // index = action id
    std::string                         m_actionsError;
    math::Quat                          m_rootRotation{};
};

class AnimatedCharacter {
public:
    AnimatedCharacter(std::shared_ptr<const CharacterAsset> asset, GraphicsDevice* device);

    // Animation of this frame from the gameplay's state; palette and bounds follow.
    bool update(const motion::AnimatorInput& input) noexcept;

    // This frame's draw. path Gpu needs a device given at construction.
    [[nodiscard]] SkinnedDraw draw(const Transform& world, SkinningPath path, bool castsShadow = true);

    [[nodiscard]] const motion::CharacterAnimator& animator() const noexcept { return m_animator; }
    [[nodiscard]] std::span<const math::Affine3x4> palette() const noexcept { return m_palette; }
    [[nodiscard]] const motion::SkinBounds& bounds() const noexcept { return m_bounds; }
    [[nodiscard]] const CharacterAsset& asset() const noexcept { return *m_asset; }
    [[nodiscard]] bool gpuReady() const noexcept { return m_instance && m_instance->valid(); }
    [[nodiscard]] usize cpuBytes() const noexcept;

private:
    std::shared_ptr<const CharacterAsset> m_asset;
    motion::CharacterAnimator             m_animator;
    std::vector<math::Affine3x4>          m_palette;
    motion::SkinBounds                    m_bounds;
    std::unique_ptr<SkinnedMeshInstance>  m_instance;
    bool                                  m_paletteValid{false};
};

} // namespace agi::sandbox
