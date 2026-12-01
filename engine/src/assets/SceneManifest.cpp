#include "agi/assets/SceneManifest.hpp"
#include "agi/core/Log.hpp"
#include "agi/math/Math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <sstream>

namespace agi {

struct SceneManifest::HullShapes {
    struct Entry {
        std::string archetype;
        u32         collider{0};
        math::Vec3  scale{1.0f, 1.0f, 1.0f};
        ShapeBuild  build{};
    };
    std::vector<Entry> entries;
    HullShapes() = default;
    HullShapes(const HullShapes&) = delete;
    HullShapes& operator=(const HullShapes&) = delete;
    ~HullShapes() {
        for (const Entry& e : entries) {
            CollisionShapes::destroy(e.build.id);
        }
    }
};

namespace {

void reportError(std::string* outError, std::string msg) {
    AGI_LOG_ERROR("{}", msg);
    if (outError != nullptr) {
        *outError = std::move(msg);
    }
}

[[nodiscard]] PhysicsMaterial resolvePhysicsMaterial(SceneMaterialPreset preset) noexcept {
    switch (preset) {
        case SceneMaterialPreset::Wood:   return PhysicsMaterial::wood();
        case SceneMaterialPreset::Stone:  return PhysicsMaterial::stone();
        case SceneMaterialPreset::Metal:  return PhysicsMaterial::metal();
        case SceneMaterialPreset::Rubber: return PhysicsMaterial::rubber();
        case SceneMaterialPreset::Ice:    return PhysicsMaterial::ice();
        case SceneMaterialPreset::Flesh:  return PhysicsMaterial::flesh();
    }
    return PhysicsMaterial::wood();
}

[[nodiscard]] bool parseRole(std::string_view token, SceneObjectRole& outRole) noexcept {
    if (token == "static") {
        outRole = SceneObjectRole::Static;
        return true;
    }
    if (token == "dynamic") {
        outRole = SceneObjectRole::Dynamic;
        return true;
    }
    if (token == "decor") {
        outRole = SceneObjectRole::Decor;
        return true;
    }
    return false;
}

[[nodiscard]] SceneMaterialPreset parseMaterialPreset(std::string_view token, SceneObjectRole role) noexcept {
    if (token == "wood")   return SceneMaterialPreset::Wood;
    if (token == "stone")  return SceneMaterialPreset::Stone;
    if (token == "metal")  return SceneMaterialPreset::Metal;
    if (token == "rubber") return SceneMaterialPreset::Rubber;
    if (token == "ice")    return SceneMaterialPreset::Ice;
    if (token == "flesh")  return SceneMaterialPreset::Flesh;
    return (role == SceneObjectRole::Dynamic) ? SceneMaterialPreset::Wood : SceneMaterialPreset::Stone;
}

[[nodiscard]] math::Quat eulerDegreesToQuat(f32 yawDeg, f32 pitchDeg, f32 rollDeg) noexcept {
    return math::Quat::fromEuler(
        math::radians(pitchDeg),
        math::radians(yawDeg),
        math::radians(rollDeg)
    );
}

[[nodiscard]] Collider scaleArchetypeCollider(const ArchetypeColliderDesc& desc, const math::Vec3& scale) noexcept {
    const math::Vec3 absScale{
        std::max(std::fabs(scale.x), 1.0e-4f),
        std::max(std::fabs(scale.y), 1.0e-4f),
        std::max(std::fabs(scale.z), 1.0e-4f)
    };
    if (desc.type == ColliderType::Sphere) {
        const f32 maxAxis = std::max({absScale.x, absScale.y, absScale.z});
        return Collider::makeSphere(std::max(desc.radius * maxAxis, 0.02f));
    }
    return Collider::makeBox({
        std::max(desc.halfExtents.x * absScale.x, 0.01f),
        std::max(desc.halfExtents.y * absScale.y, 0.01f),
        std::max(desc.halfExtents.z * absScale.z, 0.01f)
    });
}

[[nodiscard]] math::Vec3 scaleOffset(const math::Vec3& offset, const math::Vec3& scale) noexcept {
    return {offset.x * scale.x, offset.y * scale.y, offset.z * scale.z};
}

} // namespace

const SceneArchetypeDesc* SceneManifest::findArchetype(std::string_view id) const noexcept {
    const auto it = m_archetypes.find(std::string(id));
    return (it != m_archetypes.end()) ? &it->second : nullptr;
}

bool SceneManifest::loadFromFile(
    const std::filesystem::path& sceneFilePath,
    std::string* outError) {
    std::ifstream in(sceneFilePath);
    if (!in.is_open()) {
        reportError(outError, std::format("SceneManifest: failed to open '{}'.", sceneFilePath.string()));
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return loadFromString(buffer.str(), sceneFilePath.parent_path(), outError);
}

bool SceneManifest::loadFromString(
    std::string_view text,
    const std::filesystem::path& assetBaseDir,
    std::string* outError) {
    m_baseDir          = assetBaseDir;
    m_spawnPosition    = {0.0f, 0.0f, 0.0f};
    m_spawnYawDeg      = 0.0f;
    m_spawnPitchDeg    = 0.0f;
    m_directionalLight = DirectionalLight{};
    m_pointLight       = PointLight{};
    m_pointLight.enabled = false;
    m_environment      = EnvironmentSettings{};
    m_archetypes.clear();
    m_objects.clear();
    m_standaloneColliders.clear();
    m_waters.clear();
    m_hulls.reset(); // the shapes of the scene that was here

    std::istringstream stream{std::string(text)};
    std::string line;
    u32 lineNumber = 0;

    while (std::getline(stream, line)) {
        ++lineNumber;
        if (const usize commentPos = line.find('#'); commentPos != std::string::npos) {
            line.erase(commentPos);
        }
        std::istringstream ls(line);
        std::string cmd;
        if (!(ls >> cmd)) {
            continue;
        }

        if (cmd == "spawn") {
            if (!(ls >> m_spawnPosition.x >> m_spawnPosition.y >> m_spawnPosition.z)) {
                reportError(outError, std::format("Scene line {}: invalid 'spawn' directive.", lineNumber));
                return false;
            }
            ls >> m_spawnYawDeg >> m_spawnPitchDeg;
        } else if (cmd == "sun") {
            math::Vec3 dir{};
            if (!(ls >> dir.x >> dir.y >> dir.z
                     >> m_directionalLight.color.x >> m_directionalLight.color.y >> m_directionalLight.color.z
                     >> m_directionalLight.intensity
                     >> m_directionalLight.shadowOrthoSize >> m_directionalLight.shadowDistance)) {
                reportError(outError, std::format("Scene line {}: invalid 'sun' directive.", lineNumber));
                return false;
            }
            m_directionalLight.direction    = (dir.lengthSquared() > 1.0e-6f) ? dir.normalized() : math::Vec3{-0.4f, -0.8f, 0.4f}.normalized();
            m_directionalLight.castsShadows = true;
        } else if (cmd == "point_light") {
            if (!(ls >> m_pointLight.position.x >> m_pointLight.position.y >> m_pointLight.position.z
                     >> m_pointLight.color.x >> m_pointLight.color.y >> m_pointLight.color.z
                     >> m_pointLight.intensity >> m_pointLight.range)) {
                reportError(outError, std::format("Scene line {}: invalid 'point_light' directive.", lineNumber));
                return false;
            }
            m_pointLight.enabled = m_pointLight.intensity > 0.0f && m_pointLight.range > 0.0f;
        } else if (cmd == "ambient") {
            if (!(ls >> m_environment.skyColor.x >> m_environment.skyColor.y >> m_environment.skyColor.z
                     >> m_environment.groundColor.x >> m_environment.groundColor.y >> m_environment.groundColor.z
                     >> m_environment.ambientIntensity)) {
                reportError(outError, std::format("Scene line {}: invalid 'ambient' directive.", lineNumber));
                return false;
            }
        } else if (cmd == "fog") {
            if (!(ls >> m_environment.fogColor.x >> m_environment.fogColor.y >> m_environment.fogColor.z
                     >> m_environment.fogStart >> m_environment.fogEnd)) {
                reportError(outError, std::format("Scene line {}: invalid 'fog' directive.", lineNumber));
                return false;
            }
        } else if (cmd == "archetype") {
            std::string id;
            std::string relPath;
            if (!(ls >> id >> relPath)) {
                reportError(outError, std::format("Scene line {}: invalid 'archetype' directive.", lineNumber));
                return false;
            }
            SceneArchetypeDesc& arch = m_archetypes[id];
            arch.id                = id;
            arch.modelRelativePath = std::move(relPath);
        } else if (cmd == "archetype_tint") {
            std::string id;
            math::Vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
            if (!(ls >> id >> tint.x >> tint.y >> tint.z >> tint.w)) {
                reportError(outError, std::format("Scene line {}: invalid 'archetype_tint' directive.", lineNumber));
                return false;
            }
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            it->second.tintColor = tint;
        } else if (cmd == "archetype_uv_scale") {
            std::string id;
            math::Vec2 uv{1.0f, 1.0f};
            if (!(ls >> id >> uv.x >> uv.y)) {
                reportError(outError, std::format("Scene line {}: invalid 'archetype_uv_scale' directive.", lineNumber));
                return false;
            }
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            it->second.uvScale = uv;
        } else if (cmd == "archetype_shadow") {
            std::string id;
            int flag = 1;
            if (!(ls >> id >> flag)) {
                reportError(outError, std::format("Scene line {}: invalid 'archetype_shadow' directive.", lineNumber));
                return false;
            }
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            it->second.castsShadow = (flag != 0);
        } else if (cmd == "archetype_box") {
            std::string id;
            ArchetypeColliderDesc col{};
            col.type = ColliderType::Box;
            f32 yawDeg = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
            if (!(ls >> id
                     >> col.localOffset.x >> col.localOffset.y >> col.localOffset.z
                     >> col.halfExtents.x >> col.halfExtents.y >> col.halfExtents.z)) {
                reportError(outError, std::format("Scene line {}: invalid 'archetype_box' directive.", lineNumber));
                return false;
            }
            ls >> yawDeg >> pitchDeg >> rollDeg;
            col.localRotation = eulerDegreesToQuat(yawDeg, pitchDeg, rollDeg);
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            it->second.colliders.push_back(col);
        } else if (cmd == "archetype_sphere") {
            std::string id;
            ArchetypeColliderDesc col{};
            col.type = ColliderType::Sphere;
            if (!(ls >> id
                     >> col.localOffset.x >> col.localOffset.y >> col.localOffset.z
                     >> col.radius)) {
                reportError(outError, std::format("Scene line {}: invalid 'archetype_sphere' directive.", lineNumber));
                return false;
            }
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            it->second.colliders.push_back(col);
        } else if (cmd == "archetype_hull" || cmd == "archetype_cone" || cmd == "archetype_model_hull") {
            // v0.6.7C-R1: a convex hull, for what a box cannot be.
            //   archetype_hull id  x y z  x y z ...        its points, in model space
            //   archetype_cone id  y0 y1 r0 r1 slices [cx cz]
            //                      a frustum about the vertical through (cx, cz), with
            //                      a vertex every 360/slices degrees from +Z (as the
            //                      asset builder's cones are)
            //   archetype_model_hull id [8]                the hull of the model's own vertices; with 8,
            //                      one hull for each octant about the model's middle (a lump
            //                      with dents: the eight together follow them, one cannot)
            std::string id;
            ArchetypeColliderDesc col{};
            col.type = ColliderType::Hull;
            if (!(ls >> id)) {
                reportError(outError, std::format("Scene line {}: invalid '{}' directive.", lineNumber, cmd));
                return false;
            }
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            if (cmd == "archetype_hull") {
                math::Vec3 p{};
                while (ls >> p.x >> p.y >> p.z) {
                    col.points.push_back(p);
                }
            } else if (cmd == "archetype_cone") {
                f32 y0 = 0.0f, y1 = 0.0f, r0 = 0.0f, r1 = 0.0f, cx = 0.0f, cz = 0.0f;
                u32 slices = 0;
                if (!(ls >> y0 >> y1 >> r0 >> r1 >> slices) || slices < 3u || slices > 16u || !(r0 >= 0.0f) || !(r1 >= 0.0f)) {
                    reportError(outError, std::format("Scene line {}: 'archetype_cone id y0 y1 r0 r1 slices [cx cz]', 3 to 16 slices.", lineNumber));
                    return false;
                }
                ls >> cx >> cz;
                const auto ring = [&](f32 y, f32 r) {
                    if (r < 1.0e-3f) {
                        col.points.push_back({cx, y, cz});
                        return;
                    }
                    for (u32 i = 0; i < slices; ++i) {
                        const f32 theta = math::kTwoPi * static_cast<f32>(i) / static_cast<f32>(slices);
                        col.points.push_back({cx + std::sin(theta) * r, y, cz + std::cos(theta) * r});
                    }
                };
                ring(y0, r0);
                ring(y1, r1);
            } else {
                GltfModelData data{};
                std::string modelError;
                if (!loadGltfModelData(m_baseDir / it->second.modelRelativePath, data, &modelError)) {
                    reportError(outError, std::format("Scene line {}: model of '{}' did not load: {}", lineNumber, id, modelError));
                    return false;
                }
                std::vector<math::Vec3> cloud;
                for (const GltfNodeData& node : data.nodes) {
                    if (node.meshGroupIndex < 0) {
                        continue;
                    }
                    for (const u32 primitive : data.meshGroups[static_cast<usize>(node.meshGroupIndex)].primitiveIndices) {
                        for (const Vertex& v : data.primitives[primitive].mesh.vertices) {
                            cloud.push_back(node.worldMatrix.transformPoint(v.position));
                        }
                    }
                }
                u32 parts = 1;
                ls >> parts;
                if (parts != 1u && parts != 8u) {
                    reportError(outError, std::format("Scene line {}: 'archetype_model_hull id [8]'.", lineNumber));
                    return false;
                }
                // Reduced to a hull's worth of vertices once, here: every scale starts from the same few points.
                const auto reduce = [](std::span<const math::Vec3> points, std::vector<math::Vec3>& out) {
                    const ShapeBuild whole = CollisionShapes::createHull(points);
                    if (const ConvexHull* hull = CollisionShapes::hull(CollisionShapes::collider(whole.id))) {
                        for (const math::Vec3& v : hull->vertices) {
                            out.push_back(v + whole.centerOfMass);
                        }
                    }
                    CollisionShapes::destroy(whole.id);
                };
                if (parts == 8u) {
                    const math::Vec3 middle = (data.modelBounds.min + data.modelBounds.max) * 0.5f;
                    std::vector<math::Vec3> part;
                    const usize before = it->second.colliders.size();
                    for (u32 octant = 0; octant < 8u; ++octant) {
                        part.clear();
                        part.push_back(middle);
                        // Each part takes what is a little over its three borders too: the
                        // parts overlap, so no seam is left between them.
                        const math::Vec3 lap = (data.modelBounds.max - data.modelBounds.min) * 0.12f;
                        const auto in = [](f32 v, f32 mid, f32 margin, bool upper) { return upper ? v >= mid - margin : v <= mid + margin; };
                        for (const math::Vec3& p : cloud) {
                            if (in(p.x, middle.x, lap.x, (octant & 1u) != 0u) && in(p.y, middle.y, lap.y, (octant & 2u) != 0u) &&
                                in(p.z, middle.z, lap.z, (octant & 4u) != 0u)) {
                                part.push_back(p);
                            }
                        }
                        ArchetypeColliderDesc piece{};
                        piece.type = ColliderType::Hull;
                        reduce(part, piece.points);
                        if (piece.points.size() < 4u) {
                            continue; // nothing of the model in this octant
                        }
                        it->second.colliders.push_back(std::move(piece));
                        if (hullShape(id, static_cast<u32>(it->second.colliders.size() - 1u), {1.0f, 1.0f, 1.0f}).id.isNull()) {
                            it->second.colliders.pop_back();
                        }
                    }
                    if (it->second.colliders.size() > before) {
                        continue;
                    }
                    // A model of a few vertices (a crate) has no eight parts: one hull, then.
                }
                reduce(cloud, col.points);
            }
            it->second.colliders.push_back(std::move(col));
            const u32 index = static_cast<u32>(it->second.colliders.size() - 1u);
            const ShapeBuild built = hullShape(id, index, {1.0f, 1.0f, 1.0f});
            if (built.id.isNull()) {
                reportError(outError, std::format("Scene line {}: the hull of '{}' does not build ({}).", lineNumber, id,
                                                  built.error != nullptr ? built.error : "no shape"));
                return false;
            }
        } else if (cmd == "object") {
            SceneObjectDesc obj{};
            std::string roleStr;
            f32 yawDeg = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
            if (!(ls >> obj.name >> obj.archetypeId >> roleStr
                     >> obj.position.x >> obj.position.y >> obj.position.z
                     >> yawDeg >> pitchDeg >> rollDeg
                     >> obj.scale.x >> obj.scale.y >> obj.scale.z)) {
                reportError(outError, std::format("Scene line {}: invalid 'object' directive.", lineNumber));
                return false;
            }
            if (!parseRole(roleStr, obj.role)) {
                reportError(outError, std::format("Scene line {}: unknown object role '{}'.", lineNumber, roleStr));
                return false;
            }
            if (m_archetypes.find(obj.archetypeId) == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: object '{}' references unknown archetype '{}'.",
                                                  lineNumber, obj.name, obj.archetypeId));
                return false;
            }
            std::string matToken;
            if (ls >> matToken) {
                obj.materialPreset = parseMaterialPreset(matToken, obj.role);
            } else {
                obj.materialPreset = (obj.role == SceneObjectRole::Dynamic)
                    ? SceneMaterialPreset::Wood
                    : SceneMaterialPreset::Stone;
            }
            obj.rotation = eulerDegreesToQuat(yawDeg, pitchDeg, rollDeg);
            m_objects.push_back(std::move(obj));
        } else if (cmd == "collider_box") {
            StandaloneColliderDesc col{};
            col.type = ColliderType::Box;
            std::string roleStr;
            f32 yawDeg = 0.0f, pitchDeg = 0.0f, rollDeg = 0.0f;
            if (!(ls >> col.name >> roleStr
                     >> col.position.x >> col.position.y >> col.position.z
                     >> col.halfExtents.x >> col.halfExtents.y >> col.halfExtents.z)) {
                reportError(outError, std::format("Scene line {}: invalid 'collider_box' directive.", lineNumber));
                return false;
            }
            if (!parseRole(roleStr, col.role) || col.role == SceneObjectRole::Decor) {
                reportError(outError, std::format("Scene line {}: invalid collider role '{}'.", lineNumber, roleStr));
                return false;
            }
            ls >> yawDeg >> pitchDeg >> rollDeg;
            std::string matToken;
            if (ls >> matToken) {
                col.materialPreset = parseMaterialPreset(matToken, col.role);
            } else {
                col.materialPreset = (col.role == SceneObjectRole::Dynamic)
                    ? SceneMaterialPreset::Wood
                    : SceneMaterialPreset::Stone;
            }
            col.rotation = eulerDegreesToQuat(yawDeg, pitchDeg, rollDeg);
            m_standaloneColliders.push_back(std::move(col));
        } else if (cmd == "collider_sphere") {
            StandaloneColliderDesc col{};
            col.type = ColliderType::Sphere;
            std::string roleStr;
            if (!(ls >> col.name >> roleStr
                     >> col.position.x >> col.position.y >> col.position.z
                     >> col.radius)) {
                reportError(outError, std::format("Scene line {}: invalid 'collider_sphere' directive.", lineNumber));
                return false;
            }
            if (!parseRole(roleStr, col.role) || col.role == SceneObjectRole::Decor) {
                reportError(outError, std::format("Scene line {}: invalid collider role '{}'.", lineNumber, roleStr));
                return false;
            }
            std::string matToken;
            if (ls >> matToken) {
                col.materialPreset = parseMaterialPreset(matToken, col.role);
            } else {
                col.materialPreset = (col.role == SceneObjectRole::Dynamic)
                    ? SceneMaterialPreset::Wood
                    : SceneMaterialPreset::Stone;
            }
            m_standaloneColliders.push_back(std::move(col));
        } else if (cmd == "water") {
            SceneWaterDesc water{};
            if (!(ls >> water.name >> water.position.x >> water.position.y >> water.position.z >> water.radius >> water.depth >>
                  water.conductivity) ||
                !(water.radius > 0.0f) || !(water.depth > 0.0f) || !std::isfinite(water.radius) || !std::isfinite(water.depth) ||
                !std::isfinite(water.conductivity)) {
                reportError(outError, std::format("Scene line {}: invalid 'water' directive.", lineNumber));
                return false;
            }
            ls >> water.temperature; // optional: stays at 15 when absent
            if (!std::isfinite(water.temperature)) {
                water.temperature = 15.0f;
            }
            water.conductivity = std::clamp(water.conductivity, 0.0f, 1.0f);
            m_waters.push_back(std::move(water));
        } else {
            reportError(outError, std::format("Scene line {}: unknown directive '{}'.", lineNumber, cmd));
            return false;
        }
    }

    return true;
}

ShapeBuild SceneManifest::hullShape(std::string_view archetypeId, u32 colliderIndex, const math::Vec3& scale) const {
    const SceneArchetypeDesc* arch = findArchetype(archetypeId);
    if (arch == nullptr || colliderIndex >= arch->colliders.size() || arch->colliders[colliderIndex].type != ColliderType::Hull) {
        return {};
    }
    if (!m_hulls) {
        m_hulls = std::make_shared<HullShapes>();
    }
    for (const HullShapes::Entry& e : m_hulls->entries) {
        if (e.collider == colliderIndex && e.scale.x == scale.x && e.scale.y == scale.y && e.scale.z == scale.z && e.archetype == archetypeId) {
            return e.build;
        }
    }
    std::vector<math::Vec3> points = arch->colliders[colliderIndex].points;
    for (math::Vec3& p : points) {
        p = {p.x * scale.x, p.y * scale.y, p.z * scale.z};
    }
    const ShapeBuild build = CollisionShapes::createHull(points);
    if (!build.id.isNull()) {
        m_hulls->entries.push_back({std::string{archetypeId}, colliderIndex, scale, build});
    }
    return build;
}

BodyHandle SceneManifest::createStandaloneBody(
    PhysicsWorld& world,
    const StandaloneColliderDesc& col,
    std::vector<SceneBodyInfo>* outBodies) const {
    const BodyType bodyType = (col.role == SceneObjectRole::Dynamic) ? BodyType::Dynamic : BodyType::Static;
    const Collider shape = (col.type == ColliderType::Sphere)
        ? Collider::makeSphere(col.radius)
        : Collider::makeBox(col.halfExtents);
    const BodyHandle body = world.createBody(bodyType, shape, resolvePhysicsMaterial(col.materialPreset), col.position, col.rotation);
    if (outBodies != nullptr) {
        SceneBodyInfo info{};
        info.body = body;
        info.name = col.name;
        info.role = col.role;
        outBodies->push_back(std::move(info));
    }
    return body;
}

BodyHandle SceneManifest::createObjectBodies(
    PhysicsWorld& world,
    const SceneObjectDesc& obj,
    const AABB& modelBounds,
    std::vector<SceneBodyInfo>* outBodies) const {
    const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
    if (arch == nullptr || obj.role == SceneObjectRole::Decor) {
        return {};
    }

    // Archetypes without declared colliders get one box fitted to the model.
    ArchetypeColliderDesc fitted{};
    fitted.type        = ColliderType::Box;
    fitted.localOffset = (modelBounds.min + modelBounds.max) * 0.5f;
    fitted.halfExtents = (modelBounds.max - modelBounds.min) * 0.5f;
    const bool useFitted = arch->colliders.empty();
    const std::span<const ArchetypeColliderDesc> colliders = useFitted
        ? std::span<const ArchetypeColliderDesc>(&fitted, 1)
        : std::span<const ArchetypeColliderDesc>(arch->colliders);

    const PhysicsMaterial physMat = resolvePhysicsMaterial(obj.materialPreset);
    const bool dynamic            = obj.role == SceneObjectRole::Dynamic;
    // A dynamic object is one rigid body: only its first collider.
    const usize count             = dynamic ? 1u : colliders.size();
    BodyHandle dynamicBody{};
    for (usize i = 0; i < count; ++i) {
        const ArchetypeColliderDesc& c = colliders[i];
        Collider shape      = scaleArchetypeCollider(c, obj.scale);
        math::Vec3 worldPos = obj.position + obj.rotation.rotate(scaleOffset(c.localOffset, obj.scale));
        math::Quat worldRot = (obj.rotation * c.localRotation).normalized();
        if (c.type == ColliderType::Hull) {
            const ShapeBuild hull = hullShape(arch->id, static_cast<u32>(i), obj.scale);
            if (hull.id.isNull()) {
                continue; // refused when the scene was read; a scale that flattens it makes no body
            }
            shape    = CollisionShapes::collider(hull.id);
            worldPos = obj.position + obj.rotation.rotate(hull.centerOfMass);
            worldRot = obj.rotation;
        }
        const BodyHandle body     = world.createBody(dynamic ? BodyType::Dynamic : BodyType::Static, shape, physMat, worldPos, worldRot);
        if (dynamic) {
            dynamicBody = body;
        }
        if (outBodies != nullptr) {
            SceneBodyInfo info{};
            info.body           = body;
            info.name           = obj.name;
            info.archetypeId    = obj.archetypeId;
            info.role           = obj.role;
            info.colliderIndex  = static_cast<u32>(i);
            info.fittedToBounds = useFitted;
            outBodies->push_back(std::move(info));
        }
    }
    return dynamicBody;
}

bool SceneManifest::instantiatePhysicsOnly(
    PhysicsWorld& world,
    std::string* outError,
    std::vector<SceneBodyInfo>* outBodies) const {
    for (const StandaloneColliderDesc& col : m_standaloneColliders) {
        createStandaloneBody(world, col, outBodies);
    }

    std::unordered_map<std::string, AABB> fittedBounds; // archetypes without colliders
    for (const SceneObjectDesc& obj : m_objects) {
        if (obj.role == SceneObjectRole::Decor) {
            continue;
        }
        const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
        if (arch == nullptr) {
            reportError(outError, std::format("SceneManifest: missing archetype '{}'.", obj.archetypeId));
            return false;
        }
        AABB bounds{};
        if (arch->colliders.empty()) {
            auto it = fittedBounds.find(arch->id);
            if (it == fittedBounds.end()) {
                GltfModelData data{};
                if (!loadGltfModelData(m_baseDir / arch->modelRelativePath, data, outError)) {
                    return false;
                }
                it = fittedBounds.emplace(arch->id, data.modelBounds).first;
            }
            bounds = it->second;
        }
        createObjectBodies(world, obj, bounds, outBodies);
    }

    world.updateBroadphase();
    return true;
}

bool SceneManifest::instantiate(
    GraphicsDevice& device,
    Scene& scene,
    PhysicsWorld& world,
    AssetCache& cache,
    std::vector<DynamicVisualLink>& outDynamicLinks,
    std::string* outError,
    std::vector<SceneBodyInfo>* outBodies) const {
    outDynamicLinks.clear();

    scene.directionalLight() = m_directionalLight;
    scene.pointLight()       = m_pointLight;
    scene.environment()      = m_environment;

    // 1. Preload all unique archetype models through AssetCache
    std::unordered_map<std::string, std::shared_ptr<const ModelAsset>> loadedModels;
    for (const auto& [id, arch] : m_archetypes) {
        const std::filesystem::path fullPath = m_baseDir / arch.modelRelativePath;
        std::shared_ptr<const ModelAsset> model = cache.loadModel(device, fullPath, outError);
        if (!model) {
            return false;
        }
        loadedModels.emplace(id, std::move(model));
    }

    // 2. Standalone physics colliders (terrain slabs, invisible barriers, etc.)
    for (const StandaloneColliderDesc& col : m_standaloneColliders) {
        createStandaloneBody(world, col, outBodies);
    }

    // 3. Instantiate scene objects (visual entities + static compound or dynamic colliders)
    for (const SceneObjectDesc& obj : m_objects) {
        const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
        const auto modelIt             = loadedModels.find(obj.archetypeId);
        if (arch == nullptr || modelIt == loadedModels.end() || !modelIt->second) {
            reportError(outError, std::format("SceneManifest: model for archetype '{}' not loaded.", obj.archetypeId));
            return false;
        }
        instantiateObject(scene, world, cache, *modelIt->second, obj, outDynamicLinks, outBodies);
    }

    world.updateBroadphase();
    return true;
}

BodyHandle SceneManifest::instantiateObject(
    Scene& scene,
    PhysicsWorld& world,
    AssetCache& cache,
    const ModelAsset& model,
    const SceneObjectDesc& obj,
    std::vector<DynamicVisualLink>& dynamicLinks,
    std::vector<SceneBodyInfo>* outBodies) const {
    const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
    if (arch == nullptr) {
        return {};
    }

    Transform instTransform{};
    instTransform.position = obj.position;
    instTransform.rotation = obj.rotation;
    instTransform.scale    = obj.scale;

    std::vector<EntityHandle> createdEntities;
    cache.instantiate(
        scene,
        model,
        instTransform,
        obj.name,
        arch->castsShadow,
        &createdEntities,
        arch->tintColor,
        arch->uvScale
    );

    const BodyHandle body = createObjectBodies(world, obj, model.bounds, outBodies);
    const RigidBody* rb   = (obj.role == SceneObjectRole::Dynamic) ? world.getBody(body) : nullptr;
    if (rb == nullptr) {
        return {};
    }
    const math::Vec3 worldPos = rb->position;
    const math::Quat worldRot = rb->rotation;

    DynamicVisualLink link{};
    link.name = obj.name;
    link.body = body;
    const math::Quat invBodyRot = worldRot.conjugate();
    for (const EntityHandle eh : createdEntities) {
        if (const Entity* e = scene.get(eh)) {
            DynamicVisualLink::PartOffset po{};
            po.entity        = eh;
            po.localPosition = invBodyRot.rotate(e->transform.position - worldPos);
            po.localRotation = (invBodyRot * e->transform.rotation).normalized();
            po.worldScale    = e->transform.scale;
            link.parts.push_back(po);
        }
    }
    dynamicLinks.push_back(std::move(link));
    return body;
}

void SceneManifest::syncDynamicVisuals(
    const PhysicsWorld& world,
    Scene& scene,
    std::span<const DynamicVisualLink> links) noexcept {
    for (const DynamicVisualLink& link : links) {
        const RigidBody* body = world.getBody(link.body);
        if (body == nullptr) {
            continue;
        }
        for (const DynamicVisualLink::PartOffset& part : link.parts) {
            Entity* entity = scene.get(part.entity);
            if (entity == nullptr) {
                continue;
            }
            entity->transform.position = body->position + body->rotation.rotate(part.localPosition);
            entity->transform.rotation = (body->rotation * part.localRotation).normalized();
            entity->transform.scale    = part.worldScale;
        }
    }
}

} // namespace agi
