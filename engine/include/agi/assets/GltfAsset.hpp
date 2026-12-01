#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/math/Vec4.hpp"
#include "agi/physics/Collider.hpp"
#include "agi/renderer/Material.hpp"
#include "agi/renderer/Mesh.hpp"
#include "agi/renderer/Texture2D.hpp"
#include "agi/scene/Entity.hpp"
#include "agi/scene/Scene.hpp"
#include "agi/scene/Transform.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace agi {

class GraphicsDevice;

// ============================================================================
// CPU-side glTF 2.0 / GLB representation (testable without a GPU device)
// ============================================================================

struct GltfImageData {
    std::string      name;
    std::string      sourcePath; // Canonical path when loaded from an external image file
                                 // (with GltfImageLoading::EmbeddedOnly or None: no pixels, only this path)
    u32              width{0};
    u32              height{0};
    std::vector<u32> rgbaPixels; // Packed 0xAABBGGRR (matches Texture2D::createRGBA8)
};

struct GltfMaterialData {
    std::string name;
    math::Vec4  baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    i32         baseColorImageIndex{-1}; // Index into GltfModelData::images (-1 = none)
    math::Vec2  uvScale{1.0f, 1.0f};
    f32         metallicFactor{0.0f};
    f32         roughnessFactor{0.65f};
    f32         specularStrength{0.20f};
    f32         shininess{24.0f};
    bool        alphaMask{false};   // alphaMode MASK or BLEND: drawn as a cut-out
    bool        doubleSided{false};
};

struct GltfPrimitiveData {
    MeshData mesh{};
    AABB     localBounds{};
    i32      materialIndex{-1}; // Index into GltfModelData::materials (-1 = default)
};

struct GltfMeshGroupData {
    std::string      name;
    std::vector<u32> primitiveIndices; // Indices into GltfModelData::primitives
};

struct GltfNodeData {
    std::string      name;
    i32              parentIndex{-1};
    std::vector<u32> children;
    Transform        localTransform{};
    math::Mat4       worldMatrix{math::Mat4::identity()};
    Transform        worldTransform{};
    i32              meshGroupIndex{-1}; // Index into GltfModelData::meshGroups (-1 = none)
};

struct GltfModelData {
    std::vector<GltfImageData>     images;
    std::vector<GltfMaterialData>  materials;
    std::vector<GltfPrimitiveData> primitives;
    std::vector<GltfMeshGroupData> meshGroups;
    std::vector<GltfNodeData>      nodes;
    AABB                           modelBounds{};
    u32                            totalVertices{0};
    u32                            totalTriangles{0};
};

// Decomposes an affine T * R * S row-major matrix into a Transform.
[[nodiscard]] Transform decomposeMatrixToTransform(const math::Mat4& matrix) noexcept;

// Transforms a local AABB by an affine 4x4 matrix.
[[nodiscard]] AABB transformAabb(const AABB& localBox, const math::Mat4& matrix) noexcept;

// Decodes an external PNG/JPEG/TGA/BMP image into RGBA8 (0xAABBGGRR) pixels.
[[nodiscard]] bool loadRgbaImageFile(
    const std::filesystem::path& path,
    u32& outWidth,
    u32& outHeight,
    std::vector<u32>& outPixels,
    std::string* outError = nullptr
);

// Which images a model load decodes. Many models share one image file (every fir of
// the valley names the same three bark and needle textures): a loader that decodes
// the file again for each model decodes it hundreds of times. Image files are
// decoded once by AssetCache (by path) when the model does not decode them itself.
enum class GltfImageLoading : u8 {
    All = 0,      // embedded images and external image files
    EmbeddedOnly, // images inside the .glb or a data URI; external files keep only sourcePath
    None,         // no pixels at all (geometry, materials and image paths only)
};

struct GltfLoadOptions {
    GltfImageLoading images{GltfImageLoading::All};
};

// Parses a .gltf or .glb file into CPU-side GltfModelData (positions, normals,
// UVs, vertex colors, indices, node hierarchy, transforms, materials, textures).
[[nodiscard]] bool loadGltfModelData(
    const std::filesystem::path& path,
    GltfModelData& outData,
    std::string* outError = nullptr,
    const GltfLoadOptions& options = {}
);

// Writes a self-contained binary glTF 2.0 (.glb) file from GltfModelData,
// embedding buffers and uncompressed PNG textures. Used by tests and by the
// offline village asset builder.
[[nodiscard]] bool writeGlbFile(
    const std::filesystem::path& path,
    const GltfModelData& data,
    std::string* outError = nullptr
);

// ============================================================================
// GPU-uploaded ModelAsset and shared AssetCache
// ============================================================================

struct ModelPart {
    std::string           name;
    math::Mat4            localMatrix{math::Mat4::identity()};
    Transform             localTransform{};
    std::shared_ptr<Mesh> mesh{nullptr};
    Material              material{};
    AABB                  localBounds{};
    AABB                  modelBounds{};
};

struct ModelAsset {
    std::string                          sourcePath;
    std::shared_ptr<const GltfModelData> cpuData{nullptr};
    std::vector<ModelPart>               parts;
    AABB                                 bounds{};
    u32                                  totalVertices{0};
    u32                                  totalTriangles{0};
};

struct AssetCacheStats {
    u32 cpuModelsLoaded{0};
    u32 cpuModelCacheHits{0};
    u32 gpuModelsLoaded{0};
    u32 gpuModelCacheHits{0};
    u32 uniqueMeshesUploaded{0};
    u32 uniqueTexturesUploaded{0};
    u32 textureCacheHits{0};
    u32 instancesSpawned{0};
    u32 entitiesCreated{0};
};

// Central cache of loaded glTF/GLB models, meshes, and textures.
// Guarantees that multiple instances of the same model share the same GPU
// Mesh and Texture2D resources without duplicating geometry or SRV descriptors.
class AssetCache {
public:
    AssetCache() = default;

    void clear() noexcept;

    // Geometry, materials and the images inside the file. An external image file is
    // only named (GltfImageData::sourcePath): loadModel decodes it once for every model.
    [[nodiscard]] std::shared_ptr<const GltfModelData> loadCpuModel(
        const std::filesystem::path& path,
        std::string* outError = nullptr
    );

    // Loads the CPU side of every model not cached yet and decodes every image file they
    // name that has no texture yet, on worker threads (decoding is the bulk of a cold
    // load). Nothing touches the GPU: loadModel then only uploads. A model that fails
    // here is left out and fails again, with its error, in loadModel.
    void preloadCpuModels(std::span<const std::filesystem::path> paths);

    // Called on the calling thread, about every 10 ms, while worker threads of
    // preloadCpuModels decode (the caller then only waits): a program keeps its window
    // answering Windows there. Empty (the default): the calling thread decodes too.
    void setBackgroundWait(std::function<void()> wait) { m_backgroundWait = std::move(wait); }

    [[nodiscard]] std::shared_ptr<Texture2D> loadTexture(
        GraphicsDevice& device,
        const std::filesystem::path& path,
        std::string* outError = nullptr
    );

    [[nodiscard]] std::shared_ptr<const ModelAsset> loadModel(
        GraphicsDevice& device,
        const std::filesystem::path& path,
        std::string* outError = nullptr
    );

    // loadModel for many paths at once (a scene's archetypes): the CPU side and image files
    // of the models not cached yet are prepared on worker threads (preloadCpuModels), their
    // meshes are uploaded together (Mesh::uploadBatch). outModels gets the model of each path,
    // in order. Statistics count as if loadModel were called for each path in turn.
    [[nodiscard]] bool loadModels(
        GraphicsDevice& device,
        std::span<const std::filesystem::path> paths,
        std::vector<std::shared_ptr<const ModelAsset>>* outModels,
        std::string* outError = nullptr
    );

    // Instantiates every drawable part of `model` into `scene` under
    // `instanceTransform`, reusing the shared Mesh and Texture2D pointers.
    void instantiate(
        Scene& scene,
        const ModelAsset& model,
        const Transform& instanceTransform,
        std::string_view baseName,
        bool castsShadow = true,
        std::vector<EntityHandle>* outEntities = nullptr,
        const math::Vec4& tintColor = {1.0f, 1.0f, 1.0f, 1.0f},
        const math::Vec2& uvScaleMul = {1.0f, 1.0f}
    );

    [[nodiscard]] const AssetCacheStats& stats() const noexcept { return m_stats; }

private:
    [[nodiscard]] static std::string normalizeKey(const std::filesystem::path& path);

    std::unordered_map<std::string, std::shared_ptr<const GltfModelData>> m_cpuModels;
    std::unordered_map<std::string, std::shared_ptr<const ModelAsset>>    m_gpuModels;
    std::unordered_map<std::string, std::shared_ptr<Texture2D>>           m_textures;
    struct DecodedImage {
        u32              width{0};
        u32              height{0};
        std::vector<u32> pixels;
        std::string      error; // empty when decoded
    };
    // Image files decoded by preloadCpuModels and not uploaded yet (loadTexture takes them).
    std::unordered_map<std::string, DecodedImage>                         m_decodedImages;
    AssetCacheStats                                                       m_stats{};
    std::function<void()>                                                 m_backgroundWait;
};

} // namespace agi
