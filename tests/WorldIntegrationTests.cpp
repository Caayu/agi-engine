// v0.6.7C-R1 — gravity, the sword, the view and the village together.
//
// The same ArcanaGame the executable runs (VillageYardHarness.hpp), ticked in
// the executable's order, and what a player's recording of 2026-11-30 showed
// going wrong where each system met the next.
//
//   frame       the sword is asked for where the character IS when its tick
//               ends: eyes, up, aim and shoulder of one moment. Until now the
//               late half of the tick used the eye offset and the aim of
//               before the character turned; the error is measured while
//               gravity changes fast, at 60, 120 and 240 ticks per second
//   view        the WHOLE near plane of the view, not only the eye, against
//               what is solid: running under a beam while the eyes are still
//               coming down from standing, a wide field of view under a
//               sloping ceiling, a wall met from every angle, the third
//               person under a low ceiling, the capsule turning beside walls;
//               and that the guard neither delays the look nor makes it jump
//   edges       standing in and crossing the fading edge of a gravity field
//   village     the whole sword (blade, guard, grip, pommel) at rest and in
//               light and heavy attacks at forty places of the real village:
//               against the walls, corners, door and eaves of house_sw, on its
//               roof, under the forge's roof, inside the longhouse, by the
//               well and the tower. Against what is solid and against the
//               triangles that are drawn
//   fixtures    a standing stone is three bodies now (plinth, slab, pointed
//               top) and still one thing: one station whichever of them is
//               looked at, one target whichever is struck, struck once a blow
//
// `--report` prints the measurements.

#include "VillageYardHarness.hpp"

#include "../sandbox/src/village/VisualWorld.hpp"

namespace {

using combat::BladePose;
using combat::SwordFrame;

const Vec3 kCourt{220.0f, 60.0f, -220.0f}; // far from the village: the middle of a floor of the test's own

// The shortest turn that takes one up to another (about `ahead` when they are opposite).
[[nodiscard]] Quat carry(const Vec3& from, const Vec3& to, const Vec3& ahead) {
    const Vec3 across = Vec3::cross(from, to);
    const f32 sine    = across.length();
    const f32 cosine  = Vec3::dot(from, to);
    if (sine > 1.0e-7f) {
        return Quat::fromAxisAngle(across / sine, std::atan2(sine, cosine));
    }
    return cosine < 0.0f ? Quat::fromAxisAngle(ahead, math::kPi) : Quat::identity();
}

// A floor 40 m wide and a wall 9 m east of its middle.
struct Field {
    Yard y;
    explicit Field(f32 dt = kDt) {
        y.dt = dt;
        const auto box = [&](const Vec3& half, const Vec3& at) {
            y.world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), kCourt + at);
        };
        box({20.0f, 0.5f, 20.0f}, {0.0f, -0.5f, 0.0f});
        box({0.5f, 6.0f, 20.0f}, {9.5f, 6.0f, 0.0f});
        y.world.updateBroadphase();
        y.stand(kCourt + Vec3{0.0f, 0.02f, 0.0f});
        y.run(0.5f);
    }
};

// ---------------------------------------------------------------------------
// 1. The frame the sword is asked for in
// ---------------------------------------------------------------------------
struct FrameError {
    f32 shoulder{0.0f}; // m: between the shoulder asked for and the shoulder the character has
    f32 blade{0.0f};    // radians: between the blade asked for and the one its aim gives now
    u32 turning{0};     // ticks in which the character's up changed
    f32 fastest{0.0f};  // rad/s of that change
};

// The character's own gravity is thrown from one direction to another while it
// walks and looks about; after every tick, what the sword was asked for is
// compared with what the character's state at that moment asks for.
[[nodiscard]] FrameError measureFrame(f32 dt) {
    Field f(dt);
    Yard& y = f.y;
    FrameError out{};
    const f32 g = y.world.config().gravity.length() * y.character->config().gravityScale;
    const Vec3 gravities[] = {{g, 0.0f, 0.0f}, {0.0f, g, 0.0f}, {0.0f, 0.0f, -g}, {-0.7f * g, -0.7f * g, 0.0f}, {0.0f, -g, 0.0f}};
    const int ticksEach = static_cast<int>(std::lround(0.35f / dt));
    CharacterInput walk{};
    walk.move = {0.0f, 0.0f, 1.0f};
    for (const Vec3& gravity : gravities) {
        y.character->setPersonalGravity(gravity);
        for (int i = 0; i < ticksEach; ++i) {
            // The view turns too, as a player's does: a little every tick.
            y.look(Quat::fromAxisAngle(Vec3::unitY(), 2.0f * dt).rotate(y.lookDir));
            const Vec3 upBefore   = y.character->up();
            const Vec3 lookBefore = y.lookDir;
            y.tick({}, walk);
            const Vec3 upNow = y.character->up();
            const f32 turned = std::acos(std::clamp(Vec3::dot(upBefore, upNow), -1.0f, 1.0f));
            if (turned > 1.0e-6f) {
                ++out.turning;
                out.fastest = std::max(out.fastest, turned / dt);
            }
            // The aim of this tick, where the character is when the tick ends.
            AimFrame now{};
            now.up        = upNow;
            now.eye       = y.eye();
            now.direction = lookBefore; // the view's, as given to the tick (v0.6.7C-R2: not carried with the body)
            now.yaw       = std::atan2(lookBefore.x, lookBefore.z);
            const SwordFrame frame = ArcanaGame::swordFrame(now);
            const BladePose want   = y.game.fighter().worldPose(frame, y.game.fighter().pose());
            const BladePose& asked = y.game.fighter().solid().wantedPose();
            out.shoulder = std::max(out.shoulder, (asked.origin - want.origin).length());
            out.blade    = std::max(out.blade, std::acos(std::clamp(Vec3::dot(asked.direction, want.direction), -1.0f, 1.0f)));
        }
    }
    return out;
}

void testTheSwordIsAskedForWhereTheCharacterIs() {
    std::string line;
    for (const f32 rate : {60.0f, 120.0f, 240.0f}) {
        const FrameError e = measureFrame(1.0f / rate);
        line += std::format("\n  {:>3.0f} Hz: shoulder off by up to {:.1f} mm, blade by up to {:.2f} deg ({} ticks of turning, up to {:.0f} deg/s)", rate,
                            e.shoulder * 1000.0f, math::degrees(e.blade), e.turning, math::degrees(e.fastest));
        AGI_EXPECT(e.turning > 10u && e.fastest > math::radians(200.0f)); // gravity did change fast
        AGI_EXPECT(e.shoulder < 0.001f);
        AGI_EXPECT(e.blade < math::radians(0.05f));
    }
    report("== The frame the sword is asked for in, while gravity is thrown about ==" + line);
}

// ---------------------------------------------------------------------------
// 2. The view: all of its near plane, not only the eye
// ---------------------------------------------------------------------------
constexpr f32 kNear   = 0.1f;
constexpr f32 kAspect = 16.0f / 9.0f;

// A character and its camera in a room of the test's own, a frame per tick.
struct Room {
    PhysicsWorld                         world{};
    std::unique_ptr<CharacterController> character;
    CharacterCamera                      camera{};
    f32                                  dt{kDt};
    Vec3                                 feetBefore{};
    Vec3                                 upBefore{0.0f, 1.0f, 0.0f};
    Vec3                                 eyeBefore{};
    bool                                 hasEye{false};
    // What was found, over every frame so far.
    f32 worstIntrusion{0.0f}; // m of the near plane (or of the eye) inside something solid
    u32 framesIntruding{0};
    f32 worstJump{0.0f};      // m the eye moved in one frame beyond what the character did
    f32 leastEyeGap{1000.0f}; // m from the eye to the nearest solid

    Room() {
        world.config().fixedDeltaTime = kDt;
        box({30.0f, 0.5f, 30.0f}, {0.0f, -0.5f, 0.0f});
    }
    BodyHandle box(const Vec3& half, const Vec3& at, const Quat& rotation = Quat::identity()) {
        return world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), at, rotation);
    }
    void start(const Vec3& feet, f32 yaw = 0.0f, f32 pitch = 0.0f) {
        world.updateBroadphase();
        character = std::make_unique<CharacterController>(world);
        character->teleport(feet);
        camera.config().nearPlane   = kNear;
        camera.config().aspectRatio = kAspect;
        camera.setLook(yaw, pitch);
        camera.snap();
        for (int i = 0; i < 30; ++i) {
            frame({});
        }
        worstIntrusion = 0.0f;
        framesIntruding = 0;
        worstJump = 0.0f;
        leastEyeGap = 1000.0f;
    }
    [[nodiscard]] CharacterInput walking(bool sprint = false, bool crouch = false) const {
        CharacterInput in{};
        in.move   = camera.moveForward();
        in.sprint = sprint;
        in.crouch = crouch;
        in.facing = camera.moveForward();
        return in;
    }
    // One tick and the frame drawn after it, a fraction `alpha` of the way from the tick before.
    void frame(const CharacterInput& input, f32 alpha = 1.0f) {
        feetBefore = character->position();
        upBefore   = character->up();
        character->update(input, dt);
        world.stepFixed(dt);
        CharacterCameraTarget target{};
        target.feetPosition = feetBefore + (character->position() - feetBefore) * alpha;
        target.up           = (upBefore + (character->up() - upBefore) * alpha).normalized();
        target.velocity     = character->relativeVelocity();
        target.crouching    = character->isCrouching();
        target.grounded     = character->isGrounded();
        target.sprinting    = input.sprint;
        target.height       = character->height();
        target.radius       = character->radius();
        const CharacterCameraPose& pose = camera.update(target, world, character->queryFilter(kQueryStatic | kQueryKinematic), dt);
        measure(pose, target);
    }
    void measure(const CharacterCameraPose& pose, const CharacterCameraTarget& target) {
        const Vec3 forward = camera.lookDirection();
        const Vec3 right   = camera.moveRight();
        const Vec3 above   = Vec3::cross(forward, right);
        const f32 halfV    = kNear * std::tan(0.5f * pose.fovY);
        const f32 halfH    = halfV * kAspect;
        f32 depth          = 0.0f;
        const auto inside  = [&](const Vec3& p) {
            for (const RigidBody& body : world.bodies()) {
                if (body.type != BodyType::Static) {
                    continue;
                }
                const SegmentSeparation sep = SpatialQuery::separationSegmentBody(body, p, p, 0.0f);
                if (sep.valid) {
                    depth = std::max(depth, -sep.separation);
                }
                leastEyeGap = &p == &pose.position ? std::min(leastEyeGap, sep.separation) : leastEyeGap;
            }
        };
        inside(pose.position);
        for (int i = -2; i <= 2; ++i) {
            for (int j = -2; j <= 2; ++j) {
                inside(pose.position + forward * kNear + right * (halfH * 0.5f * static_cast<f32>(i)) + above * (halfV * 0.5f * static_cast<f32>(j)));
            }
        }
        if (depth > 0.0005f) {
            ++framesIntruding;
        }
        worstIntrusion = std::max(worstIntrusion, depth);
        // How far the eye went in this frame beyond what the character's own motion and turning account for.
        if (hasEye) {
            const f32 moved   = (pose.position - eyeBefore).length();
            const f32 allowed = (character->position() - feetBefore).length() + 2.0f * std::acos(std::clamp(Vec3::dot(upBefore, character->up()), -1.0f, 1.0f)) +
                                camera.config().eyeHeightRate * 0.7f * dt + camera.config().viewGuardLowerSpeed * dt + 0.004f;
            worstJump = std::max(worstJump, moved - allowed);
        }
        eyeBefore = pose.position;
        hasEye    = true;
        (void)target;
    }
};

// (a) Sprinting, then crouching before a beam 1.2 m over the floor: the
// capsule is 1.1 m tall at once, the eyes take a quarter of a second to come
// down from 1.64 m, and they are carried under the beam meanwhile. Crouching
// 70 cm before the beam (a tenth of a second at a run) and 45 cm before it
// (the last moment the body still fits: three frames).
void testTheEyesComeDownBeforeTheBeam() {
    std::string line;
    for (const f32 crouchAt : {0.80f, 1.05f}) {
        for (const f32 fov : {66.0f, 100.0f}) {
            Room r;
            r.camera.config().firstPersonFov = math::radians(fov);
            r.box({3.0f, 0.2f, 1.5f}, {0.0f, 1.40f, 3.0f}); // from 1.2 to 1.6 m up, 1.5 m into +Z onwards
            r.start({0.0f, 0.02f, -3.0f});
            bool under = false;
            for (int i = 0; i < 360; ++i) {
                const bool crouch = r.character->position().z > crouchAt;
                r.camera.setLook(0.0f, math::radians(-25.0f)); // looking up a little, at the beam
                r.frame(r.walking(!crouch, crouch));
                under = under || (r.character->position().z > 2.0f && r.character->isCrouching());
            }
            line += std::format("\n  crouching {:.0f} cm before it, field of view {:>3.0f}: near plane up to {:.1f} cm inside the beam on {} frames; largest jump of the eye {:.1f} cm",
                                (1.5f - crouchAt) * 100.0f, fov, r.worstIntrusion * 100.0f, r.framesIntruding, std::max(r.worstJump, 0.0f) * 100.0f);
            AGI_EXPECT(under); // it did go under the beam, crouching
            // Never, however late the crouch and however wide the view:
            AGI_EXPECT(r.worstIntrusion <= 0.0005f && r.framesIntruding == 0u);
            // With a tenth of a second to do it in,
            // the eyes dip: they are never moved faster than the guard lowers
            // them. At the last moment there is no time: the eye is taken down at
            // once, once, which is what is chosen over seeing through the beam.
            if (crouchAt < 1.0f) {
                AGI_EXPECT(r.worstJump <= 0.02f);
            }
        }
    }
    report("== The view under a beam, crouching at a run ==" + line);
}

// (b) Under a ceiling that slopes (the underside of a roof) and against a
// wall, looking every way: the eye is inside the capsule, the corners of the
// near plane need not be.
void testTheNearPlaneUnderASlopeAndAtAWall() {
    std::string line;
    for (const f32 fov : {66.0f, 100.0f}) {
        Room r;
        r.camera.config().firstPersonFov = math::radians(fov);
        // A slab whose underside slopes down towards +Z at 35 degrees, 2.25 m over the floor at z = 0, and a wall at x = 1.
        const f32 slope   = math::radians(35.0f);
        const Vec3 normal{0.0f, std::cos(slope), std::sin(slope)}; // of the slab's upper face
        r.box({4.0f, 0.1f, 4.0f}, Vec3{0.0f, 2.25f, 0.0f} + normal * 0.1f, carry(Vec3::unitY(), normal, Vec3::unitX()));
        r.box({0.1f, 3.0f, 6.0f}, {1.1f, 3.0f, 0.0f});
        r.start({0.0f, 0.02f, -1.5f});
        // Up the room until the head meets the slope, then along the wall, the view going round all the while.
        for (int i = 0; i < 600; ++i) {
            r.camera.setLook(0.0f, 0.0f);
            CharacterInput in = r.walking();
            if (i > 240) {
                in.move = Vec3{0.7f, 0.0f, 0.7f};
            }
            r.camera.setLook(static_cast<f32>(i) * 0.11f, math::radians(80.0f) * std::sin(static_cast<f32>(i) * 0.037f));
            r.frame(in);
        }
        line += std::format("\n  field of view {:>3.0f}: near plane up to {:.1f} cm inside something on {} frames; the eye {:.1f} cm from the nearest solid", fov,
                            r.worstIntrusion * 100.0f, r.framesIntruding, r.leastEyeGap * 100.0f);
        AGI_EXPECT(r.worstIntrusion <= 0.0005f && r.framesIntruding == 0u);
        AGI_EXPECT(r.worstJump <= 0.02f);
    }
    report("== The view under a sloping ceiling and against a wall, looking every way ==" + line);
}

// (c) The third person under a ceiling 5 cm over the head: the rig's pivot is
// over the eyes, where the ceiling is.
void testTheThirdPersonUnderALowCeiling() {
    Room r;
    r.box({6.0f, 0.1f, 6.0f}, {0.0f, 1.95f, 0.0f}); // underside at 1.85 m
    r.camera.setView(CameraView::ThirdPerson);
    r.start({0.0f, 0.02f, 0.0f});
    for (int i = 0; i < 480; ++i) {
        r.camera.setLook(static_cast<f32>(i) * 0.05f, math::radians(75.0f) * std::sin(static_cast<f32>(i) * 0.02f));
        if (i == 240) {
            r.camera.setView(CameraView::FirstPerson); // and through the blend back to the eyes
        }
        if (i == 330) {
            r.camera.setView(CameraView::ThirdPerson);
        }
        r.frame(r.walking());
    }
    report(std::format("== The third person under a ceiling at 1.85 m ==\n  near plane up to {:.1f} cm inside the ceiling on {} frames; the camera {:.1f} cm from the nearest solid",
                       r.worstIntrusion * 100.0f, r.framesIntruding, r.leastEyeGap * 100.0f));
    AGI_EXPECT(r.worstIntrusion <= 0.0005f && r.framesIntruding == 0u);
}

// (d) The capsule turning to a wall beside another wall and a floor (a corner
// of three), drawn half way between two ticks, in both views.
void testTheViewWhileTheCapsuleTurns() {
    std::string line;
    for (const bool third : {false, true}) {
        Room r;
        r.box({0.1f, 4.0f, 6.0f}, {2.1f, 4.0f, 0.0f});  // a wall at x = 2
        r.box({6.0f, 4.0f, 0.1f}, {0.0f, 4.0f, 1.1f});  // another at z = 1
        r.camera.setView(third ? CameraView::ThirdPerson : CameraView::FirstPerson);
        r.start({1.4f, 0.02f, 0.4f});
        const f32 g = r.world.config().gravity.length() * r.character->config().gravityScale;
        const Vec3 gravities[] = {{g, 0.0f, 0.0f}, {0.0f, 0.0f, g}, {0.0f, -g, 0.0f}, {0.7f * g, 0.0f, 0.7f * g}, {0.0f, -g, 0.0f}};
        u32 turning = 0;
        for (const Vec3& gravity : gravities) {
            r.character->setPersonalGravity(gravity);
            for (int i = 0; i < 150; ++i) {
                r.camera.addLook(0.03f, 0.011f * std::sin(static_cast<f32>(i) * 0.05f));
                r.frame(r.walking(), 0.5f);
                turning += r.character->isAlignedToGravity() ? 0u : 1u;
            }
        }
        line += std::format("\n  {} person: near plane up to {:.1f} cm inside something on {} frames ({} frames of turning); nearest solid {:.1f} cm",
                            third ? "third" : "first", r.worstIntrusion * 100.0f, r.framesIntruding, turning, r.leastEyeGap * 100.0f);
        AGI_EXPECT(turning > 60u);
        AGI_EXPECT(r.worstIntrusion <= 0.0005f && r.framesIntruding == 0u);
    }
    report("== The view while the capsule turns in a corner of two walls and a floor ==" + line);
}

// (f) Running at a wall, standing: the body is stopped by it and the eyes stay
// where they are (the guard looks ahead only as far as the body can go).
void testTheEyesDoNotDipAtAWall() {
    Room r;
    r.box({6.0f, 3.0f, 0.1f}, {0.0f, 3.0f, 3.1f});
    r.box({3.0f, 0.2f, 0.1f}, {0.0f, 1.40f, 2.9f}); // and a ledge on it at the height of the head
    r.start({0.0f, 0.02f, -3.0f});
    f32 lowest = 10.0f;
    for (int i = 0; i < 300; ++i) {
        r.frame(r.walking(true));
        lowest = std::min(lowest, Vec3::dot(r.camera.pose().position - r.character->position(), r.character->up()));
    }
    report(std::format("== Running at a wall with a ledge at head height ==\n  the eyes were never lower than {:.3f} m over the feet (standing: {:.2f} m, less the sway of walking)",
                       lowest, r.camera.config().standingEyeHeight));
    AGI_EXPECT(r.character->position().z > 2.2f); // it did reach the wall
    AGI_EXPECT(lowest > r.camera.config().standingEyeHeight - 0.03f);
    AGI_EXPECT(r.worstIntrusion <= 0.0005f);
}

// (e) In the open the guard is not there: the camera is, value for value, the
// one without it; and where it acts, the look is still applied in the frame it is given.
void testTheGuardCostsNothingWhereNothingIsNear() {
    Room guarded;
    Room plain;
    plain.camera.config().viewGuard = false;
    guarded.start({0.0f, 0.02f, 0.0f});
    plain.start({0.0f, 0.02f, 0.0f});
    bool same = true;
    for (int i = 0; i < 480; ++i) {
        for (Room* r : {&guarded, &plain}) {
            r->camera.addLook(0.021f, 0.004f * std::sin(static_cast<f32>(i) * 0.05f));
            if (i == 200) r->camera.setView(CameraView::ThirdPerson);
            if (i == 330) r->camera.setView(CameraView::FirstPerson);
            r->frame(r->walking(i > 100, i > 380));
        }
        const Vec3 a = guarded.camera.pose().position, b = plain.camera.pose().position;
        same = same && a.x == b.x && a.y == b.y && a.z == b.z;
    }
    AGI_EXPECT(same);
    // The look: asked for and had in the same frame, beam or no beam.
    Room r;
    r.box({3.0f, 0.2f, 1.5f}, {0.0f, 1.40f, 3.0f});
    r.start({0.0f, 0.02f, 0.9f});
    r.frame(r.walking(false, true));
    r.camera.setLook(1.234f, -0.321f);
    r.frame(r.walking(false, true));
    AGI_EXPECT(r.camera.pose().yaw == r.camera.yaw() && near(r.camera.pose().yaw, 1.234f, 1.0e-6f) && near(r.camera.pose().pitch, -0.321f, 1.0e-6f));
    report(std::format("== In the open: the guarded camera is the unguarded one, bit for bit, over 480 frames of both views: {} ==", same ? "yes" : "NO"));
}

// ---------------------------------------------------------------------------
// 3. The edge of a gravity field
// ---------------------------------------------------------------------------
// A field of ArcanaWorld counts whole up to its radius less an edge (15 % of
// it, 0.6 m for the game's 4 m) and fades over that edge: there the gravity a
// character feels is a mix of the field's and the world's, and its up turns
// with where it stands. Measured, before anything is changed: does the
// character come to rest there, does its up go back and forth, does it lose
// the ground again and again.
struct EdgeRun {
    u32 gravityChanges{0}; // ticks in which the direction of gravity changed by more than 0.2 degrees
    u32 reversals{0};      // times the tilt of up went from growing to shrinking or back
    u32 groundLost{0};     // times the ground was lost
    f32 fastest{0.0f};     // rad/s, of up
    f32 settledAt{-1.0f};  // s after which neither up nor the feet moved again (-1: never in the run)
    f32 tilt{0.0f};        // radians between up and the world's, at the end
    f32 moved{0.0f};       // m the feet ended from where they began
    bool finite{true};
};

struct EdgeYard {
    Field f;
    Vec3 center{};
    f32  radius{4.0f};
    explicit EdgeYard(const Vec3& direction = {1.0f, 0.0f, 0.0f}) {
        GravityFieldDesc field{};
        center          = kCourt + Vec3{0.0f, 0.9f, 0.0f}; // at the height of a standing character's middle
        field.center    = center;
        field.radius    = radius;
        field.direction = direction;
        field.duration  = 0.0f; // until it is ended
        const ManifestationHandle made = f.y.game.arcana().castGravityField(77u, field);
        AGI_EXPECT(!made.isNull());
    }
    [[nodiscard]] f32 edge() const { return f.y.game.arcana().fieldEdgeWidth(radius); }
    // Runs for `seconds` with the input given each tick, and says what the character did.
    template <typename Input>
    EdgeRun run(f32 seconds, Input&& input) {
        Yard& y = f.y;
        EdgeRun out{};
        const Vec3 began = y.character->position();
        Vec3 gravity     = y.character->gravity();
        Vec3 up          = y.character->up();
        f32 tilt         = std::acos(std::clamp(up.y, -1.0f, 1.0f));
        int trend        = 0;
        bool grounded    = y.character->isGrounded();
        const int ticks  = static_cast<int>(std::lround(seconds / y.dt));
        int lastMotion   = 0;
        for (int i = 0; i < ticks; ++i) {
            const Vec3 feet = y.character->position();
            y.tick({}, input(i));
            const Vec3 g = y.character->gravity();
            if (g.lengthSquared() > 0.1f && gravity.lengthSquared() > 0.1f &&
                Vec3::dot(g.normalized(), gravity.normalized()) < std::cos(math::radians(0.2f))) {
                ++out.gravityChanges;
            }
            gravity          = g;
            const Vec3 upNow = y.character->up();
            const f32 turned = std::acos(std::clamp(Vec3::dot(up, upNow), -1.0f, 1.0f));
            out.fastest      = std::max(out.fastest, turned / y.dt);
            const f32 tiltNow = std::acos(std::clamp(upNow.y, -1.0f, 1.0f));
            const f32 change  = tiltNow - tilt;
            if (std::fabs(change) > math::radians(0.05f)) {
                const int now = change > 0.0f ? 1 : -1;
                out.reversals += trend != 0 && now != trend ? 1u : 0u;
                trend = now;
            }
            if (turned > math::radians(0.01f) || (y.character->position() - feet).length() > 0.0002f) {
                lastMotion = i + 1;
            }
            tilt = tiltNow;
            up   = upNow;
            out.groundLost += grounded && !y.character->isGrounded() ? 1u : 0u;
            grounded = y.character->isGrounded();
            out.finite = out.finite && std::isfinite(upNow.x) && std::isfinite(g.x) && std::isfinite(y.character->position().x);
        }
        out.settledAt = lastMotion < ticks ? static_cast<f32>(lastMotion) * y.dt : -1.0f;
        out.tilt      = tilt;
        out.moved     = (y.character->position() - began).length();
        return out;
    }
};

// Standing still at every 5 cm across the edge where the field's gravity
// pushes inwards and across the one where it pushes outwards.
void testStandingInTheEdgeOfAField() {
    std::string line;
    u32 worstReversals = 0, worstLost = 0, never = 0;
    f32 largestStep = 0.0f; // the largest difference of final tilt between two places 5 cm apart
    for (const f32 side : {-1.0f, 1.0f}) {
        line += side < 0.0f ? "\n  where the field pushes inwards (metres inside the radius: final tilt, s to rest, ground lost, reversals, m moved):"
                            : "\n  where it pushes outwards:";
        f32 before = -1.0f;
        for (int k = -2; k <= 14; ++k) {
            EdgeYard e;
            const f32 inside = 0.05f * static_cast<f32>(k); // of the radius, at the height of the character's middle
            e.f.y.character->teleport(kCourt + Vec3{side * (e.radius - inside), 0.02f, 0.0f});
            const EdgeRun r = e.run(4.0f, [](int) { return CharacterInput{}; });
            line += std::format("\n    {:+.2f}: {:5.1f} deg, {:5.2f} s, {} lost, {} rev, {:.2f} m", inside, math::degrees(r.tilt), r.settledAt, r.groundLost,
                                r.reversals, r.moved);
            worstReversals = std::max(worstReversals, r.reversals);
            worstLost      = std::max(worstLost, r.groundLost);
            never         += r.settledAt < 0.0f ? 1u : 0u;
            if (before >= 0.0f) {
                largestStep = std::max(largestStep, std::fabs(r.tilt - before));
            }
            before = r.tilt;
            AGI_EXPECT(r.finite);
        }
    }
    report(std::format("== Standing in the edge of a sideways field (radius 4 m, edge {:.2f} m) =={}\n  worst: {} reversals of the turn, ground lost {} times, {} places "
                       "never at rest; largest difference of final tilt between places 5 cm apart {:.1f} deg",
                       EdgeYard{}.edge(), line, worstReversals, worstLost, never, math::degrees(largestStep)));
    // Before v0.6.7C-R1: about 470 reversals in 4 s at five of the places where the field pushes inwards, none of them ever at rest.
    AGI_EXPECT(worstReversals <= 1u); // it turns one way, and at most settles back once
    AGI_EXPECT(worstLost <= 1u);      // where the tilt is past what is ground, it slides in or out, once
    AGI_EXPECT(never == 0u);          // and everywhere it comes to rest
}

// Crossing the edge: slowly and at a walk, inwards and outwards, and along it.
void testCrossingTheEdgeOfAField() {
    std::string line;
    struct Case { const char* name; Vec3 from; Vec3 move; f32 speed; f32 seconds; };
    const Case cases[] = {
        {"inwards, slowly (1.4 m/s)", {-5.2f, 0.02f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.3f, 2.5f},
        {"inwards, at a walk", {-5.2f, 0.02f, 0.0f}, {1.0f, 0.0f, 0.0f}, 1.0f, 2.0f},
        {"outwards against it, at a walk", {3.0f, 0.02f, 0.0f}, {1.0f, 0.0f, 0.0f}, 1.0f, 2.5f},
        {"along the edge, at a walk", {-3.75f, 0.02f, -1.0f}, {0.0f, 0.0f, 1.0f}, 1.0f, 2.0f},
        {"across a corner of it, at a walk", {-4.6f, 0.02f, -2.6f}, {0.7f, 0.0f, 0.7f}, 1.0f, 2.5f},
    };
    for (const Case& c : cases) {
        EdgeYard e;
        e.f.y.character->teleport(kCourt + c.from);
        const EdgeRun r = e.run(c.seconds, [&](int) {
            CharacterInput in{};
            in.move = c.move * c.speed;
            return in;
        });
        line += std::format("\n  {:<32} gravity turned on {:>3} ticks, up as fast as {:>3.0f} deg/s, {} reversals of the turn, ground lost {} times", c.name,
                            r.gravityChanges, math::degrees(r.fastest), r.reversals, r.groundLost);
        AGI_EXPECT(r.finite);
        // (Along the edge at a walk the turn reversed 17 times before v0.6.7C-R1.)
        AGI_EXPECT(r.reversals <= 1u && r.groundLost <= 2u);
    }
    report("== Crossing the edge of a sideways field ==" + line);
}

// ---------------------------------------------------------------------------
// 4. The village: the whole sword against what is solid and what is drawn
// ---------------------------------------------------------------------------
struct Place {
    const char* object; // of the scene
    Vec3        local;  // in the object's own frame, y above its base
    const char* what;
    bool        drop;   // let fall from there first (a roof)
};

const Place kPlaces[] = {
    // house_sw: the cottage of the recording. Half-extents 3.2 x 2.6 m, eaves 0.45 m out, ridge at 5.2 m.
    {"house_sw", {3.75f, 0.05f, 0.0f}, "house_sw: east wall, under the eaves", false},
    {"house_sw", {-3.75f, 0.05f, 1.0f}, "house_sw: west wall, under the eaves", false},
    {"house_sw", {0.0f, 0.05f, 3.15f}, "house_sw: gable wall", false},
    {"house_sw", {1.6f, 0.4f, -3.55f}, "house_sw: front, by the shutter", false},
    {"house_sw", {0.0f, 0.4f, -3.9f}, "house_sw: on the porch step, at the door", false},
    {"house_sw", {3.75f, 0.05f, 3.15f}, "house_sw: outer corner, at the post", false},
    {"house_sw", {-3.75f, 0.05f, -3.15f}, "house_sw: outer corner, at the post", false},
    {"house_sw", {1.5f, 6.5f, 0.0f}, "house_sw: on the roof, half way up a slope", true},
    {"house_sw", {-1.5f, 6.5f, 1.5f}, "house_sw: on the roof, the other slope", true},
    {"house_sw", {0.2f, 6.5f, 0.0f}, "house_sw: on the ridge", true},
    {"house_sw", {3.2f, 6.5f, -1.0f}, "house_sw: on the roof, at the eaves", true},
    {"house_sw", {0.6f, 6.5f, 2.8f}, "house_sw: on the roof, over the gable", true},
    // A cottage with a chimney.
    {"house_nw", {4.15f, 0.05f, 1.4f}, "house_nw: between the chimney and the wall", false},
    {"house_nw", {1.0f, 7.0f, 0.0f}, "house_nw: on the roof", true},
    // The forge: an open shelter, posts, a back wall, the hearth and its chimney.
    {"village_blacksmith", {0.0f, 0.3f, 0.0f}, "forge: under the roof", false},
    {"village_blacksmith", {-0.4f, 0.3f, 1.2f}, "forge: by the hearth", false},
    {"village_blacksmith", {2.8f, 0.3f, 1.55f}, "forge: back corner, behind a post", false},
    {"village_blacksmith", {2.85f, 0.3f, -1.75f}, "forge: by a front post", false},
    {"village_blacksmith", {1.0f, 6.0f, 0.5f}, "forge: on its roof", true},
    // The longhouse: a doorway 2 m wide, pillars, tie beams at 4 m, the roof over them.
    {"jarl_longhouse", {0.0f, 0.3f, -4.3f}, "longhouse: in the doorway", false},
    {"jarl_longhouse", {3.3f, 0.3f, 1.8f}, "longhouse: by a pillar", false},
    {"jarl_longhouse", {-6.25f, 0.3f, 3.75f}, "longhouse: inside, a back corner", false},
    {"jarl_longhouse", {0.0f, 0.3f, 2.2f}, "longhouse: by the hearth", false},
    {"jarl_longhouse", {2.0f, 8.5f, 0.0f}, "longhouse: on its roof", true},
    {"jarl_longhouse", {7.5f, 0.05f, 4.9f}, "longhouse: outer corner, at the post", false},
    // Round and pointed things.
    {"village_well", {1.5f, 0.05f, 0.0f}, "well: by its wall, under its roof", false},
    {"village_well", {0.0f, 4.5f, 0.6f}, "well: on its little roof", true},
    {"west_mill_tower", {2.75f, 0.05f, 0.0f}, "mill: by the tower's wall", false},
    {"south_watchtower", {2.6f, 0.05f, 0.0f}, "watchtower: by the stone base", false},
    {"south_watchtower", {0.6f, 3.2f, 0.4f}, "watchtower: on the base, among the columns", true},
    {"south_watchtower", {0.5f, 7.6f, 0.5f}, "watchtower: on the deck, inside the parapet", true},
    {"arcane_altar", {2.6f, 0.6f, 0.0f}, "altar: on the upper step, by the block", true},
    {"arcana_target_1", {0.0f, 0.05f, -1.0f}, "a standing stone: in front of it", false},
};

struct SwordSurvey {
    u32 poses{0};
    u32 status[6]{};
    f32 nearestSolid{1000.0f}; // m between the sword and the nearest body (negative: inside it)
    f32 nearestDrawn{1000.0f}; // m between the sword and the nearest triangle drawn
    const char* whereSolid{""};
    const char* whereDrawn{""};
    std::string drawnObject; // the object whose triangle that was
    u32 attacks{0};
    u32 refused{0};
};

void testTheSwordInTheVillage() {
    Yard y;
    AGI_EXPECT(y.ok);
    village::VisualWorld drawn;
    village::VisualWorld::Selection selection{};
    selection.decor          = false; // banners and the mill's sails are drawn and not solid, on purpose
    // So are the boughs of the pines (one walks under and through them); since v0.7.1
    // they are cards that reach lower, and a cut near a tree goes through needles.
    selection.skipArchetypes = {"mountains", "pine_tall", "pine_med"};
    std::string err;
    AGI_EXPECT(drawn.addManifest(y.manifest, selection, &err));
    drawn.finish();

    SwordSurvey rest{}, attack{};
    std::string held; // where, at rest, the sword was stowed or withdrawn
    std::vector<BodyHandle> near;
    const auto look = [&](SwordSurvey& into, const char* where, const combat::BladePose& pose) {
        ++into.poses;
        for (const Capsule& solid : y.game.fighter().solid().solids(pose)) {
            AABB box = solid.bounds();
            box.min -= Vec3{0.3f};
            box.max += Vec3{0.3f};
            y.world.overlapAabb(box, near, y.character->queryFilter());
            for (const BodyHandle h : near) {
                const RigidBody* body = y.world.getBody(h);
                const SegmentSeparation sep = body != nullptr ? SpatialQuery::separationSegmentBody(*body, solid.pointA, solid.pointB, solid.radius)
                                                              : SegmentSeparation{};
                if (sep.valid && sep.separation < into.nearestSolid) {
                    into.nearestSolid = sep.separation;
                    into.whereSolid   = where;
                }
            }
            const village::VisualNearest seen = drawn.nearest(solid.pointA, solid.pointB, 0.5f);
            if (seen.found && seen.distance - solid.radius < into.nearestDrawn) {
                into.nearestDrawn = seen.distance - solid.radius;
                into.whereDrawn   = where;
                into.drawnObject  = std::string(drawn.objectName(seen.object));
            }
        }
    };

    u32 found = 0;
    for (const Place& place : kPlaces) {
        const SceneObjectDesc* object = nullptr;
        for (const SceneObjectDesc& o : y.manifest.objects()) {
            if (o.name == place.object) {
                object = &o;
            }
        }
        AGI_EXPECT(object != nullptr);
        if (object == nullptr) {
            continue;
        }
        ++found;
        const Vec3 feet = object->position + object->rotation.rotate(place.local);
        y.stand(feet);
        if (place.drop) {
            y.run(0.8f);
        }
        const Vec3 home = y.character->position();
        // At rest, looking all the way round at three heights.
        for (const f32 pitch : {-60.0f, 0.0f, 60.0f}) {
            for (int k = 0; k < 8; ++k) {
                const f32 yaw = math::kTwoPi * static_cast<f32>(k) / 8.0f;
                const f32 c   = std::cos(math::radians(pitch));
                y.look({std::sin(yaw) * c, -std::sin(math::radians(pitch)), std::cos(yaw) * c});
                y.run(0.3f);
                const combat::SwordFighter& sword = y.game.fighter();
                rest.status[static_cast<usize>(sword.solid().status())] += 1u;
                look(rest, place.what, sword.solidPose());
                if (!combat::bladeInHand(sword.solid().status()) || sword.solid().status() == combat::BladeStatus::Stowed) {
                    const Vec3 at = y.character->position();
                    held += std::format("\n    {} at {} ({:.2f} {:.2f} {:.2f}), looking yaw {:.0f} pitch {:.0f}", combat::bladeStatusName(sword.solid().status()),
                                        place.what, at.x, at.y, at.z, math::degrees(yaw), pitch);
                }
            }
        }
        // A light and a heavy attack towards the thing and away from it, every pose that is drawn on the way.
        for (const bool heavy : {false, true}) {
            for (const f32 turn : {0.0f, math::kPi}) {
                const Vec3 to = object->position - y.character->position();
                const f32 yaw = std::atan2(to.x, to.z) + turn;
                y.look({std::sin(yaw), -0.2f, std::cos(yaw)});
                y.run(0.3f);
                y.rest(); // stamina for it
                y.press(heavy ? &PlayerCommands::heavyAttack : &PlayerCommands::lightAttack);
                ++attack.attacks;
                attack.refused += y.game.fighter().events().commandRefused ? 1u : 0u;
                for (int i = 0; i < 150; ++i) {
                    y.tick();
                    const combat::SwordFighter& sword = y.game.fighter();
                    attack.status[static_cast<usize>(sword.solid().status())] += 1u;
                    for (const f32 alpha : {0.0f, 0.5f, 1.0f}) {
                        look(attack, place.what, sword.renderPose(alpha));
                    }
                }
            }
        }
        AGI_EXPECT((y.character->position() - home).length() < 0.6f); // it stood there: the place is where it says
    }
    const auto line = [](const char* name, const SwordSurvey& sv) {
        return std::format("\n  {}: {} poses; nearest solid {:+.1f} mm ({}); nearest triangle drawn {:+.1f} mm ({}, {});\n    free {}, stopped {}, given way {}, stowed {}, withdrawn {}, nowhere {}",
                           name, sv.poses, sv.nearestSolid * 1000.0f, sv.whereSolid, sv.nearestDrawn * 1000.0f, sv.whereDrawn, sv.drawnObject, sv.status[0], sv.status[1],
                           sv.status[2], sv.status[3], sv.status[4], sv.status[5]);
    };
    report(std::format("== The whole sword at {} places of the village =={}{}\n  attacks asked for: {}, refused: {}\n  at rest, not at arm's length:{}", found,
                       line("at rest", rest), line("in light and heavy attacks", attack), attack.attacks, attack.refused, held.empty() ? " nowhere" : held));
    // Never with nowhere to be, and never in anything solid: the resolver's skin is 4 mm, less what a pose may creep.
    AGI_EXPECT(rest.status[5] == 0u && attack.status[5] == 0u);
    AGI_EXPECT(rest.nearestSolid >= 0.0025f && attack.nearestSolid >= 0.0025f);
    // Nor in what is drawn. The buildings are solid where they are drawn
    // (agi_village_surface_tests); the ground is solid within 2 cm of its mesh.
    AGI_EXPECT(rest.nearestDrawn >= -0.02f && attack.nearestDrawn >= -0.02f);
    AGI_EXPECT(attack.refused == 0u);
}

// ---------------------------------------------------------------------------
// 5. A thing of several bodies is one thing
// ---------------------------------------------------------------------------
void testAStoneOfThreeBodiesIsOneThing() {
    Yard y;
    AGI_EXPECT(y.ok);
    const auto bodiesOf = [&](std::string_view name) {
        std::vector<BodyHandle> out;
        for (const SceneBodyInfo& info : y.bodies) {
            if (info.name == name) {
                out.push_back(info.body);
            }
        }
        return out;
    };
    const auto objectOf = [&](std::string_view name) -> const SceneObjectDesc* {
        for (const SceneObjectDesc& o : y.manifest.objects()) {
            if (o.name == name) {
                return &o;
            }
        }
        return nullptr;
    };

    // A station of progression: found by its plinth, its slab and its pointed top.
    const SceneObjectDesc* station = objectOf("progress_station_knowledge");
    AGI_EXPECT(station != nullptr && bodiesOf("progress_station_knowledge").size() == 3u);
    if (station != nullptr) {
        const Vec3 front = station->position + station->rotation.rotate(Vec3{0.0f, 0.0f, -2.2f});
        y.stand({front.x, station->position.y + 0.05f, front.z});
        const Station* first = nullptr;
        u32 found = 0;
        for (const f32 height : {0.2f, 1.9f, 3.6f}) {
            y.lookAt(station->position + Vec3{0.0f, height * station->scale.y, 0.0f});
            y.tick();
            const Station* aimed = y.game.aimedStation();
            found += aimed != nullptr ? 1u : 0u;
            first  = first != nullptr ? first : aimed;
            AGI_EXPECT(aimed != nullptr && aimed == first);
        }
        report(std::format("== A stone of three bodies ==\n  the station is found looking at {} of 3 of its bodies", found));
    }

    // A training target: a blow on its slab is a blow on it, once, though the blade may touch two of its bodies.
    const SceneObjectDesc* stone = objectOf("arcana_target_2");
    AGI_EXPECT(stone != nullptr && bodiesOf("arcana_target_2").size() == 3u);
    if (stone != nullptr) {
        const Vec3 front = stone->position + stone->rotation.rotate(Vec3{0.0f, 0.0f, -1.5f});
        y.stand({front.x, stone->position.y + 0.05f, front.z});
        y.lookAt(stone->position + Vec3{0.0f, 1.3f, 0.0f});
        y.rest();
        y.run(0.3f);
        const u32 before = y.target("arcana_target_2")->hits;
        y.press(&PlayerCommands::lightAttack);
        y.run(1.2f);
        const u32 landed = y.target("arcana_target_2")->hits - before;
        report(std::format("  a light attack at a target of three bodies: counted {} time(s)", landed));
        AGI_EXPECT(landed == 1u);
        for (const BodyHandle body : bodiesOf("arcana_target_2")) {
            AGI_EXPECT(y.game.bodyName(body) == "arcana_target_2");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report = g_report || std::strcmp(argv[i], "--report") == 0;
    }
    testTheSwordIsAskedForWhereTheCharacterIs();
    testTheEyesComeDownBeforeTheBeam();
    testTheNearPlaneUnderASlopeAndAtAWall();
    testTheThirdPersonUnderALowCeiling();
    testTheViewWhileTheCapsuleTurns();
    testTheEyesDoNotDipAtAWall();
    testTheGuardCostsNothingWhereNothingIsNear();
    testStandingInTheEdgeOfAField();
    testCrossingTheEdgeOfAField();
    testTheSwordInTheVillage();
    testAStoneOfThreeBodiesIsOneThing();
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "world integration tests: OK\n";
    return 0;
}
