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
#include "agi/core/StartupTrace.hpp"

#include <algorithm>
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

// Startup performance (Northern Valley): AssetCache::loadModels uploads every mesh of many
// models through a few shared buffers and decodes each image file once, on worker threads.
// The oracle is loadModel called path by path (one upload and one wait per mesh): the
// batch must give the same models, parts, counts, bounds, textures and statistics, share
// one texture between the models that name one image file, decode no image twice, draw
// the same, and give every GPU buffer back once its models are gone.
void testBatchedModelLoadMatchesOneByOne() {
    const std::filesystem::path villageDir = findVillageAssetsDir();
    const std::filesystem::path valleyDir  = villageDir.parent_path() / "valley";
    // Under the Debug Layer and GPU-based validation: the shared buffers' barriers, copies
    // and lifetimes are checked by D3D12 itself (no ERROR or CORRUPTION message allowed).
    GraphicsDevice device{};
    if (!device.initialize(GraphicsDeviceDesc{.nativeWindowHandle = nullptr, .width = 320, .height = 180,
                                              .enableDebugLayer = true, .enableGpuValidation = true})) {
        std::cerr << "[FAIL] Failed to initialize headless D3D12 device\n";
        ++g_failures;
        return;
    }
    Renderer renderer{};
    AGI_EXPECT(renderer.initialize(device));
    const GraphicsMemoryStats memoryBefore = device.queryMemoryStats();

    // Five tree clumps name the same bark and needle images; two buildings share the log
    // textures; the barrel has its own; the last path repeats the first (a cache hit).
    const std::vector<std::filesystem::path> paths{
        valleyDir / "gen/trees_0_0.gltf", valleyDir / "gen/trees_0_1.gltf", valleyDir / "gen/trees_0_2.gltf",
        valleyDir / "gen/trees_0_3.gltf", valleyDir / "gen/trees_0_4.gltf", valleyDir / "gen/bld_barn.gltf",
        valleyDir / "gen/bld_house_family_a.gltf", villageDir / "polyhaven/wine_barrel_01/wine_barrel_01_1k.gltf",
        valleyDir / "gen/trees_0_0.gltf",
    };
    std::string err;
    {
        AssetCache oneByOne{};
        AssetCache batched{};
        std::vector<std::shared_ptr<const ModelAsset>> expected;
        for (const std::filesystem::path& path : paths) {
            expected.push_back(oneByOne.loadModel(device, path, &err));
            AGI_EXPECT(expected.back() != nullptr);
        }
        const u64 decodesBefore = StartupTrace::totals(StartupPhase::ImageDecode).count;
        std::vector<std::shared_ptr<const ModelAsset>> models;
        AGI_EXPECT(batched.loadModels(device, paths, &models, &err));
        const u64 decodes = StartupTrace::totals(StartupPhase::ImageDecode).count - decodesBefore;
        AGI_EXPECT(models.size() == paths.size());
        AGI_EXPECT(models.front() != nullptr && models.front() == models.back());

        const AssetCacheStats& a = oneByOne.stats();
        const AssetCacheStats& b = batched.stats();
        AGI_EXPECT(b.gpuModelsLoaded == a.gpuModelsLoaded && b.gpuModelsLoaded == 8u);
        AGI_EXPECT(b.gpuModelCacheHits == a.gpuModelCacheHits && b.gpuModelCacheHits == 1u);
        AGI_EXPECT(b.uniqueMeshesUploaded == a.uniqueMeshesUploaded);
        AGI_EXPECT(b.uniqueTexturesUploaded == a.uniqueTexturesUploaded);
        AGI_EXPECT(b.textureCacheHits == a.textureCacheHits);
        // No image is decoded twice: at most one decode per texture made.
        AGI_EXPECT(decodes <= b.uniqueTexturesUploaded);
        usize imagesNamed = 0; // by every model loaded, counted once per model
        for (usize m = 0; m + 1u < models.size(); ++m) {
            imagesNamed += models[m] && models[m]->cpuData ? models[m]->cpuData->images.size() : 0u;
        }
        AGI_EXPECT(b.uniqueTexturesUploaded < imagesNamed); // the shared files are one texture each

        for (usize m = 0; m < paths.size() && models[m] && expected[m]; ++m) {
            const ModelAsset& got  = *models[m];
            const ModelAsset& want = *expected[m];
            AGI_EXPECT(got.parts.size() == want.parts.size());
            AGI_EXPECT(got.totalVertices == want.totalVertices && got.totalTriangles == want.totalTriangles);
            for (usize p = 0; p < std::min(got.parts.size(), want.parts.size()); ++p) {
                const ModelPart& g = got.parts[p];
                const ModelPart& w = want.parts[p];
                AGI_EXPECT(g.name == w.name);
                AGI_EXPECT(g.mesh && w.mesh && g.mesh != w.mesh);
                if (g.mesh && w.mesh) {
                    AGI_EXPECT(g.mesh->vertexCount() == w.mesh->vertexCount());
                    AGI_EXPECT(g.mesh->indexCount() == w.mesh->indexCount());
                    AGI_EXPECT(near(g.mesh->localBounds().min.x, w.mesh->localBounds().min.x, 0.0f) &&
                               near(g.mesh->localBounds().max.y, w.mesh->localBounds().max.y, 0.0f));
                }
                AGI_EXPECT((g.material.albedoTexture == nullptr) == (w.material.albedoTexture == nullptr));
                if (g.material.albedoTexture && w.material.albedoTexture) {
                    AGI_EXPECT(g.material.albedoTexture->width() == w.material.albedoTexture->width());
                    AGI_EXPECT(g.material.albedoTexture->height() == w.material.albedoTexture->height());
                }
                AGI_EXPECT(g.material.alphaCutout == w.material.alphaCutout);
            }
        }
        // Two tree clumps that name tree_pine_0.png draw it from one texture.
        if (models[0] && models[1] && !models[0]->parts.empty()) {
            const Texture2D* pine = models[0]->parts.front().material.albedoTexture.get();
            AGI_EXPECT(pine != nullptr);
            AGI_EXPECT(std::any_of(models[1]->parts.begin(), models[1]->parts.end(),
                                   [&](const ModelPart& part) { return part.material.albedoTexture.get() == pine; }));
        }

        // Both draw the same: one instance of every model, culling off.
        const auto draws = [&](const std::vector<std::shared_ptr<const ModelAsset>>& set, AssetCache& cache) {
            Scene scene{};
            scene.camera().setPerspective(math::radians(60.0f), 16.0f / 9.0f, 0.1f, 400.0f);
            scene.directionalLight().castsShadows = false;
            for (usize m = 0; m + 1u < set.size(); ++m) {
                Transform tf{};
                tf.position = {static_cast<f32>(m) * 30.0f, 0.0f, 60.0f};
                cache.instantiate(scene, *set[m], tf, "model");
            }
            renderer.setFrustumCullingEnabled(false);
            AGI_EXPECT(device.beginFrame({0.1f, 0.1f, 0.1f, 1.0f}));
            renderer.renderScene(device, scene);
            AGI_EXPECT(device.endFrame());
            return renderer.lastFrameStats().drawCalls;
        };
        AGI_EXPECT(draws(models, batched) == draws(expected, oneByOne));
        AGI_EXPECT(device.state() != GraphicsBackendState::Failed);
    }
    // Both caches are gone: every buffer and texture they made is given back after the fence.
    AGI_EXPECT(device.waitIdle());
    for (int i = 0; i < 3; ++i) {
        AGI_EXPECT(device.beginFrame({0.0f, 0.0f, 0.0f, 1.0f}));
        AGI_EXPECT(device.endFrame());
    }
    AGI_EXPECT(device.waitIdle());
    const GraphicsMemoryStats memoryAfter = device.queryMemoryStats();
    // Buffers apart from the per-frame upload arena, which grows with the frames drawn.
    const auto ownBuffers = [](const GraphicsMemoryStats& s) { return s.liveBufferLogicalBytes - s.totalUploadCapacityBytes; };
    AGI_EXPECT(ownBuffers(memoryAfter) == ownBuffers(memoryBefore));
    AGI_EXPECT(memoryAfter.liveTextureCount == memoryBefore.liveTextureCount);
    AGI_EXPECT(memoryAfter.liveTextureLogicalBytes == memoryBefore.liveTextureLogicalBytes);
    AGI_EXPECT(device.pendingDeferredResourceCount() == 0u);
    const GraphicsDiagnostics diagnostics = device.diagnostics();
    if (diagnostics.debugLayer) {
        AGI_EXPECT(diagnostics.errors == 0u && diagnostics.discarded == 0u);
        for (const std::string& message : device.diagnosticMessages(false)) std::cerr << "D3D12: " << message << "\n";
    } else {
        std::cout << "batched model load: D3D12 Debug Layer unavailable, validation not run\n";
    }
    renderer.shutdown();
    device.shutdown();
}

// v0.6.7C-R1: convex hulls as archetype colliders. A hull of given points
// (the attic of a house), a cone, the hull of the model itself, whole and in
// eight parts; where the body is put under a rotation and a scale; the shape
// shared by objects of the same scale and gone with the manifest; what is refused.
void testSceneManifestHullColliders() {
    const std::filesystem::path assetsDir = findVillageAssetsDir();
    const usize shapesBefore = CollisionShapes::count();
    std::string err;
    {
        const char* text = R"SCENE(
archetype house polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf
archetype_hull house  -2 0 -1   2 0 -1   0 2 -1   -2 0 1   2 0 1   0 2 1
archetype tower polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf
archetype_cone tower  0.0 3.0 1.0 0.5 8
archetype_cone tower  3.0 4.0 0.5 0.0 4  0.0 0.0
archetype lump polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf
archetype_model_hull lump
archetype crate8 polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf
archetype_model_hull crate8 8
archetype lumps kenney/rock-large.glb
archetype_model_hull lumps 8
object a house static  10 0 0   90 0 0   1 1 1 stone
object b house static  20 0 0    0 0 0   1 1 1 stone
object c house static  30 0 0    0 0 0   2 2 2 stone
object d lump  static  40 0 0    0 0 0   1 1 1 stone
object t tower static  60 0 0    0 0 0   1 1 1 stone
)SCENE";
        SceneManifest m{};
        AGI_EXPECT(m.loadFromString(text, assetsDir, &err));
        const SceneArchetypeDesc* house = m.findArchetype("house");
        const SceneArchetypeDesc* tower = m.findArchetype("tower");
        AGI_EXPECT(house != nullptr && house->colliders.size() == 1u && house->colliders[0].type == ColliderType::Hull);
        AGI_EXPECT(house->colliders[0].points.size() == 6u && tower->colliders[0].points.size() == 16u && tower->colliders[1].points.size() == 5u);
        // A lump with dents has its eight parts (the rock has something in every octant); a model of a few vertices falls back to one hull.
        AGI_EXPECT(m.findArchetype("lump")->colliders.size() == 1u && m.findArchetype("crate8")->colliders.size() >= 1u);
        AGI_EXPECT(m.findArchetype("lumps")->colliders.size() >= 4u && m.findArchetype("lumps")->colliders.size() <= 8u);

        PhysicsWorld world{};
        std::vector<SceneBodyInfo> bodies;
        AGI_EXPECT(m.instantiatePhysicsOnly(world, &err, &bodies));
        AGI_EXPECT(world.bodyCount() == 3u + 1u + 2u);
        // The attic of a, turned a quarter about the vertical: its ridge runs
        // along X now, 2 m up. Rays from above find the ridge and the slopes.
        const auto top = [&](f32 x, f32 z) {
            const RaycastHit hit = world.raycast({x, 10.0f, z}, {0.0f, -1.0f, 0.0f}, 20.0f);
            return hit.hit ? hit.point.y : -1.0f;
        };
        AGI_EXPECT(near(top(10.0f, 0.0f), 2.0f, 0.01f) && near(top(10.9f, 0.0f), 2.0f, 0.01f)); // along the ridge
        AGI_EXPECT(near(top(10.0f, 1.0f), 1.0f, 0.01f) && near(top(10.0f, -1.0f), 1.0f, 0.01f)); // half way down either slope
        AGI_EXPECT(top(11.5f, 0.0f) < 0.0f);                                                     // past its end
        // b is not turned: the ridge runs along Z. c is twice the size.
        AGI_EXPECT(near(top(20.0f, 0.9f), 2.0f, 0.01f) && near(top(21.0f, 0.0f), 1.0f, 0.01f));
        AGI_EXPECT(near(top(30.0f, 0.0f), 4.0f, 0.02f) && near(top(32.0f, 0.0f), 2.0f, 0.02f));
        // The tower: a frustum to 3 m (1 m wide at the ground, 0.5 m at the top) and a spire to 4 m.
        AGI_EXPECT(near(top(60.0f, 0.0f), 4.0f, 0.02f) && near(top(60.0f, 0.45f), 3.1f, 0.02f) && top(60.0f, 1.05f) < 0.0f);
        // One shape for a and b, another for c: a shape per archetype collider and scale.
        const Collider ca = world.getBody(bodies[0].body)->collider;
        const Collider cb = world.getBody(bodies[1].body)->collider;
        const Collider cc = world.getBody(bodies[2].body)->collider;
        AGI_EXPECT(ca.type == ColliderType::Hull && CollisionShapes::hull(ca) != nullptr);
        AGI_EXPECT(CollisionShapes::hull(ca) == CollisionShapes::hull(cb) && CollisionShapes::hull(ca) != CollisionShapes::hull(cc));
        // The hull of the model is the model's box here (a crate), within its reduction.
        GltfModelData crate{};
        AGI_EXPECT(loadGltfModelData(assetsDir / "polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf", crate, &err));
        const RigidBody* lump = world.getBody(bodies[3].body);
        const AABB box        = lump->collider.computeWorldAABB(lump->position, lump->rotation);
        AGI_EXPECT(near(box.max.y, crate.modelBounds.max.y, 0.02f) && near(box.min.x - 40.0f, crate.modelBounds.min.x, 0.02f));
        // A copy shares the shapes; they live while either does.
        const usize made = CollisionShapes::count() - shapesBefore;
        AGI_EXPECT(made == 2u + 2u + 1u + m.findArchetype("crate8")->colliders.size() + m.findArchetype("lumps")->colliders.size()); // house at two scales, the tower's two, lump and crate, the rock's parts
        const SceneManifest copy = m;
        AGI_EXPECT(CollisionShapes::count() - shapesBefore == made);
    }
    AGI_EXPECT(CollisionShapes::count() == shapesBefore); // gone with the manifests

    // Refused when the scene is read: too few points, a flat hull, a cone of two slices, an archetype nobody declared.
    for (const char* bad : {"archetype x polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf\narchetype_hull x 0 0 0  1 0 0  0 1 0\n",
                            "archetype x polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf\narchetype_hull x 0 0 0  1 0 0  0 1 0  1 1 0\n",
                            "archetype x polyhaven/wooden_crate_01/wooden_crate_01_1k.gltf\narchetype_cone x 0 1 1 1 2\n",
                            "archetype_hull nobody 0 0 0  1 0 0  0 1 0  0 0 1\n"}) {
        SceneManifest m{};
        AGI_EXPECT(!m.loadFromString(bad, assetsDir, &err));
    }
    AGI_EXPECT(CollisionShapes::count() == shapesBefore);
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
    testBatchedModelLoadMatchesOneByOne();
    testSceneManifestDataDrivenSwap();
    testSceneManifestHullColliders();

    if (g_failures != 0) {
        std::cerr << g_failures << " asset/scene test failure(s)\n";
        return 1;
    }
    std::cout << "All asset and scene foundation tests passed.\n";
    return 0;
}
