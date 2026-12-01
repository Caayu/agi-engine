// v0.6.7C-R2 — gravity that changes under the player: the body, the landing
// and the view.
//
// The owner's playtest of 2026-11-30 (second recording): standing on a wall
// under a sideways field of the game, the field ended, and the way back to
// the floor was a jolt. Reproduced in the village and logged tick by tick
// (agi_village --tick-log), it was no fault of the frame's transport: the
// field ends in one tick, the body answered with its fastest turn at once (no
// angular acceleration), about its middle, the eyes went up half a metre and
// down again in a quarter of a second, the view turned rigidly with the body,
// and the last degrees were made on the ground at a crawl.
//
// The same ArcanaGame the executable runs (VillageYardHarness.hpp), with the
// CharacterCamera driven as the executable drives it: ticks of 1/120 s, frames
// of any length, the view built from the character between two ticks, the aim
// of each tick taken from the view. A court of the test's own, far from the
// village: a floor, a wall, a ceiling, an alley.
//
//   1  wall to floor, the field ending           6  falls from different heights
//   2  wall to floor, walking out of its edge    7  landing with little room to turn
//   3  ceiling to floor                          8  gravity changing while the view is turned
//   4  changes of 90 and of 180 degrees          9  first and third person
//   5  fields that overlap                      10  60, 120, 240 frames a second and uneven frames
//
// Measured in each: how fast and with what acceleration the VIEW's frame
// turns (the automatic part: what the mouse asks for is applied in the frame
// it is asked in), how long the body is out of line with its gravity and how
// much of that on the ground, how far the eyes are from what is solid, that
// the middle of the body goes on as gravity alone would take it (momentum),
// and that a fall hurts by the speed it ends at.
//
// `--report` prints the measurements.

#include "VillageYardHarness.hpp"

namespace {

const Vec3 kCourt{-260.0f, 60.0f, 240.0f}; // far from the village and from the other tests' courts

constexpr f32 kFrame120 = 1.0f / 120.0f;

// What a run showed.
struct Continuity {
    // The view's frame (the automatic part of the view's turning).
    f32 viewRate{0.0f};        // rad/s, largest
    f32 viewAccel{0.0f};       // rad/s^2, largest change of that rate between two frames
    f32 viewOvershoot{0.0f};   // rad the view's up went past the body's and came back
    // The body.
    f32 bodyRate{0.0f};        // rad/s, largest
    f32 outOfLine{0.0f};       // s, longest stretch not aligned with gravity
    f32 outOfLineGrounded{0.0f}; // s of the longest stretch that were spent on the ground
    f32 landingError{0.0f};    // rad between up and the opposite of gravity, at the tick it landed (largest)
    u32 landings{0};
    u32 blocked{0};            // ticks a turn was refused for want of room
    f32 landingSpeed{0.0f};    // m/s into the ground, largest
    // The eyes.
    f32 eyeGap{1000.0f};       // m from the eye as drawn to the nearest static body
    f32 eyeJump{0.0f};         // m the eye as drawn moved in a frame beyond what the body's motion and turn account for
    // Momentum: how far the middle of the body was, in the air, from where gravity alone would have it, m.
    f32 drift{0.0f};
    // Responsiveness: frames in which the view's angles were not what was asked in that frame.
    u32 lookLate{0};
    // Third person: the most the boom's length changed in one frame (it comes in at once before a wall, by design).
    f32 boomJump{0.0f};
    f32 healthLost{0.0f};
    bool finite{true};
};

// The angle between two directions. (Not acos of the dot: for the fraction of a
// degree a view turns in a frame it is good to one part in ten, and a rate
// differenced from it shows accelerations that are not there.)
[[nodiscard]] f32 angle(const Vec3& a, const Vec3& b) { return std::atan2(Vec3::cross(a, b).length(), Vec3::dot(a, b)); }

// The shortest turn from one up to another (about `ahead` when they are opposite).
[[nodiscard]] Quat carry(const Vec3& from, const Vec3& to, const Vec3& ahead) {
    const Vec3 across = Vec3::cross(from, to);
    const f32 sine    = across.length();
    const f32 cosine  = Vec3::dot(from, to);
    if (sine > 1.0e-7f) {
        return Quat::fromAxisAngle(across / sine, std::atan2(sine, cosine));
    }
    return cosine < 0.0f ? Quat::fromAxisAngle(ahead, math::kPi) : Quat::identity();
}

f64 g_turningUs = 0.0, g_steadyUs = 0.0, g_viewTurningUs = 0.0, g_viewSteadyUs = 0.0;
u64 g_turningTicks = 0, g_steadyTicks = 0, g_viewTurningFrames = 0, g_viewSteadyFrames = 0;

// A character, the game and the camera, run as the executable runs them.
struct Player {
    Yard            y;
    CharacterCamera camera{};
    f32             accumulator{0.0f};
    Vec3            feetBefore{}, upBefore{0.0f, 1.0f, 0.0f};
    Continuity      seen{};
    // Between two frames.
    Vec3 viewUpBefore{0.0f, 1.0f, 0.0f};
    f32  viewRateBefore{0.0f};
    Vec3 eyeBefore{};
    bool hasFrame{false};
    // The stretch out of line now.
    f32  stretch{0.0f}, stretchGrounded{0.0f};
    // Ballistic reference of the middle of the body while it is in the air.
    bool airborne{false};
    Vec3 refCenter{}, refVelocity{};
    f32  healthAtStart{0.0f};
    bool measuring{false};

    Player() {
        camera.config().nearPlane   = 0.1f;
        camera.config().aspectRatio = 16.0f / 9.0f;
    }
    BodyHandle box(const Vec3& half, const Vec3& at) {
        return y.world.createBody(BodyType::Static, Collider::makeBox(half), PhysicsMaterial::stone(), kCourt + at);
    }
    // The court: a floor 40 m wide; a wall whose face is at x = 9, 14 m high.
    void court() {
        box({20.0f, 0.5f, 20.0f}, {0.0f, -0.5f, 0.0f});
        box({0.5f, 7.0f, 20.0f}, {9.5f, 7.0f, 0.0f});
        y.world.updateBroadphase();
    }
    void start(const Vec3& feet, f32 yaw = 0.0f, f32 pitch = 0.0f, CameraView view = CameraView::FirstPerson) {
        y.world.updateBroadphase();
        y.stand(kCourt + feet);
        camera.setView(view);
        camera.setLook(yaw, pitch);
        camera.snap();
        settle(0.5f);
        begin();
    }
    void begin() {
        seen          = Continuity{};
        stretch       = 0.0f;
        stretchGrounded = 0.0f;
        airborne      = false;
        healthAtStart = y.game.rpg().resource(y.game.player(), rpg::Resource::Health);
        measuring     = true;
    }
    void settle(f32 seconds) {
        const bool was = measuring;
        measuring      = false;
        run(seconds);
        measuring = was;
    }
    [[nodiscard]] Vec3 local() const { return y.character->position() - kCourt; }

    // The aim of a tick, as VillageApp::aimFrame builds it: the eyes and the
    // up of the simulation, the look and the frame of the view.
    [[nodiscard]] AimFrame aim() const {
        AimFrame a{};
        a.up        = y.character->up();
        a.eye       = y.character->position() + a.up * std::max(y.character->height() - 0.16f, 0.3f);
        a.yaw       = camera.yaw();
        a.frame     = camera.frame();
        a.direction = camera.lookDirection();
        return a;
    }
    void tick(const CharacterInput& input, const PlayerCommands& commands) {
        feetBefore = y.character->position();
        upBefore   = y.character->up();
        const Vec3 velocityBefore = y.character->velocity();
        const bool groundedBefore = y.character->isGrounded();
        y.game.tick(commands, aim(), *y.character, y.dt);
        {
            // What the turn costs (reported, not judged): the controller's update while it turns and while it does not.
            const bool turning = !y.character->isAlignedToGravity() && !y.character->isWeightless();
            const auto t0      = std::chrono::steady_clock::now();
            y.character->update(input, y.dt);
            const f64 us = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count();
            (turning ? g_turningUs : g_steadyUs) += us;
            (turning ? g_turningTicks : g_steadyTicks) += 1u;
        }
        y.world.stepFixed(y.dt);
        y.game.lateTick(*y.character, y.dt);
        if (!measuring) {
            return;
        }
        const CharacterController& c = *y.character;
        const Vec3 gravity = c.gravity();
        const f32 weight   = gravity.length();
        const Vec3 wanted  = weight > 1.0e-3f ? gravity * (-1.0f / weight) : c.up();
        const f32 error    = angle(c.up(), wanted);
        seen.bodyRate = std::max(seen.bodyRate, angle(c.up(), upBefore) / y.dt);
        seen.blocked += c.events().reorientBlocked ? 1u : 0u;
        if (!c.isAlignedToGravity() && !c.isWeightless()) {
            stretch         += y.dt;
            stretchGrounded += c.isGrounded() ? y.dt : 0.0f;
            if (stretch > seen.outOfLine) {
                seen.outOfLine         = stretch;
                seen.outOfLineGrounded = stretchGrounded;
            }
        } else {
            stretch         = 0.0f;
            stretchGrounded = 0.0f;
        }
        if (c.events().landed || (c.isGrounded() && !groundedBefore)) {
            ++seen.landings;
            seen.landingError = std::max(seen.landingError, error);
            seen.landingSpeed = std::max(seen.landingSpeed, c.events().landingSpeed);
        }
        // In the air, with nothing touched, the middle of the body goes where gravity takes it and nowhere else.
        const bool free = !c.isGrounded() && !groundedBefore && input.move.lengthSquared() == 0.0f;
        if (free && !airborne) {
            airborne    = true;
            refCenter   = feetBefore + upBefore * (0.5f * c.height());
            refVelocity = velocityBefore;
        }
        if (free && airborne) {
            refCenter   += refVelocity * y.dt + gravity * (0.5f * y.dt * y.dt); // the tick's average velocity, as the controller moves
            refVelocity += gravity * y.dt;
            if ((c.velocity() - refVelocity).length() > 0.05f) {
                airborne = false; // it touched something: the reference ends there
            } else {
                seen.drift = std::max(seen.drift, (c.center() - refCenter).length());
            }
        } else if (!free) {
            airborne = false;
        }
        seen.finite = seen.finite && std::isfinite(c.position().x) && std::isfinite(c.up().x) && std::isfinite(c.velocity().x);
    }
    // One frame of `frameDt` seconds: the ticks that fit, then the view.
    template <typename Input>
    void frame(f32 frameDt, Input&& input, const PlayerCommands& commands = {}) {
        accumulator += frameDt;
        while (accumulator >= y.dt - 1.0e-7f) {
            tick(input(), commands);
            accumulator -= y.dt;
        }
        const f32 alpha = std::clamp(accumulator / y.dt, 0.0f, 1.0f);
        const CharacterController& c = *y.character;
        CharacterCameraTarget target{};
        // (As the executable: the character one tick behind, drawn a fraction alpha of the way to where it is.)
        target.feetPosition = feetBefore + (c.position() - feetBefore) * alpha;
        target.up           = (upBefore + (c.up() - upBefore) * alpha).normalized();
        target.velocity     = c.relativeVelocity();
        target.crouching    = c.isCrouching();
        target.grounded     = c.isGrounded();
        target.height       = c.height();
        target.radius       = c.radius();
        const f32 yawAsked = camera.yaw(), pitchAsked = camera.pitch();
        const Quat frameWas = camera.frame();
        const bool uprightWas = frameWas.x == 0.0f && frameWas.y == 0.0f && frameWas.z == 0.0f;
        const bool viewTurning = angle(camera.up(), target.up) > 1.0e-6f;
        const auto v0          = std::chrono::steady_clock::now();
        const CharacterCameraPose& pose = camera.update(target, y.world, c.queryFilter(kQueryStatic | kQueryKinematic), frameDt);
        const f64 viewUs = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - v0).count();
        (viewTurning ? g_viewTurningUs : g_viewSteadyUs) += viewUs;
        (viewTurning ? g_viewTurningFrames : g_viewSteadyFrames) += 1u;
        if (!measuring) {
            // (What the frame before was is kept all the same: the first frame measured has a rate to be compared with.)
            const Vec3 upNow  = camera.up();
            viewRateBefore    = hasFrame && frameDt > 0.0f ? angle(upNow, viewUpBefore) / frameDt : 0.0f;
            viewUpBefore      = upNow;
            lookBefore        = camera.lookDirection();
            boomBefore        = pose.boomDistance;
            eyeBefore         = pose.position;
            feetDrawnBefore   = target.feetPosition;
            bodyUpDrawnBefore = target.up;
            hasFrame          = true;
            return;
        }
        // The angles are those asked. One frame is apart: the one in which the
        // view's frame becomes the world's again, where the turn about +Y that
        // was left in the frame goes into the yaw (the same direction, written
        // the other way). There the look itself is compared.
        const Quat frameNow = camera.frame();
        const bool folded   = !uprightWas && frameNow.x == 0.0f && frameNow.y == 0.0f && frameNow.z == 0.0f;
        if (folded) {
            const f32 cp       = std::cos(pitchAsked);
            const Vec3 carried = carry(frameWas.rotate(Vec3::up()), Vec3::up(), frameWas.rotate({0.0f, 0.0f, 1.0f}))
                                     .rotate(frameWas.rotate({std::sin(yawAsked) * cp, -std::sin(pitchAsked), std::cos(yawAsked) * cp}));
            seen.lookLate += (pose.pitch != pitchAsked || Vec3::dot(carried.normalized(), camera.lookDirection()) < 0.999999f) ? 1u : 0u;
        } else {
            seen.lookLate += (pose.yaw != yawAsked || pose.pitch != pitchAsked) ? 1u : 0u;
        }
        const Vec3 viewUp = camera.up();
        const Vec3 look   = camera.lookDirection();
        if (hasFrame) {
            const f32 rate = angle(viewUp, viewUpBefore) / frameDt;
            seen.viewRate  = std::max(seen.viewRate, rate);
            seen.viewAccel = std::max(seen.viewAccel, std::fabs(rate - viewRateBefore) / frameDt);
            viewRateBefore = rate;
            // The eye: beyond what the feet moved and the body turned (the eye is 1.64 m up the body).
            const f32 moved   = (pose.position - eyeBefore).length();
            const f32 turned  = angle(target.up, bodyUpDrawnBefore);
            // (In third person the camera is at the end of a boom: it goes round with the look, by the boom's length.)
            const f32 swung   = angle(look, lookBefore);
            const f32 orbit   = std::max(pose.boomDistance, boomBefore) * swung + std::fabs(pose.boomDistance - boomBefore);
            const f32 allowed = (target.feetPosition - feetDrawnBefore).length() + 1.7f * turned + orbit + 0.07f * frameDt * 120.0f * 0.5f + 0.004f;
            seen.eyeJump  = std::max(seen.eyeJump, moved - allowed);
            seen.boomJump = std::max(seen.boomJump, std::fabs(pose.boomDistance - boomBefore));
        } else {
            viewRateBefore = 0.0f;
        }
        viewUpBefore      = viewUp;
        lookBefore        = look;
        boomBefore        = pose.boomDistance;
        eyeBefore         = pose.position;
        feetDrawnBefore   = target.feetPosition;
        bodyUpDrawnBefore = target.up;
        hasFrame          = true;
        for (const RigidBody& body : y.world.bodies()) {
            if (body.type == BodyType::Static && (body.position - pose.position).lengthSquared() < 900.0f) {
                const SegmentSeparation sep = SpatialQuery::separationSegmentBody(body, pose.position, pose.position, 0.0f);
                if (sep.valid) {
                    seen.eyeGap = std::min(seen.eyeGap, sep.separation);
                }
            }
        }
    }
    Vec3 feetDrawnBefore{};
    Vec3 bodyUpDrawnBefore{0.0f, 1.0f, 0.0f};
    Vec3 lookBefore{0.0f, 0.0f, 1.0f};
    f32  boomBefore{0.0f};

    void run(f32 seconds, f32 frameDt = kFrame120) {
        const int frames = static_cast<int>(std::lround(seconds / frameDt));
        for (int i = 0; i < frames; ++i) {
            frame(frameDt, [] { return CharacterInput{}; });
        }
    }
    // Until the character stands, aligned, on something (true), or `seconds` pass.
    template <typename Input>
    bool untilStanding(f32 seconds, f32 frameDt, Input&& input) {
        const int frames = static_cast<int>(std::lround(seconds / frameDt));
        for (int i = 0; i < frames; ++i) {
            frame(frameDt, input);
            if (y.character->isGrounded() && y.character->isAlignedToGravity()) {
                return true;
            }
        }
        return false;
    }
    bool untilStanding(f32 seconds, f32 frameDt = kFrame120) {
        return untilStanding(seconds, frameDt, [] { return CharacterInput{}; });
    }
    [[nodiscard]] Continuity done() {
        seen.healthLost = healthAtStart - y.game.rpg().resource(y.game.player(), rpg::Resource::Health);
        return seen;
    }
    ManifestationHandle field(const Vec3& center, f32 radius, const Vec3& direction, f32 scale = 1.0f, f32 duration = 0.0f) {
        GravityFieldDesc desc{};
        desc.center    = kCourt + center;
        desc.radius    = radius;
        desc.direction = direction;
        desc.scale     = scale;
        desc.duration  = duration;
        const ManifestationHandle made = y.game.arcana().castGravityField(77u, desc);
        AGI_EXPECT(!made.isNull());
        return made;
    }
    void end(ManifestationHandle handle) { y.game.arcana().end(handle, EndReason::Released); }
    // On the wall (its face is at x = 9), feet `height` metres over the floor, under a field that pulls to it.
    ManifestationHandle standOnWall(f32 height, f32 yaw = 0.0f, f32 pitch = 0.0f, CameraView view = CameraView::FirstPerson) {
        const ManifestationHandle pull = field({7.0f, height, 0.0f}, 4.0f, {1.0f, 0.0f, 0.0f});
        y.world.updateBroadphase();
        y.character->teleport(kCourt + Vec3{8.6f, height, 0.0f});
        y.character->setUpDirection({-1.0f, 0.0f, 0.0f});
        y.character->teleport(kCourt + Vec3{8.9f, height, 0.0f});
        camera.setView(view);
        camera.setLook(yaw, pitch);
        camera.snap();
        measuring = false;
        const bool stood = untilStanding(2.0f);
        AGI_EXPECT(stood && y.character->up().x < -0.999f);
        run(0.3f);
        begin();
        return pull;
    }
};

[[nodiscard]] std::string line(const char* name, const Continuity& c) {
    return std::format("\n  {:<34} view {:>4.0f} deg/s, {:>6.0f} deg/s2 | body {:>4.0f} deg/s, out of line {:.2f} s ({:.2f} s on the ground), "
                       "{:>4.1f} deg at landing | eyes {:>4.1f} cm from a wall at the nearest, jump {:.1f} cm | drift {:.1f} mm | landed at {:.1f} m/s, "
                       "health -{:.1f}",
                       name, math::degrees(c.viewRate), math::degrees(c.viewAccel), math::degrees(c.bodyRate), c.outOfLine, c.outOfLineGrounded,
                       math::degrees(c.landingError), c.eyeGap * 100.0f, std::max(c.eyeJump, 0.0f) * 100.0f, c.drift * 1000.0f, c.landingSpeed,
                       c.healthLost);
}

// What every run owes. The numbers are the view's own limits: it is held to
// them at every frame, of whatever length (measured: 360 deg/s and 2400 to
// 2406 deg/s2 in all of these runs).
void expectContinuous(const Player& p, const Continuity& c, bool roomToTurn = true) {
    const CharacterCameraConfig& view = p.camera.config();
    AGI_EXPECT(c.finite);
    // The view turns no faster than it is allowed, and gets there and away from there with a bounded acceleration.
    AGI_EXPECT(c.viewRate <= view.viewTurnMaxRate * 1.02f);
    AGI_EXPECT(c.viewAccel <= view.viewTurnAcceleration * 1.05f);
    // What the mouse asks is what the view has, in that frame.
    AGI_EXPECT(c.lookLate == 0u);
    // The body is not left out of line: a quarter turn takes it a third of a second, half a turn half a second.
    AGI_EXPECT(c.outOfLine <= 0.60f);
    if (roomToTurn) {
        AGI_EXPECT(c.outOfLineGrounded <= 0.10f);
        AGI_EXPECT(c.blocked == 0u);
    }
    // The eyes never jump, and the middle of the body goes on as gravity alone takes it.
    AGI_EXPECT(c.eyeJump <= 0.02f);
    AGI_EXPECT(c.drift <= 0.01f);
    AGI_EXPECT(c.eyeGap >= 0.10f);
}

// ---------------------------------------------------------------------------
// 1 and 6. Wall to floor, the field ending, from different heights
// ---------------------------------------------------------------------------
void testWallToFloorWhenTheFieldEnds() {
    std::string text;
    for (const f32 height : {1.4f, 2.0f, 3.5f, 6.0f}) {
        Player p;
        p.court();
        const ManifestationHandle pull = p.standOnWall(height, 0.0f, 0.0f);
        const f32 fall = p.local().y - 0.35f; // the capsule lies 0.35 m thick: this far to the floor
        p.end(pull);
        AGI_EXPECT(p.untilStanding(3.0f));
        p.run(0.5f);
        const Continuity c = p.done();
        text += line(std::format("standing {:.1f} m up the wall", height).c_str(), c);
        expectContinuous(p, c);
        AGI_EXPECT(p.y.character->up().y == 1.0f && std::fabs(p.local().y) < 0.02f);
        // It came down on its feet: with 1.4 m or more to fall there is time to turn.
        AGI_EXPECT(c.landingError <= math::radians(12.0f));
        // And the fall hurt by its speed, no less: v = sqrt(2 g h) of what the body fell.
        const f32 g = p.y.world.config().gravity.length() * p.y.character->config().gravityScale;
        AGI_EXPECT(c.landingSpeed >= 0.85f * std::sqrt(2.0f * g * std::max(fall - 0.9f, 0.0f)));
    }
    report("== 1 and 6. Wall to floor when the field ends ==" + text);
}

// ---------------------------------------------------------------------------
// 2. Wall to floor, walking out of the field's edge
// ---------------------------------------------------------------------------
void testWallToFloorOutOfTheEdge() {
    Player p;
    p.court();
    p.standOnWall(3.0f, 0.0f, 0.0f);
    // Along the wall (+Z): the field is 4 m of radius about z = 0.
    CharacterInput along{};
    along.move = {0.0f, 0.0f, 1.0f};
    for (int i = 0; i < 240 && p.local().z < 4.6f; ++i) {
        p.frame(kFrame120, [&] { return along; });
    }
    AGI_EXPECT(p.untilStanding(3.0f));
    p.run(0.5f);
    const Continuity c = p.done();
    report("== 2. Wall to floor, walking out of the field's edge ==" + line("3 m up, along the wall", c));
    expectContinuous(p, c);
    AGI_EXPECT(p.y.character->up().y == 1.0f && std::fabs(p.local().y) < 0.02f);
}

// ---------------------------------------------------------------------------
// 3 and 4. Ceiling to floor; changes of 90 and of 180 degrees
// ---------------------------------------------------------------------------
void testCeilingToFloorAndHalfTurns() {
    std::string text;
    {
        Player p;
        p.court();
        p.box({6.0f, 0.5f, 6.0f}, {-8.0f, 7.5f, 0.0f}); // a ceiling 7 m over the floor
        p.start({-8.0f, 0.02f, 0.0f});
        const ManifestationHandle lift = p.field({-8.0f, 3.5f, 0.0f}, 6.0f, {0.0f, 1.0f, 0.0f});
        p.measuring = false;
        AGI_EXPECT(p.untilStanding(4.0f) && p.y.character->up().y < -0.999f);
        p.run(0.3f);
        p.begin();
        p.end(lift);
        AGI_EXPECT(p.untilStanding(4.0f));
        p.run(0.5f);
        const Continuity c = p.done();
        text += line("ceiling to floor (7 m, half a turn)", c);
        expectContinuous(p, c);
        AGI_EXPECT(p.y.character->up().y == 1.0f && c.landingError <= math::radians(12.0f));
    }
    const f32 g = 14.715f;
    struct Change { const char* name; Vec3 first; Vec3 then; };
    const Change changes[] = {
        {"floor to wall, 90 degrees", {g, 0.0f, 0.0f}, {0.0f, -g, 0.0f}},
        {"floor to ceiling, 180 degrees", {0.0f, g, 0.0f}, {0.0f, -g, 0.0f}},
        {"wall to wall across, 180 degrees", {g, 0.0f, 0.0f}, {-g, 0.0f, 0.0f}},
        {"wall to ceiling, 90 degrees", {g, 0.0f, 0.0f}, {0.0f, g, 0.0f}},
    };
    for (const Change& change : changes) {
        Player p;
        p.court();
        p.box({0.5f, 7.0f, 20.0f}, {-9.5f, 7.0f, 0.0f}); // a wall across, and a ceiling
        p.box({20.0f, 0.5f, 20.0f}, {0.0f, 14.5f, 0.0f});
        p.start({0.0f, 0.02f, 0.0f}, 0.4f, 0.1f);
        p.y.character->setPersonalGravity(change.first);
        AGI_EXPECT(p.untilStanding(5.0f));
        p.run(0.4f);
        p.y.character->setPersonalGravity(change.then);
        AGI_EXPECT(p.untilStanding(5.0f));
        p.run(0.4f);
        const Continuity c = p.done();
        text += line(change.name, c);
        expectContinuous(p, c);
    }
    report("== 3 and 4. Ceiling to floor; changes of 90 and of 180 degrees ==" + text);
}

// ---------------------------------------------------------------------------
// 5. Fields that overlap
// ---------------------------------------------------------------------------
void testFieldsThatOverlap() {
    Player p;
    p.court();
    p.start({-4.0f, 0.02f, 0.0f}, math::radians(90.0f), 0.0f);
    // A light field (x from -2 to 10) and, inside it and later, a sideways one
    // (x from 2 to 10: the wall is in both; the later Directional one wins where both are).
    p.field({4.0f, 1.0f, 0.0f}, 6.0f, {}, 0.3f);
    const ManifestationHandle side = p.field({6.0f, 1.0f, 0.0f}, 4.0f, {1.0f, 0.0f, 0.0f});
    CharacterInput ahead{};
    ahead.move = {1.0f, 0.0f, 0.0f};
    for (int i = 0; i < 420; ++i) {
        p.frame(kFrame120, [&] { return ahead; });
    }
    AGI_EXPECT(p.untilStanding(3.0f) && p.y.character->up().x < -0.999f); // on the wall
    p.run(0.3f);
    // Walking in, gravity turned under its feet over the 0.6 m of the edge: the
    // body follows a direction that moves, standing on the floor for the first
    // of it. That is not a landing: no limit on the time on the ground here.
    const Continuity in = p.done();
    expectContinuous(p, in, false);
    AGI_EXPECT(in.blocked == 0u);
    p.begin();
    p.end(side);                       // back under the light field, and down
    AGI_EXPECT(p.untilStanding(6.0f));
    p.run(0.5f);
    const Continuity c = p.done();
    report("== 5. Fields that overlap ==" + line("light into sideways, walking in", in) + line("sideways ends, light is left", c));
    expectContinuous(p, c);
    AGI_EXPECT(p.y.character->up().y == 1.0f);
}

// ---------------------------------------------------------------------------
// 7. Landing with little room to turn
// ---------------------------------------------------------------------------
void testLandingWithLittleRoom() {
    std::string text;
    // Low on the wall: the body lies 25 cm over the floor when the field ends. No time to turn in the air.
    {
        Player p;
        p.court();
        const ManifestationHandle pull = p.standOnWall(0.6f, 0.0f, 0.0f);
        p.end(pull);
        AGI_EXPECT(p.untilStanding(3.0f));
        p.run(0.5f);
        const Continuity c = p.done();
        text += line("lying 25 cm over the floor", c);
        expectContinuous(p, c, false);
        AGI_EXPECT(p.y.character->up().y == 1.0f && std::fabs(p.local().y) < 0.02f);
    }
    // In an alley: another wall 2.1 m across from the one it stands on (the body is 1.8 m long).
    {
        Player p;
        p.court();
        p.box({0.5f, 7.0f, 20.0f}, {6.4f, 7.0f, 0.0f}); // its face at x = 6.9
        const ManifestationHandle pull = p.standOnWall(2.5f, 0.0f, 0.0f);
        p.end(pull);
        AGI_EXPECT(p.untilStanding(3.0f));
        p.run(0.5f);
        const Continuity c = p.done();
        text += line("in an alley 2.1 m wide", c);
        expectContinuous(p, c, false);
        AGI_EXPECT(p.y.character->up().y == 1.0f && std::fabs(p.local().y) < 0.02f);
    }
    // Under a ledge: a slab 1.2 m over the floor beside the wall, the body between the two when the field ends.
    {
        Player p;
        p.court();
        p.box({1.0f, 0.1f, 3.0f}, {7.9f, 1.9f, 0.0f}); // from 1.8 to 2.0 m up, 2 m out from the wall
        const ManifestationHandle pull = p.standOnWall(1.0f, 0.0f, 0.0f);
        p.end(pull);
        const bool stood = p.untilStanding(4.0f);
        p.run(0.5f);
        const Continuity c = p.done();
        text += line("under a ledge 1.8 m over the floor", c) + std::format(" | stood: {}, turns refused: {}", stood ? "yes" : "no", c.blocked);
        AGI_EXPECT(c.finite && c.eyeGap >= 0.10f && c.eyeJump <= 0.02f && c.lookLate == 0u);
        AGI_EXPECT(stood); // it ends on its feet, however long the ledge held it
    }
    report("== 7. Landing with little room to turn ==" + text);
}

// ---------------------------------------------------------------------------
// 8 and 9. Gravity changing while the view is turned; first and third person
// ---------------------------------------------------------------------------
void testTurningTheViewMeanwhile() {
    std::string text;
    for (const CameraView view : {CameraView::FirstPerson, CameraView::ThirdPerson}) {
        Player p;
        p.court();
        const ManifestationHandle pull = p.standOnWall(3.0f, 0.3f, 0.2f, view);
        int frames = 0;
        f32 worstLook = 0.0f; // rad: between where the view looks and where its angles in its frame say it looks
        const auto turning = [&] {
            // A hand on the mouse: round and up and down, a few degrees a frame.
            p.camera.addLook(math::radians(3.0f), math::radians(1.5f) * std::sin(static_cast<f32>(frames) * 0.11f));
            ++frames;
            return CharacterInput{};
        };
        for (int i = 0; i < 30; ++i) {
            p.frame(kFrame120, turning);
        }
        p.end(pull);
        for (int i = 0; i < 300; ++i) {
            p.frame(kFrame120, turning);
            // The look is the frame's own angles, exactly: nothing of the automatic turn is taken out of or added to them.
            const f32 cp      = std::cos(p.camera.pitch());
            const Vec3 inFrame = p.camera.frame().rotate({std::sin(p.camera.yaw()) * cp, -std::sin(p.camera.pitch()), std::cos(p.camera.yaw()) * cp});
            worstLook = std::max(worstLook, angle(inFrame.normalized(), p.camera.lookDirection()));
        }
        const Continuity c = p.done();
        text += line(view == CameraView::FirstPerson ? "first person, the view turning" : "third person, the view turning", c);
        expectContinuous(p, c);
        AGI_EXPECT(worstLook < 1.0e-3f);
        AGI_EXPECT(p.y.character->up().y == 1.0f && p.y.character->isGrounded());
        // Upright again, the view's frame is the world's: nothing is left of the turn but the angles the player has.
        const Quat frame = p.camera.frame();
        AGI_EXPECT(frame.x == 0.0f && frame.y == 0.0f && frame.z == 0.0f);
    }
    report("== 8 and 9. Gravity changing while the view is turned, in both views ==" + text);
}

// ---------------------------------------------------------------------------
// 10. Frame rates
// ---------------------------------------------------------------------------
void testAtEveryFrameRate() {
    std::string text;
    struct Rate { const char* name; f32 hz; };
    bool hasFirst = false;
    f32 firstLanding = 0.0f, firstOutOfLine = 0.0f;
    Vec3 firstFeet{};
    for (const Rate& rate : {Rate{"60 frames a second", 60.0f}, Rate{"120", 120.0f}, Rate{"240", 240.0f}, Rate{"uneven (37 to 240)", 0.0f}}) {
        Player p;
        p.court();
        const ManifestationHandle pull = p.standOnWall(3.0f, 0.0f, 0.0f);
        p.end(pull);
        constexpr f32 uneven[] = {144.0f, 37.0f, 240.0f, 90.0f, 61.0f};
        bool stood = false;
        f32 time   = 0.0f;
        for (int i = 0; i < 2000 && time < 3.0f; ++i) {
            const f32 dt = 1.0f / (rate.hz > 0.0f ? rate.hz : uneven[i % 5]);
            p.frame(dt, [] { return CharacterInput{}; });
            time += dt;
            stood = stood || (p.y.character->isGrounded() && p.y.character->isAlignedToGravity());
        }
        const Continuity c = p.done();
        text += line(rate.name, c);
        AGI_EXPECT(stood);
        // (A frame of 1/37 s holds three ticks and the next one, of 1/240 s, none: the view is held to its limits all the same.)
        const CharacterCameraConfig& view = p.camera.config();
        AGI_EXPECT(c.finite && c.lookLate == 0u && c.blocked == 0u);
        AGI_EXPECT(c.viewRate <= view.viewTurnMaxRate * 1.02f);
        AGI_EXPECT(c.viewAccel <= view.viewTurnAcceleration * 1.05f);
        AGI_EXPECT(c.outOfLine <= 0.60f && c.outOfLineGrounded <= 0.10f);
        AGI_EXPECT(c.eyeJump <= 0.03f && c.drift <= 0.01f);
        // The simulation is the same whatever the frames: the same landing at
        // the same place after the same time out of line, to the bit. (The
        // view is drawn; nothing of it goes back into the body.)
        p.run(0.5f);
        if (!hasFirst) {
            hasFirst       = true;
            firstLanding   = c.landingSpeed;
            firstOutOfLine = c.outOfLine;
            firstFeet      = p.local();
        }
        AGI_EXPECT(c.landingSpeed == firstLanding && c.outOfLine == firstOutOfLine);
        AGI_EXPECT(p.local().x == firstFeet.x && p.local().y == firstFeet.y && p.local().z == firstFeet.z);
        text += std::format(" | ends at x {:.4f}", p.local().x);
    }
    report("== 10. Frame rates ==" + text);
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report = g_report || std::strcmp(argv[i], "--report") == 0;
    }
    testWallToFloorWhenTheFieldEnds();
    testWallToFloorOutOfTheEdge();
    testCeilingToFloorAndHalfTurns();
    testFieldsThatOverlap();
    testLandingWithLittleRoom();
    testTurningTheViewMeanwhile();
    testAtEveryFrameRate();
    report(std::format("== Cost (this machine, this build; not judged) ==\n  CharacterController::update: {:.2f} us a tick while turning ({} ticks), {:.2f} us otherwise ({} ticks)\n"
                       "  CharacterCamera::update:     {:.2f} us a frame while the view turns ({} frames), {:.2f} us otherwise ({} frames)",
                       g_turningUs / static_cast<f64>(std::max<u64>(g_turningTicks, 1)), g_turningTicks,
                       g_steadyUs / static_cast<f64>(std::max<u64>(g_steadyTicks, 1)), g_steadyTicks,
                       g_viewTurningUs / static_cast<f64>(std::max<u64>(g_viewTurningFrames, 1)), g_viewTurningFrames,
                       g_viewSteadyUs / static_cast<f64>(std::max<u64>(g_viewSteadyFrames, 1)), g_viewSteadyFrames));
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "gravity continuity tests: OK\n";
    return 0;
}
