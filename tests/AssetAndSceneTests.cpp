// Tests for the v0.5.1+ Asset Foundation & Scene Loader:
// - glTF 2.0 / GLB parsing (positions, normals, UVs, colors, indices, node
//   hierarchy, transforms, PBR material factors, embedded & external textures)
// - binary .glb round-trip serialization
// - real CC0 Poly Haven (.gltf) and Kenney (.glb) asset loading
// - GPU AssetCache geometry & texture deduplication across instances
// - view & shadow frustum culling in Renderer
// - data-driven SceneManifest parsing, compound colliders, and hot-swapping
//   assets/transforms without recompiling C++.

#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "agi/Engine.hpp"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec2;
using math::Vec3;
using math::Vec4;

int g_failures = 0;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

[[nodiscard]] bool near(f32 a, f32 b, f32 eps = 1.0e-3f) noexcept {
    return std::fabs(a - b) <= eps;
}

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

void testGltfRoundTripAndHierarchy() {
    GltfModelData src{};

    // Embedded 4x4 RGBA8 texture
    GltfImageData img{};
    img.name   = "test_checker";
    img.width  = 4;
    img.height = 4;
    img.rgbaPixels.resize(16);
    for (u32 i = 0; i < 16; ++i) {
        img.rgbaPixels[i] = (i % 2 == 0) ? 0xFF2080E0u : 0xFFE08020u;
    }
    src.images.push_back(img);

    GltfMaterialData mat{};
    mat.name                = "wood_mat";
    mat.baseColor           = {0.9f, 0.8f, 0.7f, 1.0f};
    mat.baseColorImageIndex = 0;
    mat.metallicFactor      = 0.1f;
    mat.roughnessFactor     = 0.6f;
    src.materials.push_back(mat);

    GltfPrimitiveData prim{};
    prim.materialIndex = 0;
    prim.mesh          = Primitives::buildCubeData(2.0f);
    src.primitives.push_back(prim);

    GltfMeshGroupData group{};
    group.name             = "cube_group";
    group.primitiveIndices = {0u};
    src.meshGroups.push_back(group);

    // Parent node at (4, 2, -3) rotated 90 deg around Y, child node offset by (0, 3, 1)
    GltfNodeData parentNode{};
    parentNode.name                    = "root_parent";
    parentNode.parentIndex             = -1;
    parentNode.children                = {1u};
    parentNode.localTransform.position = {4.0f, 2.0f, -3.0f};
    parentNode.localTransform.rotation = Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, math::kHalfPi);
    parentNode.localTransform.scale    = {1.0f, 1.0f, 1.0f};
    parentNode.meshGroupIndex          = 0;

    GltfNodeData childNode{};
    childNode.name                    = "child_part";
    childNode.parentIndex             = 0;
    childNode.localTransform.position = {0.0f, 3.0f, 2.0f};
    childNode.localTransform.rotation = Quat::identity();
    childNode.localTransform.scale    = {0.5f, 0.5f, 0.5f};
    childNode.meshGroupIndex          = 0;

    src.nodes.push_back(parentNode);
    src.nodes.push_back(childNode);

    const std::filesystem::path tmpGlb = std::filesystem::temp_directory_path() / "agi_test_hierarchy.glb";
    std::string err;
    AGI_EXPECT(writeGlbFile(tmpGlb, src, &err));

    GltfModelData loaded{};
    AGI_EXPECT(loadGltfModelData(tmpGlb, loaded, &err));
    AGI_EXPECT(loaded.images.size() == 1u);
    AGI_EXPECT(loaded.images[0].width == 4u && loaded.images[0].height == 4u);
    AGI_EXPECT(loaded.images[0].rgbaPixels == img.rgbaPixels);

    AGI_EXPECT(loaded.materials.size() == 1u);
    AGI_EXPECT(near(loaded.materials[0].baseColor.x, 0.9f, 1.0e-3f));
    AGI_EXPECT(loaded.materials[0].baseColorImageIndex == 0);

    AGI_EXPECT(loaded.primitives.size() == 1u);
    AGI_EXPECT(loaded.primitives[0].mesh.vertices.size() == 24u);
    AGI_EXPECT(loaded.primitives[0].mesh.indices.size() == 36u);

    AGI_EXPECT(loaded.nodes.size() == 2u);
    AGI_EXPECT(loaded.nodes[1].parentIndex == 0);
    // Child local position (0, 3, 2) rotated +90 deg around Y becomes (2, 3, 0), plus parent (4, 2, -3) = (6, 5, -3)
    const Vec3 childWorldPos = loaded.nodes[1].worldTransform.position;
    AGI_EXPECT(near(childWorldPos.x, 6.0f, 1.0e-2f));
    AGI_EXPECT(near(childWorldPos.y, 5.0f, 1.0e-2f));
    AGI_EXPECT(near(childWorldPos.z, -3.0f, 1.0e-2f));
    AGI_EXPECT(near(loaded.nodes[1].worldTransform.scale.x, 0.5f, 1.0e-2f));

    std::error_code ec;
    std::filesystem::remove(tmpGlb, ec);
}

void testRealVillageAssetsLoad() {
    const std::filesystem::path assetsDir = findVillageAssetsDir();
    std::string err;
    AGI_EXPECT(village::ensureVillageAssetsOnDisk(assetsDir, &err));

    const char* requiredModels[] = {
        "polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf",
        "polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf",
        "polyhaven/wooden_table_02/wooden_table_02_1k.gltf",
        "polyhaven/wooden_stool_01/wooden_stool_01_1k.gltf",
        "polyhaven/wooden_bucket_01/wooden_bucket_01_1k.gltf",
        "polyhaven/stone_fire_pit/stone_fire_pit_1k.gltf",
        "kenney/cart.glb",
        "kenney/fence.glb",
        "kenney/stall-red.glb",
        "kenney/windmill.glb",
        "models/nordic_longhouse.glb",
        "models/nordic_cottage_a.glb",
        "models/nordic_pine_tall.glb",
        "models/nordic_runestone_altar.glb",
        "models/nordic_terrain.glb"
    };

    AssetCache cache{};
    for (const char* rel : requiredModels) {
        const std::filesystem::path fullPath = assetsDir / rel;
        const auto model = cache.loadCpuModel(fullPath, &err);
        AGI_EXPECT(model != nullptr);
        if (model) {
            AGI_EXPECT(!model->primitives.empty());
            AGI_EXPECT(model->totalVertices >= 4u);
            AGI_EXPECT(model->totalTriangles >= 2u);
            const Vec3 size = model->modelBounds.max - model->modelBounds.min;
            AGI_EXPECT(size.x > 0.05f && size.y > 0.01f && size.z > 0.05f);
        }
    }
    // Second load of the same model hits the CPU cache
    const u32 loadedBefore = cache.stats().cpuModelsLoaded;
    const auto barrelAgain = cache.loadCpuModel(assetsDir / "polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf", &err);
    AGI_EXPECT(barrelAgain != nullptr);
    AGI_EXPECT(cache.stats().cpuModelsLoaded == loadedBefore);
    AGI_EXPECT(cache.stats().cpuModelCacheHits == 1u);
}

void testAssetCacheSharingAndCulling() {
    const std::filesystem::path assetsDir = findVillageAssetsDir();
    GraphicsDevice device{};
    if (!device.initialize(GraphicsDeviceDesc{.nativeWindowHandle = nullptr, .width = 320, .height = 180})) {
        std::cerr << "[FAIL] Failed to initialize headless D3D12 device\n";
        ++g_failures;
        return;
    }
    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));

    AssetCache cache{};
    std::string err;
    const auto barrelModel1 = cache.loadModel(device, assetsDir / "polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf", &err);
    const auto barrelModel2 = cache.loadModel(device, assetsDir / "polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf", &err);
    AGI_EXPECT(barrelModel1 != nullptr && barrelModel1 == barrelModel2);
    AGI_EXPECT(cache.stats().gpuModelsLoaded == 1u);
    AGI_EXPECT(cache.stats().gpuModelCacheHits == 1u);
    const u32 meshesAfterBarrel   = cache.stats().uniqueMeshesUploaded;
    const u32 texturesAfterBarrel = cache.stats().uniqueTexturesUploaded;
    AGI_EXPECT(meshesAfterBarrel >= 1u && texturesAfterBarrel >= 1u);

    Scene scene{};
    scene.camera().setPerspective(math::radians(60.0f), 16.0f / 9.0f, 0.1f, 200.0f);
    scene.camera().setPosition({0.0f, 1.5f, 0.0f});
    scene.camera().setOrientation(0.0f, 0.0f); // looking along +Z
    scene.directionalLight().castsShadows = false;

    std::vector<EntityHandle> frontEntities;
    std::vector<EntityHandle> backEntities;

    // Place 10 barrel instances in front of the camera (+Z) and 10 behind (-Z)
    for (int i = 0; i < 10; ++i) {
        Transform tfFront{};
        tfFront.position = {static_cast<f32>(i - 5) * 0.6f, 0.0f, 8.0f};
        cache.instantiate(scene, *barrelModel1, tfFront, "front_barrel", true, &frontEntities);

        Transform tfBack{};
        tfBack.position = {static_cast<f32>(i - 5) * 0.6f, 0.0f, -25.0f};
        cache.instantiate(scene, *barrelModel1, tfBack, "back_barrel", true, &backEntities);
    }

    // No extra GPU meshes or textures were uploaded across 20 instances!
    AGI_EXPECT(cache.stats().uniqueMeshesUploaded == meshesAfterBarrel);
    AGI_EXPECT(cache.stats().uniqueTexturesUploaded == texturesAfterBarrel);
    AGI_EXPECT(frontEntities.size() >= 10u && backEntities.size() >= 10u);

    const Entity* e0 = scene.get(frontEntities[0]);
    const Entity* e1 = scene.get(backEntities[0]);
    AGI_EXPECT(e0 != nullptr && e1 != nullptr);
    AGI_EXPECT(e0->mesh.get() == e1->mesh.get());
    AGI_EXPECT(e0->material.albedoTexture.get() == e1->material.albedoTexture.get());

    // 1. Render without frustum culling: all 20 instances drawn
    renderer.setFrustumCullingEnabled(false);
    AGI_EXPECT(device.beginFrame({0.1f, 0.1f, 0.1f, 1.0f}));
    renderer.renderScene(device, scene);
    AGI_EXPECT(device.endFrame());
    const u32 totalUnCulledDraws = renderer.lastFrameStats().drawCalls;
    AGI_EXPECT(totalUnCulledDraws == static_cast<u32>(frontEntities.size() + backEntities.size()));
    AGI_EXPECT(renderer.lastFrameStats().culledDraws == 0u);

    // 2. Render with frustum culling: the 10 instances behind the camera are culled
    renderer.setFrustumCullingEnabled(true);
    AGI_EXPECT(device.beginFrame({0.1f, 0.1f, 0.1f, 1.0f}));
    renderer.renderScene(device, scene);
    AGI_EXPECT(device.endFrame());
    AGI_EXPECT(renderer.lastFrameStats().drawCalls == static_cast<u32>(frontEntities.size()));
    AGI_EXPECT(renderer.lastFrameStats().culledDraws == static_cast<u32>(backEntities.size()));

    cache.clear();
    renderer.shutdown();
    device.shutdown();
}

void testSceneManifestDataDrivenSwap() {
    const std::filesystem::path assetsDir = findVillageAssetsDir();
    const char* sceneTextV1 = R"SCENE(
spawn 1.0 0.5 -5.0 45.0 0.0
archetype prop polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf
archetype_box prop 0.0 0.44 0.0 0.33 0.44 0.33
object test_prop prop dynamic 2.0 0.0 6.0 30.0 0.0 0.0 1.0 1.0 1.0 wood
)SCENE";

    // Swap the archetype's model path and change the object's transform without changing C++ code
    const char* sceneTextV2 = R"SCENE(
spawn 1.0 0.5 -5.0 45.0 0.0
archetype prop polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf
archetype_box prop 0.0 0.34 0.0 0.34 0.34 0.34
object test_prop prop dynamic -4.0 1.0 12.0 90.0 0.0 0.0 2.0 2.0 2.0 wood
)SCENE";

    std::string err;
    SceneManifest m1{};
    AGI_EXPECT(m1.loadFromString(sceneTextV1, assetsDir, &err));
    AGI_EXPECT(near(m1.spawnPosition().x, 1.0f) && near(m1.spawnYawDegrees(), 45.0f));
    AGI_EXPECT(m1.objects().size() == 1u);

    PhysicsWorld world1{};
    AGI_EXPECT(m1.instantiatePhysicsOnly(world1, &err));
    AGI_EXPECT(world1.bodyCount() == 1u);
    AGI_EXPECT(near(world1.bodies()[0].position.x, 2.0f));
    AGI_EXPECT(near(world1.bodies()[0].position.y, 0.44f));

    SceneManifest m2{};
    AGI_EXPECT(m2.loadFromString(sceneTextV2, assetsDir, &err));
    PhysicsWorld world2{};
    AGI_EXPECT(m2.instantiatePhysicsOnly(world2, &err));
    AGI_EXPECT(world2.bodyCount() == 1u);
    AGI_EXPECT(near(world2.bodies()[0].position.x, -4.0f));
    AGI_EXPECT(near(world2.bodies()[0].position.y, 1.0f + 0.34f * 2.0f));
    AGI_EXPECT(near(world2.bodies()[0].collider.halfExtents.x, 0.34f * 2.0f));
}

} // namespace

int main() {
    testGltfRoundTripAndHierarchy();
    testRealVillageAssetsLoad();
    testAssetCacheSharingAndCulling();
    testSceneManifestDataDrivenSwap();

    if (g_failures != 0) {
        std::cerr << g_failures << " asset/scene test failure(s)\n";
        return 1;
    }
    std::cout << "All asset and scene foundation tests passed.\n";
    return 0;
}
