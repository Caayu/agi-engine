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
//
// `--report` prints the measurements.

#include "VillageYardHarness.hpp"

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
            now.direction = carry(upBefore, upNow, lookBefore).rotate(lookBefore);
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

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report = g_report || std::strcmp(argv[i], "--report") == 0;
    }
    testTheSwordIsAskedForWhereTheCharacterIs();
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "world integration tests: OK\n";
    return 0;
}
