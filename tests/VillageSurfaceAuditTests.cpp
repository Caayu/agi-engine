// v0.6.7C-R1 — what is solid against what is drawn, surface by surface.
//
// agi_village_collision_tests (v0.5.3) keeps every collider inside the BOUNDS
// of its model. That is not enough once a player can fall towards a wall or a
// roof: the box of a cottage was inside the bounds of the cottage and still
// 1.2 m under its ridge and 0.8 m over its eaves. This test looks at the
// surfaces themselves.
//
// For every archetype a static object uses, where the first such object of
// each scale stands (its rotation and scale included): rays on a grid, from
// five sides (not from under the ground), against the triangles of the model
// and against the bodies the scene makes for it. Where both are hit, the
// difference is how far what is drawn stands out of what is solid ("drawn
// proud": a blade or an eye goes into it) or the other way round ("solid
// proud": an obstacle nobody sees). Where only one is hit, that is the whole
// of it ("drawn only", "solid only").
//
// Three kinds of archetype, three demands:
//   declared   colliders written in the .scene (every building): the same
//              surface, within kTolerance, on all but kSliver of the rays
//   fitted     no collider declared, so one box about the model (props, by
//              the decision of v0.5.3): nothing drawn outside what is solid.
//              The air inside the box is reported, not demanded
//   listed     kExceptions: what is knowingly an approximation, with the
//              reason and the measurement it may not exceed
//
// `--report` prints every archetype's measurements.

#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "../sandbox/src/village/VisualWorld.hpp"
#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void fail(const std::string& message) {
    std::cerr << "[FAIL] " << message << "\n";
    ++g_failures;
}
void report(const std::string& message) {
    if (g_report) {
        std::cout << message << "\n";
    }
}

[[nodiscard]] std::filesystem::path findVillageAssetsDir() {
    std::filesystem::path dir = std::filesystem::current_path();
    for (int i = 0; i < 5; ++i) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "assets" / "village" / "kenney", ec)) {
            return std::filesystem::weakly_canonical(dir / "assets" / "village", ec);
        }
        dir = dir.parent_path();
    }
    return std::filesystem::current_path() / "assets" / "village";
}

// What a set of rays found.
struct Surface {
    u32 rays{0};          // that met the model or the bodies
    u32 drawnOnly{0};     // met the model and no body
    u32 solidOnly{0};     // met a body and no triangle
    u32 drawnProud{0};    // both, the model nearer by more than the tolerance
    u32 solidProud{0};    // both, the body nearer by more than the tolerance
    f32 maxDrawnProud{0}; // m
    f32 maxSolidProud{0}; // m
    Vec3 worstDrawn{};    // where
    Vec3 worstSolid{};

    [[nodiscard]] f32 share(u32 count) const noexcept { return rays > 0u ? 100.0f * static_cast<f32>(count) / static_cast<f32>(rays) : 0.0f; }
};

constexpr f32 kStep      = 0.097f; // m between rays (not a round number: models are, and a ray along an edge measures nothing)
constexpr f32 kPhase     = 0.031f; // m: where the first ray is
constexpr f32 kTolerance = 0.06f; // m: a difference under this is the same surface

// Rays from the six sides of `box` (grown by a margin), through it.
void measure(const village::VisualWorld& drawn, const PhysicsWorld& solid, const AABB& box, const Quat& frame, const Vec3& origin,
             Surface& out) {
    // Nothing is measured under the ground the thing stands on (y = 0 of its
    // model): a boulder is half buried, and nobody is there.
    const Vec3 lo{box.min.x - 0.25f, std::max(box.min.y, 0.0f), box.min.z - 0.25f};
    const Vec3 hi = box.max + Vec3{0.25f};
    const auto component = [](const Vec3& v, int i) { return i == 0 ? v.x : (i == 1 ? v.y : v.z); };
    for (int along = 0; along < 3; ++along) {
        const int u = (along + 1) % 3, w = (along + 2) % 3;
        const f32 depth = component(hi, along) - component(lo, along);
        for (int side = 0; side < 2; ++side) {
            if (along == 1 && side == 0) {
                continue; // from under the ground: nobody is there, and models have no underside
            }
            for (f32 a = component(lo, u) + kPhase; a < component(hi, u); a += kStep) {
                for (f32 b = component(lo, w) + kPhase; b < component(hi, w); b += kStep) {
                    f32 p[3]{};
                    p[along] = side == 0 ? component(lo, along) : component(hi, along);
                    p[u]     = a;
                    p[w]     = b;
                    f32 d[3]{};
                    d[along] = side == 0 ? 1.0f : -1.0f;
                    const Vec3 from = origin + frame.rotate(Vec3{p[0], p[1], p[2]});
                    const Vec3 dir  = frame.rotate(Vec3{d[0], d[1], d[2]});
                    const village::VisualHit seen = drawn.raycast(from, dir, depth);
                    const RaycastHit felt         = solid.raycast(from, dir, depth);
                    if (!seen.hit && !felt.hit) {
                        continue;
                    }
                    ++out.rays;
                    if (seen.hit && !felt.hit) {
                        ++out.drawnOnly;
                        continue;
                    }
                    if (felt.hit && !seen.hit) {
                        ++out.solidOnly;
                        continue;
                    }
                    const f32 proud = felt.distance - seen.distance; // > 0: what is drawn is nearer
                    if (proud > kTolerance) {
                        ++out.drawnProud;
                        if (proud > out.maxDrawnProud) {
                            out.maxDrawnProud = proud;
                            out.worstDrawn    = seen.point;
                        }
                    } else if (-proud > kTolerance) {
                        ++out.solidProud;
                        if (-proud > out.maxSolidProud) {
                            out.maxSolidProud = -proud;
                            out.worstSolid    = felt.point;
                        }
                    }
                }
            }
        }
    }
}

// What an archetype may differ by, in % of its rays. The default is for what
// a player can stand on, lean on and strike: nothing drawn without being
// solid and nothing solid without being drawn, beyond the tolerance, on more
// than a sliver of the rays (a ray along an edge or through the tip of a
// spire measures the grid, not the building).
constexpr f32 kSliver = 0.2f;
struct Budget {
    f32 drawnOnly{kSliver};
    f32 solidOnly{kSliver};
    f32 drawnProud{kSliver};
    f32 solidProud{kSliver};
    const char* why{""};
};

// Knowingly approximate. A number here is what was measured when the
// exception was written, rounded up: it may get better, not worse.
[[nodiscard]] const std::map<std::string, Budget>& exceptions() {
    static const std::map<std::string, Budget> table{
        // The foliage of a pine is not solid (one walks under and through the
        // boughs: making it solid would close paths of the village). The trunk is exact.
        // v0.7.1: the boughs are cards of a photographed branch, wider and lower than
        // the cones were: almost every ray that meets the tree meets a card (96.8 %).
        {"pine_tall", {97.5f, kSliver, 6.0f, kSliver, "foliage is not solid"}},
        {"pine_med", {97.5f, kSliver, 6.0f, kSliver, "foliage is not solid"}},
        // Lumps with dents: eight hulls of at most 32 vertices each, about the
        // middle of the model (one box inside the lump before v0.6.7C-R1). The
        // shares are of the largest instance in the scene: the tolerance is in
        // metres and the rocks are scaled up to 1.8.
        {"boulder", {7.0f, 1.0f, 14.0f, 5.5f, "a lump: eight hulls"}},
        {"rock_large", {5.0f, 12.5f, 13.0f, 46.0f, "a lump: eight hulls"}},
        {"rock_wide", {3.0f, 9.0f, 17.5f, 39.0f, "a lump: eight hulls"}},
        // The two steps of the altar are drawn round with a rim that slopes 15 cm;
        // they are solid as sixteen upright sides (boxes, so that the step is
        // climbed), half way up that slope: 7.5 cm out at the top, 7.5 cm in at
        // the ground. Four boxes a step before v0.6.7C-R1 (20 % of the rays).
        {"runestone_altar", {4.0f, kSliver, 8.0f, 7.0f, "round steps as sixteen upright sides"}},
    };
    return table;
}

struct Village {
    std::filesystem::path assetsDir;
    SceneManifest         manifest{};
    bool                  ok{false};
    Village() {
        assetsDir = findVillageAssetsDir();
        std::string err;
        ok = village::ensureVillageAssetsOnDisk(assetsDir, &err) && manifest.loadFromFile(assetsDir / "nordic_village.scene", &err);
        if (!ok) {
            fail("village scene did not load: " + err);
        }
    }
};

void testSurfacesOfEveryStaticArchetype(const Village& v) {
    // The first static object of each archetype at each scale: where it stands, as it stands.
    std::map<std::string, const SceneObjectDesc*> statics;
    for (const SceneObjectDesc& obj : v.manifest.objects()) {
        if (obj.role == SceneObjectRole::Static) {
            statics.emplace(std::format("{} {:.3f} {:.3f} {:.3f}", obj.archetypeId, obj.scale.x, obj.scale.y, obj.scale.z), &obj);
        }
    }
    report("archetype (object)                        rays   drawn-only  solid-only  drawn-proud (max)   solid-proud (max)");
    u32 measured = 0;
    for (const auto& [key, object] : statics) {
        const std::string& id          = object->archetypeId;
        const SceneArchetypeDesc* arch = v.manifest.findArchetype(id);
        if (arch == nullptr) {
            continue;
        }
        GltfModelData data{};
        std::string err;
        if (!loadGltfModelData(v.assetsDir / arch->modelRelativePath, data, &err, GltfLoadOptions{GltfImageLoading::None})) { // triangles only
            fail("model of '" + id + "' did not load: " + err);
            continue;
        }
        village::VisualWorld drawn;
        if (!drawn.addModel(v.assetsDir / arch->modelRelativePath, id, object->position, object->rotation, object->scale, &err)) {
            fail("model of '" + id + "' did not load: " + err);
            continue;
        }
        drawn.finish();
        PhysicsWorld solid;
        v.manifest.createObjectBodies(solid, *object, data.modelBounds);
        solid.updateBroadphase();

        // The rays are cast in the object's own frame: along its walls, not across them.
        AABB box{{data.modelBounds.min.x * object->scale.x, data.modelBounds.min.y * object->scale.y, data.modelBounds.min.z * object->scale.z},
                 {data.modelBounds.max.x * object->scale.x, data.modelBounds.max.y * object->scale.y, data.modelBounds.max.z * object->scale.z}};
        Surface s{};
        measure(drawn, solid, box, object->rotation, object->position, s);
        ++measured;

        const bool fitted   = arch->colliders.empty();
        const auto found    = exceptions().find(id);
        Budget budget       = found != exceptions().end() ? found->second : Budget{};
        if (fitted && found == exceptions().end()) {
            budget.solidOnly  = 100.0f; // the air inside the box: reported
            budget.solidProud = 100.0f;
            budget.why        = "a box fitted to the model";
        }
        // (Two rays are never a surface: the tip of a spire on a small thing.)
        const auto ok         = [&](u32 count, f32 allowed) { return count <= 2u || s.share(count) <= allowed; };
        const bool within     = ok(s.drawnOnly, budget.drawnOnly) && ok(s.solidOnly, budget.solidOnly) && ok(s.drawnProud, budget.drawnProud) &&
                                ok(s.solidProud, budget.solidProud);
        const std::string row = std::format("{:<40} {:>6}   {:>6.1f} %    {:>6.1f} %    {:>6.1f} % ({:.2f} m)    {:>6.1f} % ({:.2f} m)  {}{}",
                                            std::format("{} ({})", id, object->name), s.rays, s.share(s.drawnOnly), s.share(s.solidOnly),
                                            s.share(s.drawnProud), s.maxDrawnProud, s.share(s.solidProud), s.maxSolidProud, within ? "" : "OUT ",
                                            budget.why[0] != '\0' ? std::format("[{}]", budget.why) : std::string{});
        report(row);
        if (!within) {
            fail("surfaces of '" + id + "' differ: " + row + std::format(" (drawn worst at {:.2f} {:.2f} {:.2f}, solid worst at {:.2f} {:.2f} {:.2f})",
                                                                          s.worstDrawn.x, s.worstDrawn.y, s.worstDrawn.z, s.worstSolid.x,
                                                                          s.worstSolid.y, s.worstSolid.z));
        }
    }
    if (measured < 20u) {
        fail(std::format("only {} archetypes were measured", measured));
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report = g_report || std::strcmp(argv[i], "--report") == 0;
    }
    const Village v;
    if (v.ok) {
        testSurfacesOfEveryStaticArchetype(v);
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "village surface audit: OK\n";
    return 0;
}
