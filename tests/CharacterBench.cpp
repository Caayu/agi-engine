// What a tick of the character and a frame of its camera cost, for comparing
// two versions of the engine (v0.6.7B: the gravity frame must cost nothing
// while gravity is the world's). Not a test: nothing is asserted. It uses only
// what the controller has had since v0.5, so the same file builds against an
// older tree (copy it there with its CMake entry).
//
// A small yard: a floor, walls, steps, ramps and crates. Four scripts:
//   stand   at rest on the floor
//   walk    walking and running a winding path, into walls and over steps
//   jump    the same with a jump every 0.7 s
//   camera  CharacterCamera::update in third person, per frame of the walk
// Each is run `--rounds` times (default 9) of `--ticks` ticks (default 24000,
// 200 s of play); the figure of a round is the mean of the timed call, the
// figure printed is the median of the rounds, with the fastest and slowest.
// `--json PATH` also writes them.
#include "agi/Engine.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;
using Clock = std::chrono::steady_clock;

constexpr f32 kDt = 1.0f / 120.0f;

void buildYard(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    world.createBody(BodyType::Static, Collider::makeBox({40.0f, 0.5f, 40.0f}), stone, {0.0f, -0.5f, 0.0f});
    u32 seed = 0x0C0FFEEu;
    const auto next = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<f32>((seed >> 8) & 0xFFFFu) / 65535.0f;
    };
    for (int i = 0; i < 48; ++i) {
        const f32 x = (next() - 0.5f) * 60.0f;
        const f32 z = (next() - 0.5f) * 60.0f;
        if (std::hypot(x, z) < 3.0f) {
            continue; // the start is clear
        }
        switch (i % 4) {
            case 0: // a wall
                world.createBody(BodyType::Static, Collider::makeBox({1.5f + next(), 1.4f, 0.2f}), stone, {x, 1.4f, z},
                                 Quat::fromAxisAngle(Vec3::unitY(), next() * 3.0f));
                break;
            case 1: // a step
                world.createBody(BodyType::Static, Collider::makeBox({1.2f, 0.125f, 1.2f}), stone, {x, 0.125f, z});
                break;
            case 2: // a ramp
                world.createBody(BodyType::Static, Collider::makeBox({1.6f, 0.1f, 1.2f}), stone, {x, 0.5f, z},
                                 Quat::fromAxisAngle(Vec3::unitZ(), math::radians(18.0f)));
                break;
            default: // a crate
                world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {x, 0.31f, z});
                break;
        }
    }
}

struct Result {
    std::string  name;
    f64          median{0.0};
    f64          fastest{0.0};
    f64          slowest{0.0};
    u64          where{0}; // the bits of where the character ended: two versions that print the same walked the same walk
};

Result run(const char* name, int script, int rounds, int ticks) {
    std::vector<f64> means;
    u64 where = 0;
    for (int round = 0; round < rounds; ++round) {
        PhysicsWorld world{};
        world.config().fixedDeltaTime = kDt;
        buildYard(world);
        CharacterController character{world};
        character.teleport({0.0f, 0.02f, 0.0f});
        CharacterCamera camera;
        camera.setView(CameraView::ThirdPerson);
        const QueryFilter filter = character.queryFilter(kQueryStatic | kQueryKinematic);
        f64 total  = 0.0;
        int timed  = 0;
        const int warmup = ticks / 12;
        for (int i = 0; i < ticks + warmup; ++i) {
            const f32 t = static_cast<f32>(i) * kDt;
            CharacterInput in{};
            if (script != 0) {
                in.move   = {std::sin(t * 0.37f), 0.0f, std::cos(t * 0.23f)};
                in.sprint = (i / 480) % 2 == 1;
                in.crouch = (i / 1200) % 5 == 4;
            }
            if (script == 2) {
                in.jumpPressed = i % 84 == 0;
                in.jumpHeld    = true;
            }
            if (script == 3) {
                character.update(in, kDt);
                world.stepFixed(kDt);
                camera.addLook(0.002f, 0.0004f * std::sin(t));
                CharacterCameraTarget target{};
                target.feetPosition = character.position();
                target.up           = character.up();
                target.velocity     = character.relativeVelocity();
                target.grounded     = character.isGrounded();
                const auto t0 = Clock::now();
                camera.update(target, world, filter, kDt);
                const auto t1 = Clock::now();
                if (i >= warmup) {
                    total += std::chrono::duration<f64, std::micro>(t1 - t0).count();
                    ++timed;
                }
                continue;
            }
            const auto t0 = Clock::now();
            character.update(in, kDt);
            const auto t1 = Clock::now();
            if (i >= warmup) {
                total += std::chrono::duration<f64, std::micro>(t1 - t0).count();
                ++timed;
            }
            world.stepFixed(kDt);
        }
        means.push_back(total / std::max(timed, 1));
        const Vec3 end = character.position();
        u32 bits[3]{};
        std::memcpy(bits, &end, sizeof(bits));
        where = (static_cast<u64>(bits[0]) * 0x9E3779B97F4A7C15ull) ^ (static_cast<u64>(bits[1]) << 21) ^ (static_cast<u64>(bits[2]) << 42) ^ bits[2];
    }
    std::sort(means.begin(), means.end());
    return {name, means[means.size() / 2], means.front(), means.back(), where};
}

} // namespace

int main(int argc, char** argv) {
    int rounds = 9;
    int ticks  = 24000;
    const char* json = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--rounds") == 0 && i + 1 < argc) rounds = std::max(std::atoi(argv[++i]), 1);
        else if (std::strcmp(argv[i], "--ticks") == 0 && i + 1 < argc) ticks = std::max(std::atoi(argv[++i]), 120);
        else if (std::strcmp(argv[i], "--json") == 0 && i + 1 < argc) json = argv[++i];
    }
    const Result results[] = {run("character.update_stand", 0, rounds, ticks), run("character.update_walk", 1, rounds, ticks),
                              run("character.update_jump", 2, rounds, ticks), run("character.camera_third_person", 3, rounds, ticks)};
    for (const Result& r : results) {
        std::printf("%-34s %8.3f us   (%.3f .. %.3f over %d rounds of %d ticks)   end %016llx\n", r.name.c_str(), r.median, r.fastest,
                    r.slowest, rounds, ticks, static_cast<unsigned long long>(r.where));
    }
    if (json != nullptr) {
        std::FILE* file = nullptr;
        if (fopen_s(&file, json, "w") == 0 && file != nullptr) {
            std::fprintf(file, "{\n");
            for (usize i = 0; i < std::size(results); ++i) {
                std::fprintf(file, "  \"%s\": {\"medianUs\": %.4f, \"fastestUs\": %.4f, \"slowestUs\": %.4f}%s\n", results[i].name.c_str(),
                             results[i].median, results[i].fastest, results[i].slowest, i + 1 < std::size(results) ? "," : "");
            }
            std::fprintf(file, "}\n");
            std::fclose(file);
        }
    }
    return 0;
}
