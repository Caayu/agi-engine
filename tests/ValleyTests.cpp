// The Northern Valley (the game's world, assets/valley/northern_valley.scene), headless:
//   1. the scene loads, and the five inhabitants who talk are in it;
//   2. the solid ground is the ground drawn: a ray down hits the heightfield exactly where the
//      grid's convex split says (the drawn mesh uses that split, valley_world.js);
//   3. the things that can be taken lie still where they were put (nothing floats, nothing slides);
//   4. a walker comes down the forest trail from the spawn, over the shoulder, through the gate and
//      into the tavern by the real character controller, without being stopped.
#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace agi;
using math::Vec3;

int g_failures = 0;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

constexpr f32 kDt = 1.0f / 120.0f;

[[nodiscard]] std::filesystem::path findValleyScene() {
    std::filesystem::path dir = std::filesystem::current_path();
    for (int up = 0; up < 4; ++up) {
        const std::filesystem::path candidate = dir / "assets" / "valley" / "northern_valley.scene";
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
        dir = dir.parent_path();
    }
    return std::filesystem::current_path() / "assets" / "valley" / "northern_valley.scene";
}

struct Valley {
    PhysicsWorld               world{};
    SceneManifest              manifest{};
    std::vector<SceneBodyInfo> bodies;
    bool                       loaded{false};

    Valley() {
        std::string err;
        const bool read = manifest.loadFromFile(findValleyScene(), &err);
        if (!read) std::cerr << err << "\n";
        AGI_EXPECT(read);
        world.config().fixedDeltaTime = kDt;
        const bool made = read && manifest.instantiatePhysicsOnly(world, &err, &bodies);
        if (read && !made) std::cerr << err << "\n";
        AGI_EXPECT(made);
        loaded = read && made;
    }

    [[nodiscard]] std::string nameOf(BodyHandle body) const {
        for (const SceneBodyInfo& info : bodies) {
            if (info.body == body) return info.name;
        }
        return "unnamed body";
    }
};

void testInhabitants(const Valley& v) {
    for (const char* who : {"social_person_eirik", "social_person_ragnhild", "social_person_torvald", "social_person_solveig",
                            "social_person_halvard"}) {
        const bool present = std::any_of(v.bodies.begin(), v.bodies.end(), [&](const SceneBodyInfo& i) { return i.name == who; });
        if (!present) std::cerr << "missing " << who << "\n";
        AGI_EXPECT(present);
    }
    // The laboratory stays out of the game's world: no bench fixtures, no yard people.
    const bool bench = std::any_of(v.bodies.begin(), v.bodies.end(), [](const SceneBodyInfo& i) {
        return i.name.rfind("target_", 0) == 0 || i.name.rfind("emitter_", 0) == 0 || i.name.rfind("station_", 0) == 0 ||
               i.name.find("explosive") != std::string::npos || i.name.rfind("social_person_ulf", 0) == 0;
    });
    AGI_EXPECT(!bench);
}

void testGroundIsDrawn(const Valley& v) {
    AGI_EXPECT(!v.manifest.heightfields().empty());
    if (v.manifest.heightfields().empty()) return;
    const SceneHeightfieldDesc& field = v.manifest.heightfields().front();
    u32 rng = 2024u, compared = 0;
    f32 worst = 0.0f;
    for (int i = 0; i < 4000; ++i) {
        rng = rng * 1664525u + 1013904223u;
        const f32 x = field.originX + 3.0f + (field.cell * field.nx - 6.0f) * static_cast<f32>(rng >> 8) / 16777216.0f;
        rng = rng * 1664525u + 1013904223u;
        const f32 z = field.originZ + 3.0f + (field.cell * field.nz - 6.0f) * static_cast<f32>(rng >> 8) / 16777216.0f;
        const RaycastHit hit = v.world.raycast({x, 400.0f, z}, {0.0f, -1.0f, 0.0f}, 800.0f);
        if (!hit.hit || v.nameOf(hit.body) != field.name) continue; // a tree, a roof, a stone first
        worst = std::max(worst, std::fabs(hit.point.y - field.heightAt(x, z)));
        ++compared;
    }
    std::cout << std::format("ground: {} rays reached the ground, worst difference from the drawn surface {:.4f} m\n", compared, worst);
    AGI_EXPECT(compared > 2500u);
    AGI_EXPECT(worst < 0.01f);
}

void testItemsLieStill(Valley& v) {
    struct Start { BodyHandle body; Vec3 at; std::string name; };
    std::vector<Start> items;
    for (const SceneBodyInfo& info : v.bodies) {
        if (info.role != SceneObjectRole::Dynamic) continue;
        if (const RigidBody* b = v.world.getBody(info.body)) items.push_back({info.body, b->position, info.name});
    }
    AGI_EXPECT(items.size() >= 10u);
    for (int i = 0; i < 360; ++i) v.world.stepFixed(kDt);
    f32 worst = 0.0f;
    for (const Start& s : items) {
        const RigidBody* b = v.world.getBody(s.body);
        const f32 moved = b ? (b->position - s.at).length() : 99.0f;
        if (moved > 0.03f) std::cerr << std::format("{} moved {:.3f} m after 3 s\n", s.name, moved);
        worst = std::max(worst, moved);
    }
    std::cout << std::format("items: {} lie where they were put (worst {:.4f} m in 3 s)\n", items.size(), worst);
    AGI_EXPECT(worst <= 0.03f);
}

void testWalkDownTheTrail(Valley& v) {
    // The trail as valley_world.js draws it (its control points), the street, the tavern's door.
    const f32 route[][2] = {{-46, -246}, {-40, -222}, {-26, -200}, {-31, -176}, {-20, -152}, {-6, -130}, {6, -110}, {14, -92}, {17, -80},
                            {12, -70},   {3, -62},    {9, -52},    {4, -42},    {1, -30},    {2, -16},   {2, -4},    {1, 6},    {-2, 15},
                            {-5.5f, 22.5f}, {-5.5f, 25.5f}, {-5.5f, 28.5f}};
    CharacterController walker(v.world);
    walker.teleport(v.manifest.spawnPosition() + Vec3{0.0f, 0.1f, 0.0f});
    for (int i = 0; i < 60; ++i) {
        walker.update(CharacterInput{}, kDt);
        v.world.stepFixed(kDt);
    }
    usize next = 0;
    f32 bestDistance = 1e9f, sinceProgress = 0.0f, elapsed = 0.0f;
    std::string blocker;
    bool stuck = false;
    while (next < std::size(route) && elapsed < 240.0f) {
        const Vec3 p = walker.position();
        const Vec3 to{route[next][0] - p.x, 0.0f, route[next][1] - p.z};
        const f32 d = to.length();
        if (d < (next + 1 == std::size(route) ? 0.8f : 2.2f)) {
            ++next;
            bestDistance = 1e9f;
            sinceProgress = 0.0f;
            continue;
        }
        if (d < bestDistance - 0.25f) {
            bestDistance = d;
            sinceProgress = 0.0f;
        } else if ((sinceProgress += kDt) > 5.0f) {
            stuck = true;
            break;
        }
        CharacterInput in{};
        in.move   = to / d;
        in.facing = in.move;
        walker.update(in, kDt);
        const CharacterDebugInfo& debug = walker.debugInfo();
        for (u32 c = 0; c < debug.contactCount; ++c) {
            if (debug.contacts[c].kind == CharacterContact::Kind::Wall || debug.contacts[c].kind == CharacterContact::Kind::Steep) {
                blocker = v.nameOf(debug.contacts[c].body);
            }
        }
        v.world.stepFixed(kDt);
        elapsed += kDt;
    }
    const Vec3 end = walker.position();
    std::cout << std::format("walk: reached {} of {} points in {:.1f} s, at ({:.1f}, {:.2f}, {:.1f}){}\n", next, std::size(route), elapsed, end.x,
                             end.y, end.z, stuck ? std::format(", stopped by {}", blocker) : std::string{});
    AGI_EXPECT(!stuck);
    AGI_EXPECT(next == std::size(route));
    AGI_EXPECT(std::isfinite(end.x + end.y + end.z));
}

} // namespace

int main() {
    Valley v;
    if (v.loaded) {
        testInhabitants(v);
        testGroundIsDrawn(v);
        testItemsLieStill(v);
        testWalkDownTheTrail(v);
    }
    if (g_failures == 0) {
        std::cout << "[PASS] Northern Valley: inhabitants, ground, items at rest, the walk from the forest to the tavern\n";
        return 0;
    }
    std::cerr << "[FAIL] " << g_failures << " assertion(s) failed\n";
    return 1;
}
