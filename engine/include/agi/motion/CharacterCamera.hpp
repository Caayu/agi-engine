#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include "agi/scene/Camera.hpp"

namespace agi {

enum class CameraView : u8 { FirstPerson, ThirdPerson };

struct CharacterCameraConfig {
    // Look limits, shared by both views (positive pitch looks down).
    f32 minPitch{math::radians(-85.0f)};
    f32 maxPitch{math::radians(85.0f)};

    // First person.
    f32  firstPersonFov{math::radians(66.0f)}; // vertical (about 98 degrees across at 16:9)
    f32  standingEyeHeight{1.64f};             // above the feet
    f32  crouchingEyeHeight{0.98f};
    f32  eyeHeightRate{12.0f};                 // 1/s: how fast the eyes follow a posture change
    bool headBob{true};
    f32  headBobVertical{0.018f};              // metres at walking speed
    f32  headBobLateral{0.010f};
    f32  headBobStride{2.6f};                  // metres walked per full sway (two steps)

    // Third person: the camera orbits a pivot at head height, set off to one
    // shoulder, and stays out of walls.
    f32 thirdPersonFov{math::radians(56.0f)};
    f32 distance{3.6f};
    f32 minDistance{1.2f};
    f32 maxDistance{9.0f};
    f32 pivotAboveEyes{0.12f};
    f32 shoulderOffset{0.55f};                 // to the side of the pivot
    f32 collisionRadius{0.18f};
    f32 collisionMargin{0.04f};
    f32 distanceRecoveryRate{5.0f};            // 1/s: easing back out after an obstruction
    f32 hideCharacterDistance{0.75f};          // closer than this the body would fill the view
    f32 bodyTurnRate{11.0f};                   // rad/s: the body turns towards its motion

    // Both.
    f32 viewBlendTime{0.28f};                  // seconds to move between the two views
    f32 sprintFovKick{math::radians(3.0f)};    // widening while sprinting; 0 disables
    f32 fovRate{7.0f};
};

// The character as it should be drawn in this frame. The caller interpolates
// between fixed ticks (and adds the step smoothing offset) before passing it.
struct CharacterCameraTarget {
    math::Vec3 feetPosition{};
    math::Vec3 up{0.0f, 1.0f, 0.0f};
    math::Vec3 velocity{};  // the character's own motion (relative to the ground it stands on)
    bool       crouching{false};
    bool       grounded{true};
    bool       sprinting{false};
};

struct CharacterCameraPose {
    math::Vec3 position{};
    f32        yaw{0.0f};
    f32        pitch{0.0f};
    f32        fovY{math::radians(66.0f)};
    f32        bodyYaw{0.0f};          // facing of the character's body
    f32        boomDistance{0.0f};     // distance actually used behind the pivot
    f32        viewBlend{0.0f};        // 0 first person, 1 third person
    bool       characterVisible{false};
    bool       obstructed{false};      // the boom is shortened by geometry
};

// First- and third-person camera for a character (v0.5). One look direction
// (yaw, pitch) is shared by both views, so switching keeps where the player
// is looking and the movement basis; only the eye point moves, blended over a
// short time. The body orientation is separate: in third person it follows
// the motion, not the camera.
//
// Runs per rendered frame, not per tick: look input is applied at once and
// the position comes from the interpolated character, so neither the fixed
// timestep nor the frame rate shows up as jitter. World up is +Y for the
// view orientation (the Camera convention); the eye offset follows target.up.
class CharacterCamera {
public:
    explicit CharacterCamera(const CharacterCameraConfig& config = {}) : m_config(config), m_distance(config.distance) {}

    void setView(CameraView view) noexcept { m_view = view; }
    void toggleView() noexcept { m_view = (m_view == CameraView::FirstPerson) ? CameraView::ThirdPerson : CameraView::FirstPerson; }
    [[nodiscard]] CameraView view() const noexcept { return m_view; }

    // Radians; positive yaw turns right, positive pitch looks down.
    void addLook(f32 yawDelta, f32 pitchDelta) noexcept;
    void setLook(f32 yaw, f32 pitch) noexcept;
    [[nodiscard]] f32 yaw() const noexcept { return m_yaw; }
    [[nodiscard]] f32 pitch() const noexcept { return m_pitch; }
    // Movement basis on the ground plane, from the yaw only.
    [[nodiscard]] math::Vec3 moveForward() const noexcept;
    [[nodiscard]] math::Vec3 moveRight() const noexcept;
    [[nodiscard]] math::Vec3 lookDirection() const noexcept;

    void addDistance(f32 delta) noexcept;
    void toggleShoulder() noexcept { m_shoulderSide = -m_shoulderSide; }

    // Drops all smoothing: the next update starts from the target as given
    // (teleport, respawn, first frame).
    void snap() noexcept { m_snap = true; }

    // Advances the camera by one frame. `filter` selects what the boom
    // collides with (normally the character's own static + kinematic filter).
    const CharacterCameraPose& update(const CharacterCameraTarget& target, const PhysicsWorld& world, const QueryFilter& filter,
                                      f32 frameDt);
    [[nodiscard]] const CharacterCameraPose& pose() const noexcept { return m_pose; }
    void apply(Camera& camera) const noexcept;

    [[nodiscard]] CharacterCameraConfig& config() noexcept { return m_config; }
    [[nodiscard]] const CharacterCameraConfig& config() const noexcept { return m_config; }

private:
    CharacterCameraConfig m_config;
    CameraView            m_view{CameraView::FirstPerson};
    f32                   m_yaw{0.0f};
    f32                   m_pitch{0.0f};
    f32                   m_distance{3.6f};     // wanted boom length
    f32                   m_boom{1.0f};         // fraction of the wanted boom in use (obstruction, recovery)
    f32                   m_shoulderSide{1.0f};
    f32                   m_shoulderBlend{1.0f};
    f32                   m_blend{0.0f};
    f32                   m_eyeHeight{1.64f};
    f32                   m_bobPhase{0.0f};
    f32                   m_bobWeight{0.0f};
    f32                   m_fovKick{0.0f};
    f32                   m_bodyYaw{0.0f};
    bool                  m_snap{true};
    CharacterCameraPose   m_pose{};
};

} // namespace agi
