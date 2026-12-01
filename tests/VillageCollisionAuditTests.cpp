// v0.5.3 — the physical village must be the village the player sees.
//
// Audits the real `assets/village/nordic_village.scene` and the real models
// it references, without a window:
//   - archetype colliders against the bounds of their glTF models (a collider
//     that sticks out of its model is an invisible obstacle; a dynamic
//     collider whose base is not the model's base makes the prop float);
//   - the terrain colliders against the triangles of nordic_terrain.glb
//     (holes, invisible walls and steps the eye cannot see);
//   - every prop against the surface under it, at load and after settling;
//   - a reload: same bodies, nothing left behind, nothing placed twice.
//
// `--report` prints every measurement instead of only the failures.

#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

void fail(const std::string& message) {
    std::cerr << "[FAIL] " << message << "\n";
    ++g_failures;
}

void report(const std::string& message) {
    if (g_report) {
        std::cout << message << "\n";
    }
}

constexpr f32 kDt = 1.0f / 120.0f;

[[nodiscard]] std::filesystem::path findVillageAssetsDir() {
    const std::filesystem::path candidates[] = {
        std::filesystem::current_path() / "assets" / "village",
        std::filesystem::current_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path() / "assets" / "village",
        std::filesystem::current_path().parent_path().parent_path().parent_path() / "assets" / "village",
    };
    for (const auto& dir : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "polyhaven", ec) || std::filesystem::exists(dir / "kenney", ec)) {
            return std::filesystem::weakly_canonical(dir, ec);
        }
    }
    return std::filesystem::current_path() / "assets" / "village";
}

[[nodiscard]] AABB mergeAabb(const AABB& a, const AABB& b) noexcept {
    return {{std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)},
            {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)}};
}

[[nodiscard]] AABB colliderLocalAabb(const ArchetypeColliderDesc& c) noexcept {
    if (c.type == ColliderType::Hull && !c.points.empty()) {
        // v0.6.7C-R1: a hull is where its points are.
        AABB box{c.points[0], c.points[0]};
        for (const Vec3& p : c.points) {
            box = mergeAabb(box, AABB{p, p});
        }
        return box;
    }
    const Collider shape = (c.type == ColliderType::Sphere) ? Collider::makeSphere(c.radius) : Collider::makeBox(c.halfExtents);
    return shape.computeWorldAABB(c.localOffset, c.localRotation);
}

// The scene, its models' bounds and which archetypes are solid or dynamic.
struct Village {
    std::filesystem::path                 assetsDir;
    SceneManifest                         manifest{};
    std::unordered_map<std::string, AABB> modelBounds; // archetype id -> bounds in model space
    std::unordered_map<std::string, bool> usedDynamic; // archetype id -> some object is dynamic
    bool                                  ok{false};

    Village() {
        assetsDir = findVillageAssetsDir();
        std::string err;
        if (!village::ensureVillageAssetsOnDisk(assetsDir, &err) ||
            !manifest.loadFromFile(assetsDir / "nordic_village.scene", &err)) {
            fail("village scene did not load: " + err);
            return;
        }
        for (const SceneObjectDesc& obj : manifest.objects()) {
            if (obj.role == SceneObjectRole::Decor) {
                continue;
            }
            usedDynamic[obj.archetypeId] |= obj.role == SceneObjectRole::Dynamic;
            if (modelBounds.contains(obj.archetypeId)) {
                continue;
            }
            const SceneArchetypeDesc* arch = manifest.findArchetype(obj.archetypeId);
            GltfModelData data{};
            if (arch == nullptr || !loadGltfModelData(assetsDir / arch->modelRelativePath, data, &err, GltfLoadOptions{GltfImageLoading::None})) {
                fail("model of archetype '" + obj.archetypeId + "' did not load: " + err);
                return;
            }
            modelBounds.emplace(obj.archetypeId, data.modelBounds);
        }
        ok = true;
    }
};

// ---------------------------------------------------------------------------
// 1. The bodies of every object against the model it draws
// ---------------------------------------------------------------------------

struct LoadedWorld {
    PhysicsWorld               world{};
    std::vector<SceneBodyInfo> bodies;
    bool                       ok{false};

    explicit LoadedWorld(const Village& v) {
        world.config().fixedDeltaTime = kDt;
        std::string err;
        ok = v.manifest.instantiatePhysicsOnly(world, &err, &bodies);
        if (!ok) {
            fail("village physics did not instantiate: " + err);
        }
    }

    [[nodiscard]] std::vector<BodyHandle> bodiesOf(const std::string& objectName) const {
        std::vector<BodyHandle> out;
        for (const SceneBodyInfo& info : bodies) {
            if (info.name == objectName) {
                out.push_back(info.body);
            }
        }
        return out;
    }

    [[nodiscard]] std::string nameOf(BodyHandle body) const {
        for (const SceneBodyInfo& info : bodies) {
            if (info.body == body) {
                return info.name;
            }
        }
        return "?";
    }
};

// How far a collider may leave the bounds of the model it belongs to before
// the player can bump into air. The character capsule is 0.7 m wide.
constexpr f32 kMaxColliderOutsideModel = 0.04f;
// A dynamic prop is one box, and that box is the prop: its base must be the
// model's base (the prop floats or sinks by the difference, on every side it
// can come to rest on) and its size the model's size.
constexpr f32 kMaxDynamicFitError = 0.01f;

void testCollidersStayInsideTheModelTheyBelongTo(const Village& v) {
    LoadedWorld w(v);
    if (!w.ok) {
        return;
    }
    report("\n== Bodies of each object vs the bounds of its model (object space, metres, scale applied) ==");
    std::unordered_map<std::string, u32> seenNames;
    std::unordered_map<std::string, bool> archetypeReported;
    for (const SceneObjectDesc& obj : v.manifest.objects()) {
        AGI_EXPECT(++seenNames[obj.name] == 1u); // one object, one name: nothing is placed twice
        if (obj.role == SceneObjectRole::Decor) {
            continue;
        }
        const AABB model = v.modelBounds.at(obj.archetypeId);
        const AABB drawn{{model.min.x * obj.scale.x, model.min.y * obj.scale.y, model.min.z * obj.scale.z},
                         {model.max.x * obj.scale.x, model.max.y * obj.scale.y, model.max.z * obj.scale.z}};
        const std::vector<BodyHandle> own = w.bodiesOf(obj.name);
        AGI_EXPECT(!own.empty());
        if (own.empty()) {
            continue;
        }
        const Quat toObject = obj.rotation.conjugate();
        AABB solid{};
        for (usize i = 0; i < own.size(); ++i) {
            const RigidBody* b = w.world.getBody(own[i]);
            const AABB box     = b->collider.computeWorldAABB(toObject.rotate(b->position - obj.position),
                                                              (toObject * b->rotation).normalized());
            solid              = (i == 0) ? box : mergeAabb(solid, box);
        }
        const Vec3 below  = drawn.min - solid.min; // > 0: the collider sticks out on the low side
        const Vec3 above  = solid.max - drawn.max; // > 0: on the high side
        const f32 outside = std::max({below.x, below.y, below.z, above.x, above.y, above.z});
        const bool first  = !archetypeReported[obj.archetypeId];
        archetypeReported[obj.archetypeId] = true;
        if (first) {
            report(std::format("{:16s} {:22s} drawn [{:6.2f} {:6.2f} {:6.2f}]..[{:6.2f} {:6.2f} {:6.2f}]  solid [{:6.2f} {:6.2f} {:6.2f}]..[{:6.2f} {:6.2f} {:6.2f}]  outside {:+.3f}",
                               obj.archetypeId, obj.name, drawn.min.x, drawn.min.y, drawn.min.z, drawn.max.x, drawn.max.y, drawn.max.z,
                               solid.min.x, solid.min.y, solid.min.z, solid.max.x, solid.max.y, solid.max.z, outside));
        }
        if (outside > kMaxColliderOutsideModel) {
            fail(std::format("object '{}' ({}): its colliders leave the model by {:.3f} m (invisible obstacle)",
                             obj.name, obj.archetypeId, outside));
        }
        if (obj.role == SceneObjectRole::Dynamic) {
            const Vec3 lo   = solid.min - drawn.min;
            const Vec3 hi   = solid.max - drawn.max;
            const f32 worst = std::max({std::fabs(lo.x), std::fabs(lo.y), std::fabs(lo.z), std::fabs(hi.x), std::fabs(hi.y), std::fabs(hi.z)});
            if (worst > kMaxDynamicFitError) {
                fail(std::format("dynamic object '{}' ({}): its box differs from the model by {:.3f} m (it would float or sink by that much)",
                                 obj.name, obj.archetypeId, worst));
            }
        }
    }
}
// ---------------------------------------------------------------------------
// 2. Terrain colliders against the terrain mesh
// ---------------------------------------------------------------------------

// Triangles of a mesh binned on a grid in XZ, to read the visual height.
class HeightMesh {
public:
    bool load(const std::filesystem::path& path) {
        GltfModelData data{};
        std::string err;
        if (!loadGltfModelData(path, data, &err, GltfLoadOptions{GltfImageLoading::None})) { // geometry only
            fail("terrain mesh did not load: " + err);
            return false;
        }
        m_min = data.modelBounds.min;
        m_nx  = static_cast<i32>(std::ceil((data.modelBounds.max.x - m_min.x) / kCell)) + 1;
        m_nz  = static_cast<i32>(std::ceil((data.modelBounds.max.z - m_min.z) / kCell)) + 1;
        m_cells.assign(static_cast<usize>(m_nx) * static_cast<usize>(m_nz), {});
        for (const GltfNodeData& node : data.nodes) {
            if (node.meshGroupIndex < 0) {
                continue;
            }
            for (const u32 primitive : data.meshGroups[static_cast<usize>(node.meshGroupIndex)].primitiveIndices) {
                const MeshData& mesh = data.primitives[primitive].mesh;
                for (usize i = 0; i + 2 < mesh.indices.size(); i += 3) {
                    Tri t{};
                    for (usize k = 0; k < 3; ++k) {
                        t.p[k] = node.worldMatrix.transformPoint(mesh.vertices[mesh.indices[i + k]].position);
                    }
                    const u32 index = static_cast<u32>(m_tris.size());
                    m_tris.push_back(t);
                    const i32 x0 = cellX(std::min({t.p[0].x, t.p[1].x, t.p[2].x}) - 1.0e-3f);
                    const i32 x1 = cellX(std::max({t.p[0].x, t.p[1].x, t.p[2].x}) + 1.0e-3f);
                    const i32 z0 = cellZ(std::min({t.p[0].z, t.p[1].z, t.p[2].z}) - 1.0e-3f);
                    const i32 z1 = cellZ(std::max({t.p[0].z, t.p[1].z, t.p[2].z}) + 1.0e-3f);
                    for (i32 cz = z0; cz <= z1; ++cz) {
                        for (i32 cx = x0; cx <= x1; ++cx) {
                            m_cells[static_cast<usize>(cz) * static_cast<usize>(m_nx) + static_cast<usize>(cx)].push_back(index);
                        }
                    }
                }
            }
        }
        return !m_tris.empty();
    }

    // Highest triangle over (x, z); false outside the mesh.
    [[nodiscard]] bool heightAt(f32 x, f32 z, f32& outY) const noexcept {
        bool found = false;
        for (const u32 index : m_cells[static_cast<usize>(cellZ(z)) * static_cast<usize>(m_nx) + static_cast<usize>(cellX(x))]) {
            const Tri& t  = m_tris[index];
            const f32 d   = (t.p[1].z - t.p[2].z) * (t.p[0].x - t.p[2].x) + (t.p[2].x - t.p[1].x) * (t.p[0].z - t.p[2].z);
            if (std::fabs(d) < 1.0e-9f) {
                continue;
            }
            const f32 a = ((t.p[1].z - t.p[2].z) * (x - t.p[2].x) + (t.p[2].x - t.p[1].x) * (z - t.p[2].z)) / d;
            const f32 b = ((t.p[2].z - t.p[0].z) * (x - t.p[2].x) + (t.p[0].x - t.p[2].x) * (z - t.p[2].z)) / d;
            const f32 c = 1.0f - a - b;
            if (a < -1.0e-4f || b < -1.0e-4f || c < -1.0e-4f) {
                continue;
            }
            const f32 y = a * t.p[0].y + b * t.p[1].y + c * t.p[2].y;
            outY        = found ? std::max(outY, y) : y;
            found       = true;
        }
        return found;
    }

private:
    struct Tri {
        Vec3 p[3];
    };
    static constexpr f32 kCell = 2.0f;

    [[nodiscard]] i32 cellX(f32 x) const noexcept { return std::clamp(static_cast<i32>(std::floor((x - m_min.x) / kCell)), 0, m_nx - 1); }
    [[nodiscard]] i32 cellZ(f32 z) const noexcept { return std::clamp(static_cast<i32>(std::floor((z - m_min.z) / kCell)), 0, m_nz - 1); }

    Vec3                          m_min{};
    i32                           m_nx{0};
    i32                           m_nz{0};
    std::vector<Tri>              m_tris;
    std::vector<std::vector<u32>> m_cells;
};

[[nodiscard]] bool isTerrainCollider(const StandaloneColliderDesc& c) noexcept {
    return c.name.rfind("terrain_", 0) == 0;
}

// Half the side of the square the boundary walls enclose.
constexpr f32 kPlayableHalf = 74.5f;
// The ground the feet stand on may differ from the ground drawn by this much.
// Both are the same four planes, so what is left is the rounding of the
// rotated ramp boxes.
constexpr f32 kMaxGroundMismatch = 0.02f;

void testTerrainCollidersMatchTheTerrainMesh(const Village& v) {
    HeightMesh mesh;
    const SceneArchetypeDesc* terrain = v.manifest.findArchetype("terrain");
    AGI_EXPECT(terrain != nullptr);
    if (terrain == nullptr || !mesh.load(v.assetsDir / terrain->modelRelativePath)) {
        return;
    }
    PhysicsWorld ground{};
    for (const StandaloneColliderDesc& c : v.manifest.standaloneColliders()) {
        if (isTerrainCollider(c)) {
            v.manifest.createStandaloneBody(ground, c);
        }
    }
    ground.updateBroadphase();

    struct Worst {
        f32 x, z, visual, physical;
    };
    std::vector<Worst> worst;
    u32 samples = 0, holes = 0, mismatched = 0;
    f32 maxAbs = 0.0f;
    constexpr f32 kStep = 0.5f;
    for (f32 z = -kPlayableHalf; z <= kPlayableHalf; z += kStep) {
        for (f32 x = -kPlayableHalf; x <= kPlayableHalf; x += kStep) {
            f32 visual = 0.0f;
            if (!mesh.heightAt(x, z, visual)) {
                continue;
            }
            ++samples;
            const RaycastHit hit = ground.raycast({x, 60.0f, z}, {0.0f, -1.0f, 0.0f}, 120.0f);
            if (!hit.hit) {
                ++holes;
                if (worst.size() < 400u) {
                    worst.push_back({x, z, visual, -1000.0f});
                }
                continue;
            }
            const f32 diff = hit.point.y - visual;
            maxAbs         = std::max(maxAbs, std::fabs(diff));
            if (std::fabs(diff) > kMaxGroundMismatch) {
                ++mismatched;
                if (worst.size() < 400u) {
                    worst.push_back({x, z, visual, hit.point.y});
                }
            }
        }
    }
    report(std::format("\n== Terrain colliders vs terrain mesh ==\n{} samples every {:.1f} m: {} holes, {} beyond {:.2f} m, worst |difference| {:.3f} m",
                       samples, kStep, holes, mismatched, kMaxGroundMismatch, maxAbs));
    if (g_report) {
        // One line per 8 m cell, so a wall or a hole shows as a region.
        std::unordered_map<i64, Worst> cells;
        for (const Worst& w : worst) {
            const i64 key = static_cast<i64>(std::floor(w.x / 8.0f)) * 1000 + static_cast<i64>(std::floor(w.z / 8.0f));
            auto it       = cells.find(key);
            if (it == cells.end() || std::fabs(w.physical - w.visual) > std::fabs(it->second.physical - it->second.visual)) {
                cells[key] = w;
            }
        }
        for (const auto& [key, w] : cells) {
            if (w.physical < -999.0f) {
                std::cout << std::format("  hole     at ({:6.1f}, {:6.1f}): drawn ground {:.2f}, no collider\n", w.x, w.z, w.visual);
            } else {
                std::cout << std::format("  mismatch at ({:6.1f}, {:6.1f}): drawn ground {:.2f}, collider {:.2f} ({:+.2f})\n",
                                         w.x, w.z, w.visual, w.physical, w.physical - w.visual);
            }
        }
    }
    AGI_EXPECT(samples > 80000u);
    if (holes != 0u) {
        fail(std::format("terrain: {} of {} ground samples have no collider under them", holes, samples));
    }
    if (mismatched != 0u) {
        fail(std::format("terrain: {} of {} ground samples differ from the drawn ground by more than {:.2f} m (worst {:.3f} m)",
                         mismatched, samples, kMaxGroundMismatch, maxAbs));
    }
}

// ---------------------------------------------------------------------------
// 3. Props against the surface under them
// ---------------------------------------------------------------------------

constexpr u32 kOwnCategory = 0x2u;

// First body straight down from `from` that does not belong to `own`.
[[nodiscard]] RaycastHit dropBelow(PhysicsWorld& world, const std::vector<BodyHandle>& own, const Vec3& from) {
    for (const BodyHandle h : own) {
        world.setCollisionFilter(h, CollisionFilter{kOwnCategory, 0xFFFFFFFFu});
    }
    QueryFilter filter{};
    filter.maskBits      = ~kOwnCategory;
    const RaycastHit hit = world.raycast(from, {0.0f, -1.0f, 0.0f}, 50.0f, filter);
    for (const BodyHandle h : own) {
        world.setCollisionFilter(h, CollisionFilter{});
    }
    return hit;
}

// The lowest point of a static prop's model may be this far above the surface
// under its pivot. Lower is fine: rocks and trunks go into the ground.
constexpr f32 kMaxStaticGap = 0.03f;

void testStaticPropsDoNotHover(const Village& v) {
    LoadedWorld w(v);
    if (!w.ok) {
        return;
    }
    report("\n== Static props: lowest point of the model against the surface under the pivot ==");
    for (const SceneObjectDesc& obj : v.manifest.objects()) {
        if (obj.role != SceneObjectRole::Static) {
            continue;
        }
        const f32 base       = obj.position.y + v.modelBounds.at(obj.archetypeId).min.y * obj.scale.y;
        // From the lowest point of the model, or from the pivot when the model
        // goes below it (a half-buried rock starts under the ground).
        const f32 from       = std::max(base, obj.position.y) + 0.01f;
        const RaycastHit hit = dropBelow(w.world, w.bodiesOf(obj.name), {obj.position.x, from, obj.position.z});
        const f32 gap        = hit.hit ? base - (from - hit.distance) : 1000.0f;
        const std::string line = std::format("{:22s} ({:6.1f}, {:5.2f}, {:6.1f}) model base {:5.2f}: {:.3f} m above '{}'",
                                             obj.name, obj.position.x, obj.position.y, obj.position.z, base,
                                             std::max(gap, 0.0f), hit.hit ? w.nameOf(hit.body) : std::string("nothing"));
        if (gap > kMaxStaticGap) {
            fail("static prop hovers: " + line);
        } else {
            report(line);
        }
    }
}
// What a dynamic prop may do between load and rest.
constexpr f32 kMaxSettleDrop  = 0.03f;  // it is created 2 cm above its surface
constexpr f32 kMaxSettleSlide = 0.02f;
constexpr f32 kMaxRestGap     = 0.012f; // contact slop of the solver
constexpr f32 kMinUpright     = 0.9995f;

void testDynamicPropsRestWhereTheyAreDrawn(const Village& v) {
    LoadedWorld w(v);
    if (!w.ok) {
        return;
    }
    struct Start {
        std::string name;
        BodyHandle  body;
        Vec3        position;
    };
    std::vector<Start> props;
    for (const SceneBodyInfo& info : w.bodies) {
        if (info.role == SceneObjectRole::Dynamic) {
            if (const RigidBody* b = w.world.getBody(info.body)) {
                props.push_back({info.name, info.body, b->position});
            }
        }
    }
    AGI_EXPECT(props.size() >= 20u);
    for (int i = 0; i < 600; ++i) {
        w.world.stepFixed(kDt);
    }
    AGI_EXPECT(w.world.lastStepStats().awakeBodies == 0u);

    report("\n== Dynamic props after 5 s: movement since load and gap to the surface under them ==");
    for (const Start& p : props) {
        const RigidBody* b = w.world.getBody(p.body);
        AGI_EXPECT(b != nullptr);
        if (b == nullptr) {
            continue;
        }
        const Vec3 moved  = b->position - p.position;
        const f32 slide   = std::hypot(moved.x, moved.z);
        const f32 upright = b->rotation.rotate({0.0f, 1.0f, 0.0f}).y;
        const f32 half    = b->position.y - b->collider.computeWorldAABB(b->position, b->rotation).min.y;
        QueryFilter filter{};
        filter.ignoreBody    = p.body;
        const RaycastHit hit = w.world.raycast(b->position, {0.0f, -1.0f, 0.0f}, 50.0f, filter);
        const f32 gap        = (hit.hit ? hit.distance : 1000.0f) - half;
        const bool bad = !b->isSleeping || moved.y < -kMaxSettleDrop || moved.y > 0.005f || slide > kMaxSettleSlide ||
                         std::fabs(gap) > kMaxRestGap || upright < kMinUpright;
        if (bad || g_report) {
            const std::string line = std::format("{:22s} dropped {:.3f} m, slid {:.3f} m, gap {:+.4f} m, upright {:.4f}, {}",
                                                 p.name, -moved.y, slide, gap, upright, b->isSleeping ? "asleep" : "AWAKE");
            if (bad) {
                fail("dynamic prop " + line);
            } else {
                report(line);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 4. Loading again
// ---------------------------------------------------------------------------

void testReloadingLeavesNoBodyBehind(const Village& v) {
    PhysicsWorld world{};
    std::vector<SceneBodyInfo> first;
    std::string err;
    AGI_EXPECT(v.manifest.instantiatePhysicsOnly(world, &err, &first));
    const usize count = world.bodyCount();
    AGI_EXPECT(count == first.size() && count > 100u);

    // No two bodies are the same shape at the same place: nothing is loaded twice.
    usize duplicates = 0;
    const std::span<const RigidBody> bodies = world.bodies();
    for (usize i = 0; i < bodies.size(); ++i) {
        for (usize j = i + 1; j < bodies.size(); ++j) {
            const RigidBody& a = bodies[i];
            const RigidBody& b = bodies[j];
            if ((a.position - b.position).lengthSquared() < 1.0e-8f && a.collider.type == b.collider.type &&
                (a.collider.halfExtents - b.collider.halfExtents).lengthSquared() < 1.0e-8f &&
                std::fabs(a.rotation.x * b.rotation.x + a.rotation.y * b.rotation.y + a.rotation.z * b.rotation.z +
                          a.rotation.w * b.rotation.w) > 0.99999f) {
                ++duplicates;
            }
        }
    }
    AGI_EXPECT(duplicates == 0u);

    for (int round = 0; round < 6; ++round) {
        // Move things first: a reload must not depend on the world being fresh.
        for (int i = 0; i < 30; ++i) {
            world.stepFixed(kDt);
        }
        world.clear();
        AGI_EXPECT(world.bodyCount() == 0u);
        AGI_EXPECT(world.staticTree().proxyCount() == 0u && world.movableTree().proxyCount() == 0u);
        std::vector<SceneBodyInfo> again;
        AGI_EXPECT(v.manifest.instantiatePhysicsOnly(world, &err, &again));
        AGI_EXPECT(world.bodyCount() == count && again.size() == count);
        AGI_EXPECT(world.staticTree().proxyCount() + world.movableTree().proxyCount() == count);
        for (const SceneBodyInfo& info : first) {
            AGI_EXPECT(!world.isAlive(info.body)); // handles of the previous load are stale
        }
        first = std::move(again);
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    const Village v;
    if (v.ok) {
        testCollidersStayInsideTheModelTheyBelongTo(v);
        testTerrainCollidersMatchTheTerrainMesh(v);
        testStaticPropsDoNotHover(v);
        testDynamicPropsRestWhereTheyAreDrawn(v);
        testReloadingLeavesNoBodyBehind(v);
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " village collision audit failure(s)\n";
        return 1;
    }
    std::cout << "All Nordic village collision audit tests passed.\n";
    return 0;
}
