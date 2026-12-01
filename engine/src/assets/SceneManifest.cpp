#include "agi/assets/SceneManifest.hpp"
#include "agi/core/Log.hpp"
#include "agi/core/StartupTrace.hpp"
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
    // Heightfields: one compound per block of cells (built once), and the
    // hulls of its cells, destroyed after the compounds that hold them.
    struct Block {
        u32        field{0};
        ShapeBuild build{};
        math::Vec3 origin{};
    };
    bool               heightfieldsBuilt{false};
    std::vector<Block> blocks;
    std::vector<ShapeId> cellHulls;
    HullShapes() = default;
    HullShapes(const HullShapes&) = delete;
    HullShapes& operator=(const HullShapes&) = delete;
    ~HullShapes() {
        for (const Entry& e : entries) {
            CollisionShapes::destroy(e.build.id);
        }
        for (const Block& b : blocks) {
            CollisionShapes::destroy(b.build.id);
        }
        for (const ShapeId id : cellHulls) {
            CollisionShapes::destroy(id);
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
    StartupScope parseScope{StartupPhase::SceneParse};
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
    m_heightfields.clear();
    m_extraPointLights.clear();
    m_sounds.clear();
    m_hulls.reset(); // the shapes of the scene that was here
    bool havePointLight = false;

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
            // The first is the scene's point light; every further one is an extra light.
            PointLight light{};
            if (!(ls >> light.position.x >> light.position.y >> light.position.z
                     >> light.color.x >> light.color.y >> light.color.z
                     >> light.intensity >> light.range)) {
                reportError(outError, std::format("Scene line {}: invalid 'point_light' directive.", lineNumber));
                return false;
            }
            light.enabled = light.intensity > 0.0f && light.range > 0.0f;
            if (!havePointLight) {
                m_pointLight   = light;
                havePointLight = true;
            } else {
                m_extraPointLights.push_back(light);
            }
        } else if (cmd == "fog_height") {
            if (!(ls >> m_environment.fogDensity >> m_environment.fogHeightFalloff >> m_environment.fogBaseHeight
                     >> m_environment.fogSunScatter) || !(m_environment.fogDensity >= 0.0f) || !(m_environment.fogHeightFalloff > 0.0f)) {
                reportError(outError, std::format("Scene line {}: 'fog_height density falloff base sun_scatter'.", lineNumber));
                return false;
            }
        } else if (cmd == "ambient_zone") {
            //   ambient_zone x0 y0 z0 x1 y1 z1 factor [soft]
            EnvironmentSettings::AmbientZone zone{};
            if (m_environment.ambientZoneCount >= EnvironmentSettings::kMaxAmbientZones ||
                !(ls >> zone.min.x >> zone.min.y >> zone.min.z >> zone.max.x >> zone.max.y >> zone.max.z >> zone.factor)) {
                reportError(outError, std::format("Scene line {}: 'ambient_zone x0 y0 z0 x1 y1 z1 factor [soft]', at most {}.", lineNumber,
                                                  EnvironmentSettings::kMaxAmbientZones));
                return false;
            }
            ls >> zone.soft;
            m_environment.ambientZones[m_environment.ambientZoneCount++] = zone;
        } else if (cmd == "sound") {
            //   sound clip x y z radius volume
            SceneSoundDesc sound{};
            if (!(ls >> sound.clip >> sound.position.x >> sound.position.y >> sound.position.z >> sound.radius >> sound.volume) ||
                !(sound.radius > 0.0f) || !(sound.volume >= 0.0f)) {
                reportError(outError, std::format("Scene line {}: 'sound clip x y z radius volume'.", lineNumber));
                return false;
            }
            m_sounds.push_back(std::move(sound));
        } else if (cmd == "wind") {
            if (!(ls >> m_environment.windStrength >> m_environment.windDirX >> m_environment.windDirZ)) {
                reportError(outError, std::format("Scene line {}: 'wind strength dir_x dir_z'.", lineNumber));
                return false;
            }
            const f32 len = std::sqrt(m_environment.windDirX * m_environment.windDirX + m_environment.windDirZ * m_environment.windDirZ);
            if (len > 1.0e-4f) {
                m_environment.windDirX /= len;
                m_environment.windDirZ /= len;
            }
        } else if (cmd == "archetype_shading" || cmd == "archetype_wind") {
            //   archetype_shading id lit|unlit|sky|splat|foliage [emissive] [macro_tiling]
            //   archetype_wind    id sway
            std::string id;
            if (!(ls >> id)) {
                reportError(outError, std::format("Scene line {}: invalid '{}' directive.", lineNumber, cmd));
                return false;
            }
            auto it = m_archetypes.find(id);
            if (it == m_archetypes.end()) {
                reportError(outError, std::format("Scene line {}: unknown archetype '{}'.", lineNumber, id));
                return false;
            }
            if (cmd == "archetype_wind") {
                if (!(ls >> it->second.windSway) || !(it->second.windSway >= 0.0f)) {
                    reportError(outError, std::format("Scene line {}: 'archetype_wind id sway'.", lineNumber));
                    return false;
                }
            } else {
                std::string mode;
                ls >> mode;
                if (mode == "lit") it->second.shading = Material::Shading::Lit;
                else if (mode == "unlit") it->second.shading = Material::Shading::Unlit;
                else if (mode == "sky") it->second.shading = Material::Shading::Sky;
                else if (mode == "splat") it->second.shading = Material::Shading::Splat;
                else if (mode == "foliage") it->second.shading = Material::Shading::Foliage;
                else {
                    reportError(outError, std::format("Scene line {}: shading is lit, unlit, sky, splat or foliage.", lineNumber));
                    return false;
                }
                ls >> it->second.emissive >> it->second.macroTiling;
            }
        } else if (cmd == "heightfield") {
            //   heightfield name file x0 z0 cell nx nz [material]
            SceneHeightfieldDesc field{};
            std::string file;
            if (!(ls >> field.name >> file >> field.originX >> field.originZ >> field.cell >> field.nx >> field.nz) ||
                !(field.cell > 0.05f) || field.nx == 0u || field.nz == 0u || field.nx > 4096u || field.nz > 4096u) {
                reportError(outError, std::format("Scene line {}: 'heightfield name file x0 z0 cell nx nz [material]'.", lineNumber));
                return false;
            }
            std::string matToken;
            field.materialPreset = (ls >> matToken) ? parseMaterialPreset(matToken, SceneObjectRole::Static) : SceneMaterialPreset::Stone;
            const usize count = static_cast<usize>(field.nx + 1u) * static_cast<usize>(field.nz + 1u);
            field.heights.resize(count);
            std::ifstream in(m_baseDir / file, std::ios::binary);
            if (!in || !in.read(reinterpret_cast<char*>(field.heights.data()), static_cast<std::streamsize>(count * sizeof(f32)))) {
                reportError(outError, std::format("Scene line {}: heightfield '{}' needs {} floats in '{}'.", lineNumber, field.name, count, file));
                return false;
            }
            for (const f32 h : field.heights) {
                if (!std::isfinite(h) || std::abs(h) > 1.0e5f) {
                    reportError(outError, std::format("Scene line {}: heightfield '{}' has a height that is not finite.", lineNumber, field.name));
                    return false;
                }
            }
            m_heightfields.push_back(std::move(field));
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
                // Only the points of the model: its images are not decoded.
                if (!loadGltfModelData(m_baseDir / it->second.modelRelativePath, data, &modelError, GltfLoadOptions{GltfImageLoading::None})) {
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

bool SceneHeightfieldDesc::contains(f32 x, f32 z) const noexcept {
    return x >= originX && z >= originZ && x <= originX + cell * static_cast<f32>(nx) && z <= originZ + cell * static_cast<f32>(nz);
}

f32 SceneHeightfieldDesc::heightAt(f32 x, f32 z) const noexcept {
    if (nx == 0u || nz == 0u || heights.empty()) {
        return 0.0f;
    }
    const f32 gx = std::clamp((x - originX) / cell, 0.0f, static_cast<f32>(nx) - 1.0e-4f);
    const f32 gz = std::clamp((z - originZ) / cell, 0.0f, static_cast<f32>(nz) - 1.0e-4f);
    const u32 ix = static_cast<u32>(gx);
    const u32 iz = static_cast<u32>(gz);
    const f32 fx = gx - static_cast<f32>(ix);
    const f32 fz = gz - static_cast<f32>(iz);
    const usize row = static_cast<usize>(nx) + 1u;
    const f32 h00 = heights[iz * row + ix];
    const f32 h10 = heights[iz * row + ix + 1u];
    const f32 h01 = heights[(iz + 1u) * row + ix];
    const f32 h11 = heights[(iz + 1u) * row + ix + 1u];
    // The upper surface of the cell's hull: the larger of the two splits (a
    // convex roof is the maximum of its two planes).
    const f32 a = (fx + fz <= 1.0f) ? h00 + (h10 - h00) * fx + (h01 - h00) * fz : h11 + (h01 - h11) * (1.0f - fx) + (h10 - h11) * (1.0f - fz);
    const f32 b = (fx >= fz) ? h00 + (h10 - h00) * fx + (h11 - h10) * fz : h00 + (h01 - h00) * fz + (h11 - h01) * fx;
    return std::max(a, b);
}

void SceneManifest::createHeightfieldBodies(PhysicsWorld& world, std::vector<SceneBodyInfo>* outBodies) const {
    if (m_heightfields.empty()) {
        return;
    }
    if (!m_hulls) {
        m_hulls = std::make_shared<HullShapes>();
    }
    StartupScope terrainScope{StartupPhase::Terrain};
    constexpr u32 kBlock = 4u; // 16 cells: the most children a compound holds
    if (!m_hulls->heightfieldsBuilt) {
        m_hulls->heightfieldsBuilt = true;
        std::vector<CompoundChild> children;
        for (u32 f = 0; f < static_cast<u32>(m_heightfields.size()); ++f) {
            const SceneHeightfieldDesc& field = m_heightfields[f];
            const usize row = static_cast<usize>(field.nx) + 1u;
            for (u32 bz = 0; bz < field.nz; bz += kBlock) {
                for (u32 bx = 0; bx < field.nx; bx += kBlock) {
                    const math::Vec3 origin{field.originX + field.cell * static_cast<f32>(bx), 0.0f,
                                            field.originZ + field.cell * static_cast<f32>(bz)};
                    children.clear();
                    for (u32 iz = bz; iz < std::min(bz + kBlock, field.nz); ++iz) {
                        for (u32 ix = bx; ix < std::min(bx + kBlock, field.nx); ++ix) {
                            const f32 x0 = field.cell * static_cast<f32>(ix - bx);
                            const f32 z0 = field.cell * static_cast<f32>(iz - bz);
                            const f32 x1 = x0 + field.cell;
                            const f32 z1 = z0 + field.cell;
                            const f32 h00 = field.heights[iz * row + ix];
                            const f32 h10 = field.heights[iz * row + ix + 1u];
                            const f32 h01 = field.heights[(iz + 1u) * row + ix];
                            const f32 h11 = field.heights[(iz + 1u) * row + ix + 1u];
                            const f32 floor = std::min(std::min(h00, h10), std::min(h01, h11)) - 1.5f;
                            const math::Vec3 points[8] = {{x0, h00, z0}, {x1, h10, z0}, {x0, h01, z1}, {x1, h11, z1},
                                                          {x0, floor, z0}, {x1, floor, z0}, {x0, floor, z1}, {x1, floor, z1}};
                            const ShapeBuild hull = CollisionShapes::createHull(points);
                            if (hull.id.isNull()) {
                                continue;
                            }
                            m_hulls->cellHulls.push_back(hull.id);
                            CompoundChild child{};
                            child.collider = CollisionShapes::collider(hull.id);
                            child.position = hull.centerOfMass;
                            children.push_back(child);
                        }
                    }
                    if (children.empty()) {
                        continue;
                    }
                    const ShapeBuild block = CollisionShapes::createCompound(children);
                    if (block.id.isNull()) {
                        AGI_LOG_WARN("Heightfield '{}': block ({}, {}) does not build ({}).", field.name, bx, bz,
                                     block.error != nullptr ? block.error : "no shape");
                        continue;
                    }
                    m_hulls->blocks.push_back({f, block, origin});
                }
            }
        }
    }
    for (const HullShapes::Block& block : m_hulls->blocks) {
        const SceneHeightfieldDesc& field = m_heightfields[block.field];
        const BodyHandle body = world.createBody(BodyType::Static, CollisionShapes::collider(block.build.id),
                                                 resolvePhysicsMaterial(field.materialPreset), block.origin + block.build.centerOfMass,
                                                 math::Quat::identity());
        if (outBodies != nullptr) {
            SceneBodyInfo info{};
            info.body = body;
            info.name = field.name;
            info.role = SceneObjectRole::Static;
            outBodies->push_back(std::move(info));
        }
    }
}

BodyHandle SceneManifest::createStandaloneBody(
    PhysicsWorld& world,
    const StandaloneColliderDesc& col,
    std::vector<SceneBodyInfo>* outBodies) const {
    StartupScope colliderScope{StartupPhase::Colliders};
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
    StartupScope colliderScope{StartupPhase::Colliders};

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
    createHeightfieldBodies(world, outBodies);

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
                if (!loadGltfModelData(m_baseDir / arch->modelRelativePath, data, outError, GltfLoadOptions{GltfImageLoading::None})) { // bounds only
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
    std::vector<SceneBodyInfo>* outBodies,
    const LoadProgress& progress) const {
    const auto step = [&](LoadStep s) {
        if (progress) {
            progress(s);
        }
    };
    outDynamicLinks.clear();

    scene.directionalLight() = m_directionalLight;
    scene.pointLight()       = m_pointLight;
    scene.environment()      = m_environment;

    // 1. Preload all unique archetype models through AssetCache: their CPU side and the
    //    image files they name are read and decoded on worker threads, then uploaded here.
    std::unordered_map<std::string, std::shared_ptr<const ModelAsset>> loadedModels;
    {
        std::vector<std::filesystem::path> modelPaths;
        modelPaths.reserve(m_archetypes.size());
        for (const auto& [id, arch] : m_archetypes) {
            modelPaths.push_back(m_baseDir / arch.modelRelativePath);
        }
        step(LoadStep::PreparingModels);
        cache.preloadCpuModels(modelPaths);
        step(LoadStep::UploadingModels);
        std::vector<std::shared_ptr<const ModelAsset>> models;
        if (!cache.loadModels(device, modelPaths, &models, outError)) {
            return false;
        }
        usize i = 0;
        for (const auto& [id, arch] : m_archetypes) {
            loadedModels.emplace(id, std::move(models[i++]));
        }
    }

    scene.extraPointLights() = m_extraPointLights;
    step(LoadStep::BuildingTerrain);
    // 2. Standalone physics colliders (terrain slabs, invisible barriers, etc.)
    for (const StandaloneColliderDesc& col : m_standaloneColliders) {
        createStandaloneBody(world, col, outBodies);
    }
    createHeightfieldBodies(world, outBodies);

    // 3. Instantiate scene objects (visual entities + static compound or dynamic colliders)
    step(LoadStep::PlacingObjects);
    for (const SceneObjectDesc& obj : m_objects) {
        const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
        const auto modelIt             = loadedModels.find(obj.archetypeId);
        if (arch == nullptr || modelIt == loadedModels.end() || !modelIt->second) {
            reportError(outError, std::format("SceneManifest: model for archetype '{}' not loaded.", obj.archetypeId));
            return false;
        }
        instantiateObject(scene, world, cache, *modelIt->second, obj, outDynamicLinks, outBodies);
    }

    {
        StartupScope broadphaseScope{StartupPhase::Broadphase};
        world.updateBroadphase();
    }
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
    {
    StartupScope entityScope{StartupPhase::Entities};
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
    }
    if (arch->shading != Material::Shading::Lit || arch->windSway > 0.0f) {
        for (const EntityHandle eh : createdEntities) {
            if (Entity* e = scene.get(eh)) {
                e->material.shading     = arch->shading;
                e->material.emissive    = arch->emissive;
                e->material.macroTiling = arch->macroTiling;
                e->material.windSway    = arch->windSway;
            }
        }
    }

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
