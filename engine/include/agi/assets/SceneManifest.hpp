#pragma once

#include "agi/assets/GltfAsset.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/math/Vec4.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/physics/CollisionShapes.hpp"
#include "agi/physics/PhysicsMaterial.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include "agi/renderer/Material.hpp"
#include "agi/scene/Light.hpp"
#include "agi/scene/Scene.hpp"
#include "agi/scene/Transform.hpp"

#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace agi {

enum class SceneObjectRole : u8 {
    Static  = 0,
    Dynamic = 1,
    Decor   = 2
};

enum class SceneMaterialPreset : u8 {
    Wood   = 0,
    Stone  = 1,
    Metal  = 2,
    Rubber = 3,
    Ice    = 4, // v0.6.2
    Flesh  = 5  // v0.6.2: a living body, or a fixture standing for one
};

// A simplified collider in an archetype's local model space: a box, a sphere
// or (v0.6.7C-R1) a convex hull, for what a box cannot be: the slope of a
// roof's gable, a round tower, a boulder.
struct ArchetypeColliderDesc {
    ColliderType type{ColliderType::Box};
    math::Vec3   localOffset{0.0f, 0.0f, 0.0f};
    math::Quat   localRotation{math::Quat::identity()};
    math::Vec3   halfExtents{0.5f, 0.5f, 0.5f};
    f32          radius{0.5f};
    // Hull: its points in model space (archetype_hull, archetype_cone,
    // archetype_model_hull). The shape is built once per scale it is used at.
    std::vector<math::Vec3> points;
};

// Reusable asset archetype mapping a logical ID to a glTF/GLB file, default
// rendering parameters, and compound simplified colliders.
struct SceneArchetypeDesc {
    std::string                        id;
    std::string                        modelRelativePath;
    math::Vec4                         tintColor{1.0f, 1.0f, 1.0f, 1.0f};
    math::Vec2                         uvScale{1.0f, 1.0f};
    bool                               castsShadow{true};
    std::vector<ArchetypeColliderDesc> colliders;
    // Northern Valley: archetype_shading / archetype_wind (Material fields of every part).
    Material::Shading                  shading{Material::Shading::Lit};
    f32                                emissive{1.0f};
    f32                                macroTiling{0.21f};
    f32                                windSway{0.0f};
};

// Ground of uneven height (Northern Valley): a grid of (nx + 1) x (nz + 1)
// heights, x fastest, read from a file of little-endian floats. Physics only:
// what is drawn is a model of the same grid. Each cell is solid as the convex
// hull of its four corners and of a floor 1.5 m under the lowest; the drawn
// cell must split along the diagonal that makes it convex (the ridge), and
// then what is drawn is what is solid. Cells are grouped 4 x 4 into static
// compound bodies, all named after the heightfield.
struct SceneHeightfieldDesc {
    std::string         name;
    SceneMaterialPreset materialPreset{SceneMaterialPreset::Stone};
    f32                 originX{0.0f};
    f32                 originZ{0.0f};
    f32                 cell{1.0f};
    u32                 nx{0};
    u32                 nz{0};
    std::vector<f32>    heights; // (nx + 1) * (nz + 1)

    [[nodiscard]] bool contains(f32 x, f32 z) const noexcept;
    // Height of the solid surface at (x, z) (clamped to the grid).
    [[nodiscard]] f32 heightAt(f32 x, f32 z) const noexcept;
};

struct SceneObjectDesc {
    std::string         name;
    std::string         archetypeId;
    SceneObjectRole     role{SceneObjectRole::Static};
    SceneMaterialPreset materialPreset{SceneMaterialPreset::Wood};
    math::Vec3          position{0.0f, 0.0f, 0.0f};
    math::Quat          rotation{math::Quat::identity()};
    math::Vec3          scale{1.0f, 1.0f, 1.0f};
};

struct StandaloneColliderDesc {
    std::string         name;
    SceneObjectRole     role{SceneObjectRole::Static};
    SceneMaterialPreset materialPreset{SceneMaterialPreset::Stone};
    ColliderType        type{ColliderType::Box};
    math::Vec3          position{0.0f, 0.0f, 0.0f};
    math::Quat          rotation{math::Quat::identity()};
    math::Vec3          halfExtents{0.5f, 0.5f, 0.5f};
    f32                 radius{0.5f};
};

// Water standing on the ground at the start (v0.6.2): a puddle, or a sheet of
// ice when its temperature is below zero. Data only: SceneManifest creates
// nothing for it; whoever owns an elements::ElementWorld places it.
struct SceneWaterDesc {
    std::string name;
    math::Vec3  position{0.0f, 0.0f, 0.0f}; // on the ground
    f32         radius{1.0f};               // m
    f32         depth{2.0f};                // mm of water (= kg/m^2)
    f32         conductivity{0.25f};        // 0..1: how well this water carries charge
    f32         temperature{15.0f};         // deg C
};

// A sound of the place (Northern Valley): a loop heard within `radius` of a point,
// louder towards it. Data only; whoever plays sounds reads it (the clip is a name).
struct SceneSoundDesc {
    std::string clip;
    math::Vec3  position{0.0f, 0.0f, 0.0f};
    f32         radius{10.0f};
    f32         volume{1.0f};
};

// Runtime link between a dynamic PhysicsWorld body and its visual entities,
// supporting bottom-pivoted and multi-part glTF models.
struct DynamicVisualLink {
    struct PartOffset {
        EntityHandle entity{};
        math::Vec3   localPosition{}; // Relative to the RigidBody center in body-local space
        math::Quat   localRotation{math::Quat::identity()};
        math::Vec3   worldScale{1.0f, 1.0f, 1.0f};
    };

    std::string             name;
    BodyHandle              body{};
    std::vector<PartOffset> parts;
};

// What created one PhysicsWorld body of a manifest (v0.5.3): lets debug views
// and diagnostics name the object or collider behind any body, instead of
// guessing from positions.
struct SceneBodyInfo {
    BodyHandle      body{};
    std::string     name;               // object or standalone collider name
    std::string     archetypeId;        // empty for standalone colliders
    SceneObjectRole role{SceneObjectRole::Static};
    u32             colliderIndex{0};   // position in the archetype compound
    bool            fittedToBounds{false}; // box derived from the model bounds (no archetype collider)
};

// Parsed representation of a .scene description file.
class SceneManifest {
public:
    SceneManifest() = default;

    // Loads a text-based .scene file from disk.
    [[nodiscard]] bool loadFromFile(
        const std::filesystem::path& sceneFilePath,
        std::string* outError = nullptr
    );

    // Parses a .scene description from an in-memory string.
    [[nodiscard]] bool loadFromString(
        std::string_view text,
        const std::filesystem::path& assetBaseDir,
        std::string* outError = nullptr
    );

    // Populates only the PhysicsWorld (static compound colliders + dynamic
    // bodies) without requiring a window or D3D12 GraphicsDevice. Creates
    // exactly the bodies instantiate() creates, in the same order: archetypes
    // without colliders read their model bounds from disk (CPU only).
    [[nodiscard]] bool instantiatePhysicsOnly(
        PhysicsWorld& world,
        std::string* outError = nullptr,
        std::vector<SceneBodyInfo>* outBodies = nullptr
    ) const;

    // Loads all referenced glTF/GLB assets through `cache`, populates `scene`
    // with visual entities and environment settings, and populates `world`
    // with static compound colliders and dynamic bodies.
    // The steps of instantiate, in order, for a program that shows its loading.
    enum class LoadStep : u8 {
        PreparingModels = 0, // models read and images decoded (worker threads)
        UploadingModels,     // textures and meshes to the GPU
        BuildingTerrain,     // standalone colliders and heightfield bodies
        PlacingObjects,      // entities and bodies of every object, then the broadphase
    };
    using LoadProgress = std::function<void(LoadStep)>;

    [[nodiscard]] bool instantiate(
        GraphicsDevice& device,
        Scene& scene,
        PhysicsWorld& world,
        AssetCache& cache,
        std::vector<DynamicVisualLink>& outDynamicLinks,
        std::string* outError = nullptr,
        std::vector<SceneBodyInfo>* outBodies = nullptr,
        const LoadProgress& progress = {}
    ) const;

    // The pieces instantiate() and instantiatePhysicsOnly() are made of, for
    // tools and tests that build part of a scene. None of them refreshes the
    // broadphase: call PhysicsWorld::updateBroadphase() after bulk creation.

    // Creates the body of one standalone collider.
    BodyHandle createStandaloneBody(PhysicsWorld& world, const StandaloneColliderDesc& col,
                                    std::vector<SceneBodyInfo>* outBodies = nullptr) const;
    // Creates the bodies of one object: every archetype collider for a static
    // object, the first one for a dynamic object (its single rigid body), or
    // a box fitted to `modelBounds` when the archetype declares none. Decor
    // objects create nothing. Returns the dynamic body (null otherwise).
    BodyHandle createObjectBodies(PhysicsWorld& world, const SceneObjectDesc& obj, const AABB& modelBounds,
                                  std::vector<SceneBodyInfo>* outBodies = nullptr) const;
    // Creates the visual entities and the bodies of one object of a known
    // archetype (`model` is that archetype's model) and, for a dynamic object,
    // appends its visual link. Returns the dynamic body (null otherwise).
    BodyHandle instantiateObject(Scene& scene, PhysicsWorld& world, AssetCache& cache, const ModelAsset& model,
                                 const SceneObjectDesc& obj, std::vector<DynamicVisualLink>& dynamicLinks,
                                 std::vector<SceneBodyInfo>* outBodies = nullptr) const;

    // Updates the visual entities of dynamic glTF objects from their current
    // RigidBody poses.
    static void syncDynamicVisuals(
        const PhysicsWorld& world,
        Scene& scene,
        std::span<const DynamicVisualLink> links
    ) noexcept;

    [[nodiscard]] const std::filesystem::path& baseDirectory() const noexcept { return m_baseDir; }
    [[nodiscard]] const math::Vec3& spawnPosition() const noexcept { return m_spawnPosition; }
    [[nodiscard]] f32 spawnYawDegrees() const noexcept { return m_spawnYawDeg; }
    [[nodiscard]] f32 spawnPitchDegrees() const noexcept { return m_spawnPitchDeg; }

    [[nodiscard]] const DirectionalLight& directionalLight() const noexcept { return m_directionalLight; }
    [[nodiscard]] const PointLight& pointLight() const noexcept { return m_pointLight; }
    [[nodiscard]] const EnvironmentSettings& environment() const noexcept { return m_environment; }

    [[nodiscard]] const std::unordered_map<std::string, SceneArchetypeDesc>& archetypes() const noexcept { return m_archetypes; }
    [[nodiscard]] const std::vector<SceneObjectDesc>& objects() const noexcept { return m_objects; }
    [[nodiscard]] const std::vector<StandaloneColliderDesc>& standaloneColliders() const noexcept { return m_standaloneColliders; }
    [[nodiscard]] const std::vector<SceneWaterDesc>& waters() const noexcept { return m_waters; }
    [[nodiscard]] const std::vector<SceneHeightfieldDesc>& heightfields() const noexcept { return m_heightfields; }
    [[nodiscard]] const std::vector<PointLight>& extraPointLights() const noexcept { return m_extraPointLights; }
    [[nodiscard]] const std::vector<SceneSoundDesc>& sounds() const noexcept { return m_sounds; }
    // Creates the bodies of every heightfield (shapes built once per manifest).
    void createHeightfieldBodies(PhysicsWorld& world, std::vector<SceneBodyInfo>* outBodies = nullptr) const;

    [[nodiscard]] const SceneArchetypeDesc* findArchetype(std::string_view id) const noexcept;

    // The shape of a hull collider of an archetype at a scale, built the
    // first time it is asked for and kept while this manifest (or a copy of
    // it) lives. `centerOfMass` is in the scaled model space: the body goes
    // at position + rotation.rotate(centerOfMass). Null id: it does not build.
    [[nodiscard]] ShapeBuild hullShape(std::string_view archetypeId, u32 colliderIndex, const math::Vec3& scale) const;

private:
    // The hull shapes this manifest made. Shared by its copies; destroyed
    // with the last of them (a body left with one collides with nothing).
    struct HullShapes;
    mutable std::shared_ptr<HullShapes> m_hulls;

    std::filesystem::path                               m_baseDir{};
    math::Vec3                                          m_spawnPosition{0.0f, 0.0f, 0.0f};
    f32                                                 m_spawnYawDeg{0.0f};
    f32                                                 m_spawnPitchDeg{0.0f};
    DirectionalLight                                    m_directionalLight{};
    PointLight                                          m_pointLight{};
    EnvironmentSettings                                 m_environment{};
    std::unordered_map<std::string, SceneArchetypeDesc> m_archetypes;
    std::vector<SceneObjectDesc>                        m_objects;
    std::vector<StandaloneColliderDesc>                 m_standaloneColliders;
    std::vector<SceneWaterDesc>                         m_waters;
    std::vector<SceneHeightfieldDesc>                   m_heightfields;
    std::vector<PointLight>                             m_extraPointLights;
    std::vector<SceneSoundDesc>                         m_sounds;
};

} // namespace agi
