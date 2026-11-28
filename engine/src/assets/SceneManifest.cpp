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
        } else {
            reportError(outError, std::format("Scene line {}: unknown directive '{}'.", lineNumber, cmd));
            return false;
        }
    }

    return true;
}

bool SceneManifest::instantiatePhysicsOnly(
    PhysicsWorld& world,
    std::string* outError) const {
    for (const StandaloneColliderDesc& col : m_standaloneColliders) {
        const BodyType bodyType = (col.role == SceneObjectRole::Dynamic) ? BodyType::Dynamic : BodyType::Static;
        const Collider shape = (col.type == ColliderType::Sphere)
            ? Collider::makeSphere(col.radius)
            : Collider::makeBox(col.halfExtents);
        world.createBody(bodyType, shape, resolvePhysicsMaterial(col.materialPreset), col.position, col.rotation);
    }

    for (const SceneObjectDesc& obj : m_objects) {
        if (obj.role == SceneObjectRole::Decor) {
            continue;
        }
        const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
        if (arch == nullptr) {
            reportError(outError, std::format("SceneManifest: missing archetype '{}'.", obj.archetypeId));
            return false;
        }
        if (arch->colliders.empty()) {
            continue;
        }

        const PhysicsMaterial physMat = resolvePhysicsMaterial(obj.materialPreset);
        if (obj.role == SceneObjectRole::Dynamic) {
            const ArchetypeColliderDesc& c0 = arch->colliders.front();
            const Collider shape            = scaleArchetypeCollider(c0, obj.scale);
            const math::Vec3 worldPos       = obj.position + obj.rotation.rotate(scaleOffset(c0.localOffset, obj.scale));
            const math::Quat worldRot       = (obj.rotation * c0.localRotation).normalized();
            world.createBody(BodyType::Dynamic, shape, physMat, worldPos, worldRot);
        } else {
            for (const ArchetypeColliderDesc& c : arch->colliders) {
                const Collider shape      = scaleArchetypeCollider(c, obj.scale);
                const math::Vec3 worldPos = obj.position + obj.rotation.rotate(scaleOffset(c.localOffset, obj.scale));
                const math::Quat worldRot = (obj.rotation * c.localRotation).normalized();
                world.createBody(BodyType::Static, shape, physMat, worldPos, worldRot);
            }
        }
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
    std::string* outError) const {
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
        const BodyType bodyType = (col.role == SceneObjectRole::Dynamic) ? BodyType::Dynamic : BodyType::Static;
        const Collider shape = (col.type == ColliderType::Sphere)
            ? Collider::makeSphere(col.radius)
            : Collider::makeBox(col.halfExtents);
        world.createBody(bodyType, shape, resolvePhysicsMaterial(col.materialPreset), col.position, col.rotation);
    }

    // 3. Instantiate scene objects (visual entities + static compound or dynamic colliders)
    for (const SceneObjectDesc& obj : m_objects) {
        const SceneArchetypeDesc* arch = findArchetype(obj.archetypeId);
        const auto modelIt             = loadedModels.find(obj.archetypeId);
        if (arch == nullptr || modelIt == loadedModels.end() || !modelIt->second) {
            reportError(outError, std::format("SceneManifest: model for archetype '{}' not loaded.", obj.archetypeId));
            return false;
        }
        const ModelAsset& model = *modelIt->second;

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

        if (obj.role == SceneObjectRole::Decor) {
            continue;
        }

        const PhysicsMaterial physMat = resolvePhysicsMaterial(obj.materialPreset);

        if (obj.role == SceneObjectRole::Static) {
            if (!arch->colliders.empty()) {
                for (const ArchetypeColliderDesc& c : arch->colliders) {
                    const Collider shape      = scaleArchetypeCollider(c, obj.scale);
                    const math::Vec3 worldPos = obj.position + obj.rotation.rotate(scaleOffset(c.localOffset, obj.scale));
                    const math::Quat worldRot = (obj.rotation * c.localRotation).normalized();
                    world.createBody(BodyType::Static, shape, physMat, worldPos, worldRot);
                }
            } else {
                // Automatic fallback box collider from the model's bounds
                const math::Vec3 localCenter = (model.bounds.min + model.bounds.max) * 0.5f;
                const math::Vec3 localHalf   = (model.bounds.max - model.bounds.min) * 0.5f;
                ArchetypeColliderDesc autoCol{};
                autoCol.type        = ColliderType::Box;
                autoCol.localOffset = localCenter;
                autoCol.halfExtents = localHalf;
                const Collider shape      = scaleArchetypeCollider(autoCol, obj.scale);
                const math::Vec3 worldPos = obj.position + obj.rotation.rotate(scaleOffset(localCenter, obj.scale));
                world.createBody(BodyType::Static, shape, physMat, worldPos, obj.rotation);
            }
        } else if (obj.role == SceneObjectRole::Dynamic) {
            ArchetypeColliderDesc c0{};
            if (!arch->colliders.empty()) {
                c0 = arch->colliders.front();
            } else {
                c0.type        = ColliderType::Box;
                c0.localOffset = (model.bounds.min + model.bounds.max) * 0.5f;
                c0.halfExtents = (model.bounds.max - model.bounds.min) * 0.5f;
            }
            const Collider shape      = scaleArchetypeCollider(c0, obj.scale);
            const math::Vec3 worldPos = obj.position + obj.rotation.rotate(scaleOffset(c0.localOffset, obj.scale));
            const math::Quat worldRot = (obj.rotation * c0.localRotation).normalized();
            const BodyHandle body     = world.createBody(BodyType::Dynamic, shape, physMat, worldPos, worldRot);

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
            outDynamicLinks.push_back(std::move(link));
        }
    }

    world.updateBroadphase();
    return true;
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
