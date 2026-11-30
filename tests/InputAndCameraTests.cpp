// v0.5 tests for the action layer (InputMap, dead zones, look math, focus
// loss, buffering) and for the first/third-person CharacterCamera (posture,
// view blend, boom collision and recovery, frame-rate independence).
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

namespace {

using namespace agi;
using math::Vec2;
using math::Vec3;

int g_failures = 0;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

// ---------------------------------------------------------------------------
void testDeadzones() {
    // Inside the dead zone nothing; at its edge still nothing (no jump);
    // full deflection is full; direction is kept.
    AGI_EXPECT(applyRadialDeadzone({0.1f, 0.1f}, 0.24f).length() == 0.0f);
    AGI_EXPECT(applyRadialDeadzone({0.24f, 0.0f}, 0.24f).length() == 0.0f);
    AGI_EXPECT(applyRadialDeadzone({0.2401f, 0.0f}, 0.24f).x < 1.0e-3f);
    AGI_EXPECT(near(applyRadialDeadzone({1.0f, 0.0f}, 0.24f).x, 1.0f, 1.0e-6f));
    AGI_EXPECT(near(applyRadialDeadzone({0.0f, -1.0f}, 0.24f).y, -1.0f, 1.0e-6f));
    const Vec2 diagonal = applyRadialDeadzone({0.5f, 0.5f}, 0.2f);
    AGI_EXPECT(near(diagonal.x, diagonal.y, 1.0e-6f) && diagonal.x > 0.0f);
    AGI_EXPECT(applyRadialDeadzone({1.0f, 1.0f}, 0.2f).length() <= 1.0f + 1.0e-6f); // corners of a square gate
    // Monotonic along a ray.
    f32 previous = 0.0f;
    bool monotonic = true;
    for (int i = 0; i <= 100; ++i) {
        const f32 v = applyRadialDeadzone({static_cast<f32>(i) / 100.0f, 0.0f}, 0.24f).x;
        monotonic &= v >= previous;
        previous = v;
    }
    AGI_EXPECT(monotonic);
    AGI_EXPECT(applyAxisDeadzone(0.1f, 0.12f) == 0.0f && near(applyAxisDeadzone(1.0f, 0.12f), 1.0f, 1.0e-6f));
    AGI_EXPECT(applyAxisDeadzone(-0.5f, 0.12f) < 0.0f);
    AGI_EXPECT(applyRadialDeadzone({std::numeric_limits<f32>::quiet_NaN(), 0.0f}, 0.2f).length() == 0.0f);

    GamepadState raw{};
    raw.connected = true;
    raw.axes[static_cast<usize>(GamepadAxis::LeftX)]       = 0.1f;
    raw.axes[static_cast<usize>(GamepadAxis::RightY)]      = 0.9f;
    raw.axes[static_cast<usize>(GamepadAxis::LeftTrigger)] = 0.05f;
    raw.setButton(GamepadButton::A, true);
    const GamepadState shaped = shapeGamepadState(raw, {});
    AGI_EXPECT(shaped.axis(GamepadAxis::LeftX) == 0.0f && shaped.axis(GamepadAxis::RightY) > 0.8f);
    AGI_EXPECT(shaped.axis(GamepadAxis::LeftTrigger) == 0.0f && shaped.isDown(GamepadButton::A) && !shaped.isDown(GamepadButton::B));
    raw.connected = false;
    AGI_EXPECT(!shapeGamepadState(raw, {}).isDown(GamepadButton::A)); // a lost pad holds nothing
}

enum Action : u16 { Jump, Interact, ActionCount };
enum Axis : u16 { MoveX, MoveY, LookX, Zoom, AxisCount };

void testInputMap() {
    InputSystem input;
    GamepadState pad{};
    pad.connected = true;
    InputMap map{ActionCount, AxisCount};
    AGI_EXPECT(map.bindAction(Jump, ButtonBinding::key(Key::Space)));
    AGI_EXPECT(map.bindAction(Jump, ButtonBinding::pad(GamepadButton::A)));
    AGI_EXPECT(map.bindAction(Interact, ButtonBinding::padAxis(GamepadAxis::RightTrigger, 0.5f)));
    AGI_EXPECT(map.bindAction(Interact, ButtonBinding::mouse(MouseButton::Left)));
    AGI_EXPECT(map.bindAxis(MoveX, AxisBinding::keys(Key::A, Key::D)));
    AGI_EXPECT(map.bindAxis(MoveX, AxisBinding::padAxis(GamepadAxis::LeftX)));
    AGI_EXPECT(map.bindAxis(MoveY, AxisBinding::keys(Key::S, Key::W)));
    AGI_EXPECT(map.bindAxis(LookX, AxisBinding::mouseX()));
    AGI_EXPECT(map.bindAxis(Zoom, AxisBinding::mouseWheel(-0.5f)));
    AGI_EXPECT(!map.bindAction(ActionCount, ButtonBinding::key(Key::Q))); // unknown id
    AGI_EXPECT(map.actionBindings(Jump).size() == 2u && map.axisBindings(MoveX).size() == 2u);

    auto frame = [&](f32 dt = 1.0f / 60.0f, bool enabled = true) { map.update(input, pad, dt, enabled); input.beginFrame(); };

    // Keyboard edge: pressed once, held, released once.
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    frame();
    AGI_EXPECT(map.isDown(Jump) && map.wasPressed(Jump) && !map.wasReleased(Jump) && !map.lastInputWasGamepad());
    frame();
    AGI_EXPECT(map.isDown(Jump) && !map.wasPressed(Jump));
    input.onKeyStateChanged(static_cast<u16>(Key::Space), false);
    frame();
    AGI_EXPECT(!map.isDown(Jump) && map.wasReleased(Jump));
    // The same action from the pad; holding both and releasing one keeps it down.
    pad.setButton(GamepadButton::A, true);
    frame();
    AGI_EXPECT(map.wasPressed(Jump) && map.lastInputWasGamepad());
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    frame();
    AGI_EXPECT(map.isDown(Jump) && !map.wasPressed(Jump));
    pad.setButton(GamepadButton::A, false);
    frame();
    AGI_EXPECT(map.isDown(Jump) && !map.wasReleased(Jump));
    input.onKeyStateChanged(static_cast<u16>(Key::Space), false);
    frame();
    AGI_EXPECT(map.wasReleased(Jump));

    // Buffering: a press is delivered once, within its window only.
    (void)map.consumePress(Jump, 10.0f); // drop the presses above
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    frame();
    input.onKeyStateChanged(static_cast<u16>(Key::Space), false);
    frame(0.05f);
    AGI_EXPECT(map.consumePress(Jump, 0.12f));
    AGI_EXPECT(!map.consumePress(Jump, 0.12f)); // consumed
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    frame();
    input.onKeyStateChanged(static_cast<u16>(Key::Space), false);
    frame(0.2f);
    AGI_EXPECT(!map.consumePress(Jump, 0.12f)); // too old
    AGI_EXPECT(!map.consumePress(Jump, 10.0f)); // and gone, not kept for later

    // Analog trigger as a button, and mouse button.
    pad.axes[static_cast<usize>(GamepadAxis::RightTrigger)] = 0.4f;
    frame();
    AGI_EXPECT(!map.isDown(Interact));
    pad.axes[static_cast<usize>(GamepadAxis::RightTrigger)] = 0.8f;
    frame();
    AGI_EXPECT(map.wasPressed(Interact));
    pad.axes[static_cast<usize>(GamepadAxis::RightTrigger)] = 0.0f;
    input.onMouseButtonChanged(MouseButton::Left, true);
    frame();
    AGI_EXPECT(map.isDown(Interact) && !map.wasPressed(Interact)); // one source took over from the other
    input.onMouseButtonChanged(MouseButton::Left, false);
    frame();

    // Axes: keys, stick, both (clamped), mouse motion and wheel as deltas.
    input.onKeyStateChanged(static_cast<u16>(Key::D), true);
    input.onKeyStateChanged(static_cast<u16>(Key::W), true);
    frame();
    AGI_EXPECT(map.axis(MoveX) == 1.0f && map.axis(MoveY) == 1.0f);
    pad.axes[static_cast<usize>(GamepadAxis::LeftX)] = 0.7f;
    frame();
    AGI_EXPECT(map.axis(MoveX) == 1.0f);
    input.onKeyStateChanged(static_cast<u16>(Key::D), false);
    input.onKeyStateChanged(static_cast<u16>(Key::A), true);
    frame();
    AGI_EXPECT(near(map.axis(MoveX), -0.3f, 1.0e-6f));
    input.onKeyStateChanged(static_cast<u16>(Key::A), false);
    input.onKeyStateChanged(static_cast<u16>(Key::W), false);
    pad.axes[static_cast<usize>(GamepadAxis::LeftX)] = 0.0f;
    input.onMouseMoved(100.0f, 100.0f); // first sample only sets the position
    input.onMouseMoved(112.0f, 95.0f);
    input.onMouseWheel(2.0f);
    frame();
    AGI_EXPECT(map.axisDelta(LookX) == 12.0f && map.axisDelta(Zoom) == -1.0f && map.axis(MoveX) == 0.0f);
    frame();
    AGI_EXPECT(map.axisDelta(LookX) == 0.0f && map.axisDelta(Zoom) == 0.0f); // deltas do not persist

    // Raw mouse motion is used only while the cursor is captured.
    input.onRawMouseMoved(40.0f, 0.0f);
    AGI_EXPECT(input.rawMouseDelta().x == 0.0f);
    input.setRelativeMouse(true);
    input.onRawMouseMoved(40.0f, -3.0f);
    input.onMouseMoved(500.0f, 500.0f); // cursor motion is ignored for look while captured
    input.onMouseMoved(900.0f, 500.0f);
    frame();
    AGI_EXPECT(map.axisDelta(LookX) == 40.0f);
    input.setRelativeMouse(false);

    // Focus loss: everything is released, with a release edge.
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    input.onKeyStateChanged(static_cast<u16>(Key::W), true);
    frame();
    AGI_EXPECT(map.isDown(Jump) && map.axis(MoveY) == 1.0f);
    input.resetAll();
    input.onFocusChanged(false);
    frame();
    AGI_EXPECT(!map.isDown(Jump) && map.wasReleased(Jump) && map.axis(MoveY) == 0.0f && !input.hasFocus());
    // Disabled (a menu, an uncaptured cursor): same, whatever the devices say.
    input.onFocusChanged(true);
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    input.onKeyStateChanged(static_cast<u16>(Key::W), true);
    frame();
    frame(1.0f / 60.0f, false);
    AGI_EXPECT(!map.isDown(Jump) && map.wasReleased(Jump) && map.axis(MoveY) == 0.0f);
    frame(1.0f / 60.0f, true);
    AGI_EXPECT(map.isDown(Jump) && map.wasPressed(Jump)); // still held when control returns
    input.onKeyStateChanged(static_cast<u16>(Key::Space), false);
    input.onKeyStateChanged(static_cast<u16>(Key::W), false);
    frame();

    // Remapping is replacing data.
    map.clearAction(Jump);
    AGI_EXPECT(map.bindAction(Jump, ButtonBinding::key(Key::J)));
    input.onKeyStateChanged(static_cast<u16>(Key::Space), true);
    frame();
    AGI_EXPECT(!map.isDown(Jump));
    input.onKeyStateChanged(static_cast<u16>(Key::J), true);
    frame();
    AGI_EXPECT(map.wasPressed(Jump));
    for (int i = 0; i < 3; ++i) AGI_EXPECT(map.bindAction(Jump, ButtonBinding::key(Key::K)));
    AGI_EXPECT(!map.bindAction(Jump, ButtonBinding::key(Key::L))); // four bindings per action
}

void testLookMath() {
    LookSettings s{};
    s.mouseSensitivity = 0.002f;
    // Mouse: counts times sensitivity, independent of the frame time.
    const Vec2 a = computeLookDelta({100.0f, -50.0f}, {0.0f, 0.0f}, s, 1.0f / 30.0f);
    const Vec2 b = computeLookDelta({100.0f, -50.0f}, {0.0f, 0.0f}, s, 1.0f / 240.0f);
    AGI_EXPECT(near(a.x, 0.2f, 1.0e-6f) && near(a.y, -0.1f, 1.0e-6f) && a.x == b.x && a.y == b.y);
    s.invertMouseY = true;
    AGI_EXPECT(near(computeLookDelta({0.0f, -50.0f}, {0.0f, 0.0f}, s, 0.016f).y, 0.1f, 1.0e-6f));
    s.invertMouseY = false;
    // Stick: a rate. Two half frames turn as much as one whole frame.
    const Vec2 whole = computeLookDelta({0.0f, 0.0f}, {1.0f, 0.0f}, s, 1.0f / 60.0f);
    const Vec2 half  = computeLookDelta({0.0f, 0.0f}, {1.0f, 0.0f}, s, 1.0f / 120.0f);
    AGI_EXPECT(near(whole.x, s.padYawSpeed / 60.0f, 1.0e-6f) && near(2.0f * half.x, whole.x, 1.0e-6f));
    // Stick up looks up (negative pitch) unless inverted.
    AGI_EXPECT(computeLookDelta({0.0f, 0.0f}, {0.0f, 1.0f}, s, 0.016f).y < 0.0f);
    s.invertPadY = true;
    AGI_EXPECT(computeLookDelta({0.0f, 0.0f}, {0.0f, 1.0f}, s, 0.016f).y > 0.0f);
    s.invertPadY = false;
    // The response curve gives fine control near the centre and stays monotonic.
    const f32 small = computeLookDelta({0.0f, 0.0f}, {0.3f, 0.0f}, s, 1.0f).x;
    AGI_EXPECT(small < 0.3f * s.padYawSpeed && small > 0.0f);
    f32 previous = 0.0f;
    bool monotonic = true;
    for (int i = 1; i <= 20; ++i) {
        const f32 v = computeLookDelta({0.0f, 0.0f}, {static_cast<f32>(i) / 20.0f, 0.0f}, s, 1.0f).x;
        monotonic &= v > previous;
        previous = v;
    }
    AGI_EXPECT(monotonic);
    const Vec2 none = computeLookDelta({0.0f, 0.0f}, {0.0f, 0.0f}, s, 0.016f);
    AGI_EXPECT(none.x == 0.0f && none.y == 0.0f);
    const Vec2 bad = computeLookDelta({std::numeric_limits<f32>::quiet_NaN(), 0.0f}, {0.0f, 0.0f}, s, 0.016f);
    AGI_EXPECT(bad.x == 0.0f && bad.y == 0.0f);
}

// ---------------------------------------------------------------------------
CharacterCameraConfig plainConfig() {
    CharacterCameraConfig c{};
    c.headBob       = false;
    c.sprintFovKick = 0.0f;
    return c;
}

void testFirstPersonCamera() {
    PhysicsWorld world{};
    CharacterCamera cam{plainConfig()};
    const CharacterCameraConfig& cfg = cam.config();
    CharacterCameraTarget target{};
    target.feetPosition = {2.0f, 1.0f, -3.0f};
    const QueryFilter filter{};
    const CharacterCameraPose& pose = cam.update(target, world, filter, 1.0f / 60.0f);
    AGI_EXPECT(near(pose.position.x, 2.0f, 1.0e-6f) && near(pose.position.y, 1.0f + cfg.standingEyeHeight, 1.0e-6f) && near(pose.position.z, -3.0f, 1.0e-6f));
    AGI_EXPECT(!pose.characterVisible && pose.viewBlend == 0.0f && near(pose.fovY, cfg.firstPersonFov, 1.0e-6f));

    // Yaw and pitch are independent; pitch is clamped, yaw wraps.
    cam.addLook(0.5f, 0.0f);
    AGI_EXPECT(near(cam.yaw(), 0.5f, 1.0e-6f) && cam.pitch() == 0.0f);
    cam.addLook(0.0f, 0.3f);
    AGI_EXPECT(near(cam.yaw(), 0.5f, 1.0e-6f) && near(cam.pitch(), 0.3f, 1.0e-6f));
    cam.addLook(0.0f, 10.0f);
    AGI_EXPECT(near(cam.pitch(), cfg.maxPitch, 1.0e-6f));
    cam.addLook(0.0f, -20.0f);
    AGI_EXPECT(near(cam.pitch(), cfg.minPitch, 1.0e-6f));
    cam.addLook(10.0f, 0.0f);
    AGI_EXPECT(std::fabs(cam.yaw()) <= math::kPi + 1.0e-5f);
    cam.addLook(std::numeric_limits<f32>::quiet_NaN(), 0.0f);
    AGI_EXPECT(std::isfinite(cam.yaw()));
    // The movement basis is horizontal, orthonormal and matches the Camera.
    cam.setLook(0.7f, 0.4f);
    const Vec3 f = cam.moveForward(), r = cam.moveRight();
    AGI_EXPECT(f.y == 0.0f && r.y == 0.0f && near(f.length(), 1.0f, 1.0e-6f) && near(Vec3::dot(f, r), 0.0f, 1.0e-6f));
    Camera engineCamera;
    cam.update(target, world, filter, 1.0f / 60.0f);
    cam.apply(engineCamera);
    AGI_EXPECT((engineCamera.forward() - cam.lookDirection()).length() < 1.0e-5f);
    AGI_EXPECT((engineCamera.right() - r).length() < 1.0e-5f);

    // Crouching lowers the eyes smoothly: monotonic, no overshoot, and the
    // same curve whatever the frame rate.
    cam.setLook(0.0f, 0.0f);
    target.crouching = true;
    f32 last = cam.update(target, world, filter, 1.0e-4f).position.y;
    bool smooth = true;
    f32 largestStep = 0.0f;
    for (int i = 0; i < 120; ++i) {
        const f32 y = cam.update(target, world, filter, 1.0f / 120.0f).position.y;
        smooth &= y <= last + 1.0e-6f && y >= 1.0f + cfg.crouchingEyeHeight - 1.0e-4f;
        largestStep = std::max(largestStep, last - y);
        last = y;
    }
    AGI_EXPECT(smooth && largestStep < 0.08f);
    AGI_EXPECT(near(last, 1.0f + cfg.crouchingEyeHeight, 1.0e-3f));
    CharacterCamera slow{plainConfig()}, fast{plainConfig()};
    CharacterCameraTarget t2{};
    slow.update(t2, world, filter, 0.01f);
    fast.update(t2, world, filter, 0.01f);
    t2.crouching = true;
    for (int i = 0; i < 6; ++i) slow.update(t2, world, filter, 1.0f / 30.0f);
    for (int i = 0; i < 48; ++i) fast.update(t2, world, filter, 1.0f / 240.0f);
    AGI_EXPECT(near(slow.pose().position.y, fast.pose().position.y, 1.0e-4f));

    // Fixed-timestep jitter: the caller interpolates the feet, the camera
    // adds nothing of its own. With a target gliding at constant speed and
    // uneven frame times the eye keeps the same offset from the feet.
    CharacterCamera glide{plainConfig()};
    CharacterCameraTarget moving{};
    moving.velocity = {3.0f, 0.0f, 4.0f};
    f32 worst = 0.0f;
    f32 time = 0.0f;
    for (int i = 0; i < 400; ++i) {
        const f32 dt = (i % 3 == 0) ? 1.0f / 144.0f : ((i % 3 == 1) ? 1.0f / 37.0f : 1.0f / 61.0f);
        time += dt;
        moving.feetPosition = moving.velocity * time;
        const Vec3 offset = glide.update(moving, world, filter, dt).position - moving.feetPosition;
        worst = std::max(worst, (offset - Vec3{0.0f, cfg.standingEyeHeight, 0.0f}).length());
    }
    AGI_EXPECT(worst < 1.0e-4f);

    // Head bob is small, and absent in the air or when disabled.
    CharacterCameraConfig bobCfg{};
    CharacterCamera bob{bobCfg};
    CharacterCameraTarget walker{};
    walker.velocity = {0.0f, 0.0f, 4.6f};
    f32 sway = 0.0f;
    for (int i = 0; i < 600; ++i) {
        walker.feetPosition = walker.velocity * (static_cast<f32>(i) / 120.0f);
        const Vec3 offset = bob.update(walker, world, filter, 1.0f / 120.0f).position - walker.feetPosition;
        sway = std::max(sway, (offset - Vec3{0.0f, bobCfg.standingEyeHeight, 0.0f}).length());
    }
    AGI_EXPECT(sway > 0.005f && sway < 0.035f);
    walker.grounded = false;
    for (int i = 0; i < 240; ++i) bob.update(walker, world, filter, 1.0f / 120.0f);
    const Vec3 airborne = bob.pose().position - walker.feetPosition;
    AGI_EXPECT((airborne - Vec3{0.0f, bobCfg.standingEyeHeight, 0.0f}).length() < 1.0e-3f);
}

void testThirdPersonCamera() {
    PhysicsWorld world{};
    world.createBody(BodyType::Static, Collider::makeBox({40.0f, 0.5f, 40.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    CharacterCamera cam{plainConfig()};
    const CharacterCameraConfig cfg = cam.config();
    CharacterCameraTarget target{};
    QueryFilter filter{};
    filter.bodyTypes = kQueryStatic | kQueryKinematic;
    cam.setLook(0.4f, 0.25f);
    cam.update(target, world, filter, 1.0f / 60.0f);
    const Vec3 firstPerson = cam.pose().position;

    // Switching views: look direction untouched, the eye travels a continuous path.
    cam.toggleView();
    AGI_EXPECT(cam.view() == CameraView::ThirdPerson);
    Vec3 last = firstPerson;
    f32 largestJump = 0.0f;
    for (int i = 0; i < 120; ++i) {
        const Vec3 p = cam.update(target, world, filter, 1.0f / 120.0f).position;
        largestJump  = std::max(largestJump, (p - last).length());
        last         = p;
    }
    AGI_EXPECT(largestJump < 0.2f); // 3.7 m in 0.28 s, eased: at most 1.5x the mean speed, 16 cm per 1/120 s
    AGI_EXPECT(near(cam.yaw(), 0.4f, 1.0e-6f) && near(cam.pitch(), 0.25f, 1.0e-6f));
    const CharacterCameraPose tp = cam.pose();
    AGI_EXPECT(tp.viewBlend == 1.0f && tp.characterVisible && !tp.obstructed);
    AGI_EXPECT(near(tp.fovY, cfg.thirdPersonFov, 1.0e-5f));
    // Over the shoulder: behind the pivot along the view, offset to the right.
    const Vec3 pivot = target.feetPosition + Vec3{0.0f, cfg.standingEyeHeight + cfg.pivotAboveEyes, 0.0f};
    const Vec3 expected = pivot + cam.moveRight() * cfg.shoulderOffset - cam.lookDirection() * cfg.distance;
    AGI_EXPECT((tp.position - expected).length() < 0.01f);
    AGI_EXPECT(near(tp.boomDistance, cfg.distance, 0.01f));
    // The other shoulder, and a different distance.
    cam.toggleShoulder();
    for (int i = 0; i < 120; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT((cam.pose().position - (pivot - cam.moveRight() * cfg.shoulderOffset - cam.lookDirection() * cfg.distance)).length() < 0.01f);
    cam.toggleShoulder();
    cam.addDistance(100.0f);
    for (int i = 0; i < 240; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(near(cam.pose().boomDistance, cfg.maxDistance, 0.02f));
    cam.addDistance(-100.0f);
    for (int i = 0; i < 240; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(near(cam.pose().boomDistance, cfg.minDistance, 0.02f));
    cam.addDistance(cfg.distance - cfg.minDistance);

    // The body faces its motion, not the camera, and turns at a bounded rate.
    target.velocity = {-4.0f, 0.0f, 0.0f};
    cam.update(target, world, filter, 1.0f / 120.0f);
    const f32 firstTurn = std::fabs(cam.pose().bodyYaw - 0.4f);
    AGI_EXPECT(firstTurn > 0.0f && firstTurn <= cfg.bodyTurnRate / 120.0f + 1.0e-5f);
    for (int i = 0; i < 240; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(near(std::fabs(cam.pose().bodyYaw), 0.5f * math::kPi, 1.0e-3f) && cam.pose().bodyYaw < 0.0f);
    AGI_EXPECT(near(cam.yaw(), 0.4f, 1.0e-6f)); // the view did not turn with it
    target.velocity = {};

    // A wall behind the character: the camera comes in at once and never
    // ends up inside or beyond it.
    cam.setLook(0.0f, 0.1f); // looking along +z: the boom points to -z
    for (int i = 0; i < 240; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    const BodyHandle wall = world.createBody(BodyType::Static, Collider::makeBox({6.0f, 4.0f, 0.5f}), PhysicsMaterial::stone(),
                                             {0.0f, 4.0f, -2.0f}); // face at z = -1.5
    const CharacterCameraPose blocked = cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(blocked.obstructed);
    AGI_EXPECT(blocked.position.z > -1.5f + cfg.collisionRadius); // in front of the wall, in the same frame
    AGI_EXPECT(blocked.boomDistance < 1.5f);
    // Very close to a wall the boom is too short to show the body: hidden.
    world.teleportBody(wall, {0.0f, 4.0f, -0.9f}, math::Quat::identity()); // face at z = -0.4
    const CharacterCameraPose close = cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(close.boomDistance < cfg.hideCharacterDistance && !close.characterVisible);
    AGI_EXPECT(close.position.z > -0.4f + cfg.collisionRadius);
    // Wall gone: the distance comes back smoothly, not in one frame.
    world.removeBody(wall);
    f32 previous = close.boomDistance;
    bool monotonic = true;
    f32 firstStep = 0.0f;
    for (int i = 0; i < 360; ++i) {
        const f32 boom = cam.update(target, world, filter, 1.0f / 120.0f).boomDistance;
        monotonic &= boom >= previous - 1.0e-6f;
        if (i == 0) firstStep = boom - previous;
        previous = boom;
    }
    AGI_EXPECT(monotonic && firstStep < 0.25f && firstStep > 0.0f);
    AGI_EXPECT(near(previous, cfg.distance, 0.02f) && !cam.pose().obstructed);

    // A pillar beside the character does not let the shoulder point through.
    world.createBody(BodyType::Static, Collider::makeBox({0.3f, 3.0f, 0.3f}), PhysicsMaterial::stone(), {0.75f, 3.0f, 0.0f});
    const CharacterCameraPose shouldered = cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT(shouldered.obstructed && shouldered.position.x < 0.45f - cfg.collisionRadius + 1.0e-3f);

    // Back to first person: the eye point again, look direction unchanged.
    cam.setLook(0.4f, 0.25f);
    cam.toggleView();
    for (int i = 0; i < 120; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT((cam.pose().position - firstPerson).length() < 1.0e-4f && !cam.pose().characterVisible);
    AGI_EXPECT(near(cam.yaw(), 0.4f, 1.0e-6f) && near(cam.pitch(), 0.25f, 1.0e-6f));

    // snap(): a teleported character is not chased across the map.
    cam.toggleView();
    for (int i = 0; i < 120; ++i) cam.update(target, world, filter, 1.0f / 120.0f);
    target.feetPosition = {30.0f, 0.0f, 30.0f};
    cam.snap();
    const CharacterCameraPose jumped = cam.update(target, world, filter, 1.0f / 120.0f);
    AGI_EXPECT((jumped.position - target.feetPosition).length() < cfg.distance + 2.5f);
}

} // namespace

// v0.6.7D: the boom of the third person, between not clipping and not
// jumping. A thin thing crossing the line to a camera that is in the open is
// let stand for occlusionTolerance; anything thick, or a camera that touches
// something, comes in in the same frame; the way back out leaves from rest
// and never overshoots, so a thing that flickers in the line does not pump
// the camera in and out.
void testThirdPersonBoomComfort() {
    PhysicsWorld world{};
    world.createBody(BodyType::Static, Collider::makeBox({40.0f, 0.5f, 40.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    CharacterCamera cam{plainConfig()};
    const CharacterCameraConfig cfg = cam.config();
    CharacterCameraTarget target{};
    QueryFilter filter{};
    filter.bodyTypes = kQueryStatic | kQueryKinematic;
    constexpr f32 dt = 1.0f / 120.0f;
    cam.toggleView();
    cam.setLook(0.0f, 0.1f); // the boom points to -z, through x = shoulder offset
    for (int i = 0; i < 240; ++i) cam.update(target, world, filter, dt);
    AGI_EXPECT(near(cam.pose().boomDistance, cfg.distance, 1.0e-3f));
    const Vec3 open = cam.pose().position;

    // A post 16 cm thick crosses the line and is gone in 8 frames: the camera does not move.
    const Vec3 onLine = Vec3{cfg.shoulderOffset, cfg.standingEyeHeight + cfg.pivotAboveEyes, 0.0f} - cam.lookDirection() * 1.8f;
    BodyHandle post   = world.createBody(BodyType::Static, Collider::makeBox({0.08f, 3.0f, 0.08f}), PhysicsMaterial::wood(),
                                         {onLine.x, 3.0f, onLine.z});
    f32 largest = 0.0f;
    for (int i = 0; i < 8; ++i) {
        cam.update(target, world, filter, dt);
        largest = std::max(largest, (cam.pose().position - open).length());
        AGI_EXPECT(cam.pose().obstructed);
    }
    AGI_EXPECT(largest < 1.0e-5f);
    world.removeBody(post);
    for (int i = 0; i < 8; ++i) cam.update(target, world, filter, dt);
    AGI_EXPECT((cam.pose().position - open).length() < 1.0e-5f);

    // The same post left standing: in front of it once the tolerance has run out.
    post = world.createBody(BodyType::Static, Collider::makeBox({0.08f, 3.0f, 0.08f}), PhysicsMaterial::wood(), {onLine.x, 3.0f, onLine.z});
    int framesHeld = 0;
    while (cam.update(target, world, filter, dt).boomDistance > 2.0f && framesHeld < 100) ++framesHeld;
    AGI_EXPECT(framesHeld >= static_cast<int>(cfg.occlusionTolerance / dt) - 1 && framesHeld <= static_cast<int>(cfg.occlusionTolerance / dt) + 1);
    AGI_EXPECT(cam.pose().boomDistance < 1.8f - cfg.collisionRadius);
    // Gone: back out from rest, never past where it may be, in about 0.6 s.
    world.removeBody(post);
    f32 previous   = cam.pose().boomDistance;
    f32 firstStep  = -1.0f;
    bool monotonic = true;
    f32 most       = 0.0f;
    for (int i = 0; i < 120; ++i) {
        const f32 boom = cam.update(target, world, filter, dt).boomDistance;
        if (firstStep < 0.0f) firstStep = boom - previous;
        monotonic &= boom >= previous - 1.0e-6f;
        most     = std::max(most, boom);
        previous = boom;
    }
    AGI_EXPECT(firstStep > 0.0f && firstStep < 0.01f);
    AGI_EXPECT(monotonic && most <= cfg.distance + 1.0e-4f && near(previous, cfg.distance, 0.05f));

    // A wall a metre deep: in front of it in the same frame, as always.
    for (int i = 0; i < 120; ++i) cam.update(target, world, filter, dt);
    const BodyHandle wall = world.createBody(BodyType::Static, Collider::makeBox({3.0f, 4.0f, 0.5f}), PhysicsMaterial::stone(), {0.0f, 4.0f, -2.0f});
    AGI_EXPECT(cam.update(target, world, filter, dt).position.z > -1.5f + cfg.collisionRadius);
    // It flickers in and out of the line every other frame: the camera does not pump.
    f32 widest = 0.0f;
    f32 last   = cam.pose().boomDistance;
    for (int i = 0; i < 60; ++i) {
        world.teleportBody(wall, (i % 2 == 0) ? Vec3{0.0f, 4.0f, 30.0f} : Vec3{0.0f, 4.0f, -2.0f}, math::Quat::identity());
        const f32 boom = cam.update(target, world, filter, dt).boomDistance;
        widest = std::max(widest, std::fabs(boom - last));
        last   = boom;
    }
    AGI_EXPECT(widest < 0.01f); // an exponential return at 5/s moved about 0.1 m in each clear frame
    world.removeBody(wall);
    for (int i = 0; i < 240; ++i) cam.update(target, world, filter, dt);

    // Something where the camera is (it swung into it): in front of it in the same frame.
    const Vec3 at = cam.pose().position;
    world.createBody(BodyType::Static, Collider::makeBox({0.4f, 0.4f, 0.4f}), PhysicsMaterial::stone(), at);
    const CharacterCameraPose inside = cam.update(target, world, filter, dt);
    AGI_EXPECT(inside.boomDistance < cfg.distance - 0.4f && inside.position.z > at.z + 0.4f);
}

int main() {
    testDeadzones();
    testInputMap();
    testLookMath();
    testFirstPersonCamera();
    testThirdPersonCamera();
    testThirdPersonBoomComfort();
    if (g_failures != 0) {
        std::cerr << g_failures << " input/camera test failure(s)\n";
        return 1;
    }
    std::cout << "All input and camera tests passed.\n";
    return 0;
}
