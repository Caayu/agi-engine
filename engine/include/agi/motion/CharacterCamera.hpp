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
    // Back out after an obstruction (v0.6.7D): critically damped, rad/s.
    // It leaves from rest and arrives without overshoot (about 0.6 s at 8),
    // so a boom that has just come in does not spring straight back out and
    // a corner swept past does not pump the camera in and out. It was an
    // exponential at 5/s until v0.6.7C-R2: fastest in its first frame.
    f32 distanceRecoveryRate{8.0f};
    // Something thin crossing the line from the pivot to a camera that is
    // itself in the open (a post, a lantern, a beam swept past) is let be for
    // up to occlusionTolerance seconds before the boom comes in, so the view
    // does not jump in and out for it (v0.6.7D). Only when what is in the way
    // is at most thinOccluder deep along the line and the camera's own sphere
    // touches nothing: a wall, or a camera swung into anything, comes in at
    // once, in the same frame, as always. 0: everything at once.
    f32 occlusionTolerance{0.12f};
    f32 thinOccluder{0.45f};
    f32 hideCharacterDistance{0.75f};          // closer than this the body would fill the view
    f32 bodyTurnRate{11.0f};                   // rad/s: the body turns towards its motion

    // Both.
    f32 viewBlendTime{0.28f};                  // seconds to move between the two views
    f32 sprintFovKick{math::radians(3.0f)};    // widening while sprinting; 0 disables
    f32 fovRate{7.0f};

    // The view's guard (v0.6.7C-R1). The near plane of the view is a
    // rectangle `nearPlane` ahead of the eye; its corners are further from
    // the eye than that (0.17 m at 66 degrees and 16:9, 0.26 m at 100). A
    // sphere about the eye that holds the whole rectangle is kept clear of
    // what is solid: the eye is never taken further from the character's own
    // room (a point on the capsule's axis, where nothing solid can be) than
    // that sphere can go. So no wall is cut by the near plane wherever the
    // player looks, in a frame, without easing: the eye is where it can be.
    // The application sets nearPlane and aspectRatio to those of the camera
    // it draws with. The sphere is never larger than the capsule allows
    // (radius - 2 cm): past about 110 degrees at 16:9 the corners are outside it.
    //
    // What the guard takes from the eye it takes at once, when it must; but
    // it looks where the character will be `viewGuardLookAhead` from now, and
    // if the eye will have to be lower there it starts down now, at
    // `viewGuardLowerSpeed`: running under a beam the eyes dip, they do not
    // jump. They come back up at `viewGuardRaiseSpeed`.
    bool viewGuard{true};
    f32  nearPlane{0.1f};
    f32  aspectRatio{16.0f / 9.0f};
    f32  viewGuardMargin{0.01f};                // m added to the sphere
    f32  viewGuardLookAhead{0.12f};             // s
    f32  viewGuardLowerSpeed{4.0f};             // m/s
    f32  viewGuardRaiseSpeed{1.5f};             // m/s
    // The view follows the body's up, it is not bolted to it (v0.6.7C-R2).
    // When the character's up turns (its gravity changed), the view's own
    // frame is carried towards it by the shortest way, no faster than
    // viewTurnMaxRate and reaching and leaving that rate with no more than
    // viewTurnAcceleration: the horizon rolls over, it does not snap. This is
    // the automatic part of the view only. What the player asks with the
    // mouse or the stick is an angle of that frame and is applied whole in the
    // frame it is asked in. A rate of 0: bolted, as until v0.6.7C-R1.
    f32  viewTurnMaxRate{math::radians(360.0f)};        // rad/s
    f32  viewTurnAcceleration{math::radians(2400.0f)};  // rad/s^2

    // A dodge seen from the eyes (v0.6.7D): in first person they dip by up
    // to dodgeEyeDip and the view widens by up to dodgeFovKick, both as the
    // sine of how far into the dodge (nothing steps in or out). Neither
    // touches the aim: it is taken from the body, not from the camera. In
    // third person the body keeps facing where it faced (a step aside or
    // back, not a turn to run), and the rig trails the dash by dodgeTrail of
    // each frame's motion, caught up within a few tenths of a second (about
    // 0.3 m at the peak of the default dodge). 0 turns each one off.
    f32  dodgeEyeDip{0.06f};
    f32  dodgeFovKick{math::radians(2.0f)};
    f32  dodgeTrail{0.20f};
    f32  dodgeTrailRate{16.0f}; // rad/s, critically damped catch-up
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
    // The capsule the character is now (v0.6.7C-R1): the room it has, which
    // the view's guard starts from. The defaults are the standing character's.
    f32        height{1.80f};
    f32        radius{0.35f};
    // v0.6.7D: in a dodge, and how far through it (0..1, interpolated).
    bool       dodging{false};
    f32        dodge{0.0f};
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
    // The frame yaw, pitch and bodyYaw are angles of (v0.6.7B): its Y axis is
    // the character's up, its Z axis where yaw 0 looks. The identity while
    // the character stands upright in the world.
    math::Quat frame{math::Quat::identity()};
    math::Vec3 up{0.0f, 1.0f, 0.0f};
};

// First- and third-person camera for a character (v0.5). One look direction
// (yaw, pitch) is shared by both views, so switching keeps where the player
// is looking and the movement basis; only the eye point moves, blended over a
// short time. The body orientation is separate: in third person it follows
// the motion, not the camera.
//
// Runs per rendered frame, not per tick: look input is applied at once and
// the position comes from the interpolated character, so neither the fixed
// timestep nor the frame rate shows up as jitter.
//
// Up is the character's (v0.6.7B), whatever it is: yaw and pitch are angles
// of a frame whose Y axis is target.up. When up turns, the frame is carried
// with it by the shortest rotation that takes the old up to the new one, and
// yaw and pitch are not touched. So the view turns with the body and with
// nothing else: turning the mouse to the right is turning to the right of
// whoever stands there, on a floor, a wall or a ceiling; pitch is limited
// against the character's own up, so no direction of gravity is a pole of the
// view; and nothing is recomputed from a world axis, so nothing flips when up
// passes through one. Back upright in the world, the turn the frame gathered
// on the way (carrying a frame round a loop turns it) is folded into the yaw
// and the frame is the identity again: with +Y up the camera is, value for
// value, the one of v0.5.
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
    // Movement basis on the ground plane, from the yaw only. World space: on
    // the plane across the character's up as of the last update().
    [[nodiscard]] math::Vec3 moveForward() const noexcept;
    [[nodiscard]] math::Vec3 moveRight() const noexcept;
    [[nodiscard]] math::Vec3 lookDirection() const noexcept;
    // The frame the angles are measured in, and its Y axis (see the class).
    [[nodiscard]] const math::Quat& frame() const noexcept { return m_frame; }
    [[nodiscard]] math::Vec3 up() const noexcept;
    // Orientation of something upright in the frame that faces where the view
    // points (the yaw alone), and of the character's body (bodyYaw).
    [[nodiscard]] math::Quat heading() const noexcept;
    [[nodiscard]] math::Quat bodyOrientation() const noexcept;

    void addDistance(f32 delta) noexcept;
    void toggleShoulder() noexcept { m_shoulderSide = -m_shoulderSide; }

    // Drops all smoothing: the next update starts from the target as given
    // (teleport, respawn, first frame). The frame starts again too, from the
    // world's by the shortest rotation to the target's up.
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
    [[nodiscard]] math::Vec3 toWorld(const math::Vec3& local) const noexcept { return m_upright ? local : m_frame.rotate(local); }
    void carryFrame(const math::Vec3& up) noexcept;
    // Where the view's up is after `dt` on its way to the body's (viewTurnMaxRate, viewTurnAcceleration).
    [[nodiscard]] math::Vec3 followUp(const math::Vec3& bodyUp, f32 dt, bool atOnce) noexcept;

    CharacterCameraConfig m_config;
    CameraView            m_view{CameraView::FirstPerson};
    f32                   m_yaw{0.0f};
    f32                   m_pitch{0.0f};
    math::Quat            m_frame{math::Quat::identity()};
    bool                  m_upright{true};      // m_frame is the identity: up is the world's +Y
    // v0.6.7C-R2: the up the view has (its frame's Y), on its way to the
    // body's; how fast it is turning; and the body's own up, as last given.
    math::Vec3            m_viewUp{0.0f, 1.0f, 0.0f};
    f32                   m_viewTurnSpeed{0.0f};
    math::Vec3            m_bodyUp{0.0f, 1.0f, 0.0f};
    f32                   m_distance{3.6f};     // wanted boom length
    f32                   m_boom{1.0f};         // fraction of the wanted boom in use (obstruction, recovery)
    f32                   m_boomSpeed{0.0f};    // v0.6.7D: of the fraction, while it eases back out (1/s)
    f32                   m_occluded{0.0f};     // v0.6.7D: s a thin thing has been let stand in the line
    math::Vec3            m_trail{};            // v0.6.7D: how far the third-person rig trails a dodge
    math::Vec3            m_trailSpeed{};
    math::Vec3            m_lastFeet{};
    bool                  m_hasLastFeet{false};
    f32                   m_shoulderSide{1.0f};
    f32                   m_shoulderBlend{1.0f};
    f32                   m_blend{0.0f};
    f32                   m_eyeHeight{1.64f};
    f32        m_eyeDrop{0.0f};   // m the view's guard holds the eye below where it is wanted (v0.6.7C-R1)
    f32        m_pivotDrop{0.0f}; // and the third-person pivot
    f32                   m_bobPhase{0.0f};
    f32                   m_bobWeight{0.0f};
    f32                   m_fovKick{0.0f};
    f32                   m_bodyYaw{0.0f};
    bool                  m_snap{true};
    CharacterCameraPose   m_pose{};
};

} // namespace agi
