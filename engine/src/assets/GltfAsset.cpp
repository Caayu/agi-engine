#include "agi/assets/GltfAsset.hpp"
#include "agi/core/Log.hpp"
#include "agi/core/StartupTrace.hpp"
#include "agi/math/Math.hpp"
#include "agi/renderer/GraphicsDevice.hpp"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#endif

#define CGLTF_IMPLEMENTATION
#include "../../third_party/cgltf.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_PSD
#define STBI_NO_GIF
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_HDR
#include "../../third_party/stb_image.h"

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <format>
#include <functional>
#include <thread>

namespace agi {

namespace {

void setError(std::string* outError, std::string msg) {
    AGI_LOG_ERROR("{}", msg);
    if (outError != nullptr) {
        *outError = std::move(msg);
    }
}

[[nodiscard]] math::Mat4 cgltfMatrixToAgiMat4(const cgltf_float (&cm)[16]) noexcept {
    // cgltf uses column-major storage: column c, row r is cm[c * 4 + r].
    // AGI Mat4 uses row-major storage with column vectors: m[r][c].
    math::Mat4 res{};
    for (usize r = 0; r < 4; ++r) {
        for (usize c = 0; c < 4; ++c) {
            res.m[r][c] = cm[c * 4 + r];
        }
    }
    return res;
}

[[nodiscard]] math::Quat rotationMatrixToQuat(
    const math::Vec3& r0,
    const math::Vec3& r1,
    const math::Vec3& r2) noexcept {
    // Columns r0, r1, r2 -> row-major R[row][col]
    const f32 m00 = r0.x, m01 = r1.x, m02 = r2.x;
    const f32 m10 = r0.y, m11 = r1.y, m12 = r2.y;
    const f32 m20 = r0.z, m21 = r1.z, m22 = r2.z;

    const f32 trace = m00 + m11 + m22;
    math::Quat q{};
    if (trace > 0.0f) {
        const f32 s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const f32 s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        const f32 s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        const f32 s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    return q.normalized();
}

// cgltf reads the .gltf/.glb and its buffers through this: the time on disk is counted apart.
cgltf_result timedFileRead(const cgltf_memory_options* memoryOptions, const cgltf_file_options* fileOptions,
                           const char* path, cgltf_size* size, void** data) {
    StartupScope scope{StartupPhase::FileRead};
    const cgltf_result result = cgltf_default_file_read(memoryOptions, fileOptions, path, size, data);
    if (result == cgltf_result_success && size != nullptr) {
        scope.setBytes(*size);
    }
    return result;
}

[[nodiscard]] bool decodeRgbaFromMemory(
    const u8* bytes,
    usize byteCount,
    u32& outWidth,
    u32& outHeight,
    std::vector<u32>& outPixels) {
    if (bytes == nullptr || byteCount == 0 || byteCount > static_cast<usize>(INT32_MAX)) {
        return false;
    }
    StartupScope decodeScope{StartupPhase::ImageDecode};
    int w = 0;
    int h = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load_from_memory(bytes, static_cast<int>(byteCount), &w, &h, &channels, 4);
    if (decoded == nullptr || w <= 0 || h <= 0) {
        if (decoded != nullptr) {
            stbi_image_free(decoded);
        }
        return false;
    }
    outWidth  = static_cast<u32>(w);
    outHeight = static_cast<u32>(h);
    const usize pixelCount = static_cast<usize>(outWidth) * outHeight;
    outPixels.resize(pixelCount);
    std::memcpy(outPixels.data(), decoded, pixelCount * sizeof(u32));
    stbi_image_free(decoded);
    return true;
}

[[nodiscard]] bool decodeDataUriBytes(std::string_view uri, std::vector<u8>& outBytes) {
    const usize commaPos = uri.find(',');
    if (commaPos == std::string_view::npos) {
        return false;
    }
    const std::string_view header = uri.substr(0, commaPos);
    if (header.find(";base64") == std::string_view::npos) {
        return false;
    }
    const std::string_view b64 = uri.substr(commaPos + 1);
    usize padding = 0;
    if (!b64.empty() && b64.back() == '=') {
        ++padding;
        if (b64.size() > 1 && b64[b64.size() - 2] == '=') {
            ++padding;
        }
    }
    const usize decodedSize = (b64.size() / 4u) * 3u - padding;
    if (decodedSize == 0) {
        return false;
    }
    cgltf_options opts{};
    void* rawPtr = nullptr;
    if (cgltf_load_buffer_base64(&opts, decodedSize, b64.data(), &rawPtr) != cgltf_result_success || rawPtr == nullptr) {
        return false;
    }
    outBytes.resize(decodedSize);
    std::memcpy(outBytes.data(), rawPtr, decodedSize);
    std::free(rawPtr);
    return true;
}

void computeSmoothNormals(MeshData& mesh) {
    for (Vertex& v : mesh.vertices) {
        v.normal = math::Vec3::zero();
    }
    for (usize i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const u32 i0 = mesh.indices[i];
        const u32 i1 = mesh.indices[i + 1];
        const u32 i2 = mesh.indices[i + 2];
        const math::Vec3& p0 = mesh.vertices[i0].position;
        const math::Vec3& p1 = mesh.vertices[i1].position;
        const math::Vec3& p2 = mesh.vertices[i2].position;
        const math::Vec3 faceNormal = math::Vec3::cross(p1 - p0, p2 - p0);
        mesh.vertices[i0].normal += faceNormal;
        mesh.vertices[i1].normal += faceNormal;
        mesh.vertices[i2].normal += faceNormal;
    }
    for (Vertex& v : mesh.vertices) {
        if (v.normal.lengthSquared() > 1.0e-12f) {
            v.normal = v.normal.normalized();
        } else {
            v.normal = math::Vec3::up();
        }
    }
}

[[nodiscard]] AABB computeVertexBounds(std::span<const Vertex> vertices) noexcept {
    if (vertices.empty()) {
        return {};
    }
    AABB box{vertices[0].position, vertices[0].position};
    for (const Vertex& v : vertices) {
        box.min.x = std::min(box.min.x, v.position.x);
        box.min.y = std::min(box.min.y, v.position.y);
        box.min.z = std::min(box.min.z, v.position.z);
        box.max.x = std::max(box.max.x, v.position.x);
        box.max.y = std::max(box.max.y, v.position.y);
        box.max.z = std::max(box.max.z, v.position.z);
    }
    return box;
}

[[nodiscard]] AABB mergeAabb(const AABB& a, const AABB& b) noexcept {
    return {
        {std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)},
        {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)}
    };
}

// Minimal uncompressed PNG encoder so writeGlbFile can embed valid PNG images
// without any extra library dependency.
[[nodiscard]] u32 crc32Update(u32 crc, const u8* data, usize len) noexcept {
    u32 c = ~crc;
    for (usize i = 0; i < len; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
        }
    }
    return ~c;
}

void appendBe32(std::vector<u8>& buf, u32 val) {
    buf.push_back(static_cast<u8>((val >> 24u) & 0xFFu));
    buf.push_back(static_cast<u8>((val >> 16u) & 0xFFu));
    buf.push_back(static_cast<u8>((val >> 8u) & 0xFFu));
    buf.push_back(static_cast<u8>(val & 0xFFu));
}

void appendPngChunk(std::vector<u8>& png, const char (&type)[5], const u8* payload, usize len) {
    appendBe32(png, static_cast<u32>(len));
    const usize typeOffset = png.size();
    png.insert(png.end(), reinterpret_cast<const u8*>(type), reinterpret_cast<const u8*>(type) + 4);
    if (len > 0 && payload != nullptr) {
        png.insert(png.end(), payload, payload + len);
    }
    const u32 crc = crc32Update(0u, png.data() + typeOffset, 4u + len);
    appendBe32(png, crc);
}

[[nodiscard]] std::vector<u8> encodeUncompressedPngRGBA8(u32 width, u32 height, const u32* rgbaPixels) {
    std::vector<u8> png;
    constexpr u8 kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    png.insert(png.end(), std::begin(kSignature), std::end(kSignature));

    u8 ihdr[13]{};
    ihdr[0] = static_cast<u8>((width >> 24u) & 0xFFu);
    ihdr[1] = static_cast<u8>((width >> 16u) & 0xFFu);
    ihdr[2] = static_cast<u8>((width >> 8u) & 0xFFu);
    ihdr[3] = static_cast<u8>(width & 0xFFu);
    ihdr[4] = static_cast<u8>((height >> 24u) & 0xFFu);
    ihdr[5] = static_cast<u8>((height >> 16u) & 0xFFu);
    ihdr[6] = static_cast<u8>((height >> 8u) & 0xFFu);
    ihdr[7] = static_cast<u8>(height & 0xFFu);
    ihdr[8] = 8; // bit depth 8
    ihdr[9] = 6; // color type RGBA
    appendPngChunk(png, "IHDR", ihdr, sizeof(ihdr));

    // Raw scanlines with filter byte 0 per row
    const usize rowBytes = 1u + static_cast<usize>(width) * 4u;
    std::vector<u8> raw(rowBytes * height);
    for (u32 y = 0; y < height; ++y) {
        u8* dstRow = raw.data() + static_cast<usize>(y) * rowBytes;
        dstRow[0] = 0u;
        std::memcpy(dstRow + 1, rgbaPixels + static_cast<usize>(y) * width, static_cast<usize>(width) * 4u);
    }

    // Wrap in zlib stream with uncompressed deflate blocks (max 65535 bytes each)
    std::vector<u8> zlibStream;
    zlibStream.push_back(0x78u);
    zlibStream.push_back(0x01u);

    u32 s1 = 1u;
    u32 s2 = 0u;
    for (u8 b : raw) {
        s1 = (s1 + b) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }

    usize offset = 0;
    while (offset < raw.size()) {
        const usize chunk = std::min<usize>(raw.size() - offset, 65535u);
        const bool isFinal = (offset + chunk == raw.size());
        zlibStream.push_back(isFinal ? 0x01u : 0x00u);
        const auto len16 = static_cast<u16>(chunk);
        const auto nlen16 = static_cast<u16>(~len16);
        zlibStream.push_back(static_cast<u8>(len16 & 0xFFu));
        zlibStream.push_back(static_cast<u8>((len16 >> 8u) & 0xFFu));
        zlibStream.push_back(static_cast<u8>(nlen16 & 0xFFu));
        zlibStream.push_back(static_cast<u8>((nlen16 >> 8u) & 0xFFu));
        zlibStream.insert(zlibStream.end(), raw.data() + offset, raw.data() + offset + chunk);
        offset += chunk;
    }
    const u32 adler = (s2 << 16u) | s1;
    appendBe32(zlibStream, adler);

    appendPngChunk(png, "IDAT", zlibStream.data(), zlibStream.size());
    appendPngChunk(png, "IEND", nullptr, 0);
    return png;
}

} // namespace

Transform decomposeMatrixToTransform(const math::Mat4& matrix) noexcept {
    Transform result{};
    result.position = {matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]};

    math::Vec3 c0{matrix.m[0][0], matrix.m[1][0], matrix.m[2][0]};
    math::Vec3 c1{matrix.m[0][1], matrix.m[1][1], matrix.m[2][1]};
    math::Vec3 c2{matrix.m[0][2], matrix.m[1][2], matrix.m[2][2]};

    f32 sx = c0.length();
    const f32 sy = c1.length();
    const f32 sz = c2.length();

    if (sx <= 1.0e-6f || sy <= 1.0e-6f || sz <= 1.0e-6f) {
        result.scale    = {sx, sy, sz};
        result.rotation = math::Quat::identity();
        return result;
    }

    math::Vec3 r0 = c0 / sx;
    math::Vec3 r1 = c1 / sy;
    math::Vec3 r2 = c2 / sz;

    if (math::Vec3::dot(math::Vec3::cross(r0, r1), r2) < 0.0f) {
        sx = -sx;
        r0 = r0 * -1.0f;
    }

    r0 = r0.normalized();
    r1 = (r1 - r0 * math::Vec3::dot(r0, r1)).normalized();
    r2 = math::Vec3::cross(r0, r1);

    result.scale    = {sx, sy, sz};
    result.rotation = rotationMatrixToQuat(r0, r1, r2);
    return result;
}

AABB transformAabb(const AABB& localBox, const math::Mat4& matrix) noexcept {
    const math::Vec3 corners[8] = {
        {localBox.min.x, localBox.min.y, localBox.min.z},
        {localBox.max.x, localBox.min.y, localBox.min.z},
        {localBox.min.x, localBox.max.y, localBox.min.z},
        {localBox.max.x, localBox.max.y, localBox.min.z},
        {localBox.min.x, localBox.min.y, localBox.max.z},
        {localBox.max.x, localBox.min.y, localBox.max.z},
        {localBox.min.x, localBox.max.y, localBox.max.z},
        {localBox.max.x, localBox.max.y, localBox.max.z},
    };
    const math::Vec3 p0 = matrix.transformPoint(corners[0]);
    AABB result{p0, p0};
    for (usize i = 1; i < 8; ++i) {
        const math::Vec3 p = matrix.transformPoint(corners[i]);
        result.min.x = std::min(result.min.x, p.x);
        result.min.y = std::min(result.min.y, p.y);
        result.min.z = std::min(result.min.z, p.z);
        result.max.x = std::max(result.max.x, p.x);
        result.max.y = std::max(result.max.y, p.y);
        result.max.z = std::max(result.max.z, p.z);
    }
    return result;
}

bool loadRgbaImageFile(
    const std::filesystem::path& path,
    u32& outWidth,
    u32& outHeight,
    std::vector<u32>& outPixels,
    std::string* outError) {
    std::FILE* file = nullptr;
    const std::string pathStr = path.string();
    if (fopen_s(&file, pathStr.c_str(), "rb") != 0 || file == nullptr) {
        setError(outError, std::format("Failed to open image file '{}'.", pathStr));
        return false;
    }
    std::fseek(file, 0, SEEK_END);
    const long fileSize = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (fileSize <= 0) {
        std::fclose(file);
        setError(outError, std::format("Image file '{}' is empty.", pathStr));
        return false;
    }
    std::vector<u8> bytes(static_cast<usize>(fileSize));
    usize readCount = 0;
    {
        StartupScope readScope{StartupPhase::FileRead};
        readScope.setBytes(bytes.size());
        readCount = std::fread(bytes.data(), 1, bytes.size(), file);
    }
    std::fclose(file);
    if (readCount != bytes.size()) {
        setError(outError, std::format("Failed to read image file '{}'.", pathStr));
        return false;
    }
    if (!decodeRgbaFromMemory(bytes.data(), bytes.size(), outWidth, outHeight, outPixels)) {
        setError(outError, std::format("Failed to decode RGBA8 image '{}'.", pathStr));
        return false;
    }
    return true;
}

bool loadGltfModelData(
    const std::filesystem::path& path,
    GltfModelData& outData,
    std::string* outError,
    const GltfLoadOptions& loadOptions) {
    StartupScope loadScope{StartupPhase::ModelLoad};
    outData = GltfModelData{};
    const std::string pathStr = path.string();

    cgltf_options options{};
    options.file.read = &timedFileRead;
    cgltf_data* data = nullptr;
    cgltf_result res = cgltf_parse_file(&options, pathStr.c_str(), &data);
    if (res != cgltf_result_success || data == nullptr) {
        setError(outError, std::format("cgltf_parse_file failed for '{}' (code {}).", pathStr, static_cast<int>(res)));
        return false;
    }

    struct CgltfGuard {
        cgltf_data* ptr{nullptr};
        ~CgltfGuard() {
            if (ptr != nullptr) {
                cgltf_free(ptr);
            }
        }
    } guard{data};

    res = cgltf_load_buffers(&options, data, pathStr.c_str());
    if (res != cgltf_result_success) {
        setError(outError, std::format("cgltf_load_buffers failed for '{}' (code {}).", pathStr, static_cast<int>(res)));
        return false;
    }

    const std::filesystem::path baseDir = path.parent_path();

    // Determine which images are actually referenced as baseColor textures so
    // we do not decode or upload unused normal/roughness/metallic maps.
    std::vector<u8> imageUsedAsAlbedo(data->images_count, 0u);
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& srcMat = data->materials[i];
        if (srcMat.has_pbr_metallic_roughness &&
            srcMat.pbr_metallic_roughness.base_color_texture.texture != nullptr &&
            srcMat.pbr_metallic_roughness.base_color_texture.texture->image != nullptr) {
            const cgltf_size imgIdx = cgltf_image_index(data, srcMat.pbr_metallic_roughness.base_color_texture.texture->image);
            if (imgIdx < data->images_count) {
                imageUsedAsAlbedo[imgIdx] = 1u;
            }
        }
    }
    // If a file has images without explicit PBR material links, decode all of them.
    bool anyAlbedoReferenced = false;
    for (u8 flag : imageUsedAsAlbedo) {
        anyAlbedoReferenced = anyAlbedoReferenced || (flag != 0u);
    }

    // 1. Decode images (buffer_view, data URI, or external file)
    outData.images.resize(data->images_count);
    for (cgltf_size i = 0; i < data->images_count; ++i) {
        const cgltf_image& srcImg = data->images[i];
        GltfImageData& dstImg     = outData.images[i];
        dstImg.name               = srcImg.name ? srcImg.name : std::format("image_{}", i);
        if (anyAlbedoReferenced && imageUsedAsAlbedo[i] == 0u) {
            continue;
        }
        const bool decodeEmbedded = loadOptions.images != GltfImageLoading::None;
        const bool decodeExternal = loadOptions.images == GltfImageLoading::All;

        if (srcImg.buffer_view != nullptr && srcImg.buffer_view->buffer != nullptr &&
            srcImg.buffer_view->buffer->data != nullptr) {
            const auto* bufBase = static_cast<const u8*>(srcImg.buffer_view->buffer->data);
            const u8* imgBytes  = bufBase + srcImg.buffer_view->offset;
            const usize imgSize = srcImg.buffer_view->size;
            if (decodeEmbedded && !decodeRgbaFromMemory(imgBytes, imgSize, dstImg.width, dstImg.height, dstImg.rgbaPixels)) {
                AGI_LOG_WARN("glTF '{}': failed to decode embedded image '{}'; using fallback.", pathStr, dstImg.name);
            }
        } else if (srcImg.uri != nullptr) {
            const std::string_view uriView{srcImg.uri};
            if (uriView.starts_with("data:")) {
                std::vector<u8> rawBytes;
                if (decodeEmbedded && !decodeDataUriBytes(uriView, rawBytes) ||
                    !decodeRgbaFromMemory(rawBytes.data(), rawBytes.size(), dstImg.width, dstImg.height, dstImg.rgbaPixels)) {
                    AGI_LOG_WARN("glTF '{}': failed to decode data-URI image '{}'.", pathStr, dstImg.name);
                }
            } else {
                std::string uriCopy{uriView};
                cgltf_decode_uri(uriCopy.data());
                const std::string decodedUri{uriCopy.c_str()};
                const std::filesystem::path imgPath = baseDir / decodedUri;
                std::error_code ec;
                const std::filesystem::path canonicalPath = std::filesystem::weakly_canonical(imgPath, ec);
                dstImg.sourcePath = ec ? imgPath.string() : canonicalPath.string();
                std::string imgErr;
                if (decodeExternal && !loadRgbaImageFile(imgPath, dstImg.width, dstImg.height, dstImg.rgbaPixels, &imgErr)) {
                    AGI_LOG_WARN("glTF '{}': {}", pathStr, imgErr);
                }
            }
        }
    }

    // 2. Materials
    outData.materials.resize(data->materials_count);
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& srcMat = data->materials[i];
        GltfMaterialData& dstMat     = outData.materials[i];
        dstMat.name                  = srcMat.name ? srcMat.name : std::format("material_{}", i);
        dstMat.alphaMask             = srcMat.alpha_mode != cgltf_alpha_mode_opaque;
        dstMat.doubleSided           = srcMat.double_sided != 0;

        if (srcMat.has_pbr_metallic_roughness) {
            const cgltf_pbr_metallic_roughness& pbr = srcMat.pbr_metallic_roughness;
            dstMat.baseColor = {
                pbr.base_color_factor[0],
                pbr.base_color_factor[1],
                pbr.base_color_factor[2],
                pbr.base_color_factor[3]
            };
            dstMat.metallicFactor  = pbr.metallic_factor;
            dstMat.roughnessFactor = math::clamp(pbr.roughness_factor, 0.04f, 1.0f);

            const f32 smoothness    = 1.0f - dstMat.roughnessFactor;
            dstMat.specularStrength = math::clamp(smoothness * 0.45f + dstMat.metallicFactor * 0.25f, 0.04f, 0.85f);
            dstMat.shininess        = math::clamp(4.0f + smoothness * smoothness * 92.0f, 4.0f, 128.0f);

            if (pbr.base_color_texture.texture != nullptr &&
                pbr.base_color_texture.texture->image != nullptr) {
                const cgltf_size imgIdx = cgltf_image_index(data, pbr.base_color_texture.texture->image);
                if (imgIdx < outData.images.size()) {
                    dstMat.baseColorImageIndex = static_cast<i32>(imgIdx);
                }
            }
            if (pbr.base_color_texture.has_transform) {
                dstMat.uvScale = {
                    pbr.base_color_texture.transform.scale[0],
                    pbr.base_color_texture.transform.scale[1]
                };
            }
        }
    }

    // 3. Meshes & Primitives
    outData.meshGroups.resize(data->meshes_count);
    for (cgltf_size m = 0; m < data->meshes_count; ++m) {
        const cgltf_mesh& srcMesh = data->meshes[m];
        GltfMeshGroupData& group  = outData.meshGroups[m];
        group.name                = srcMesh.name ? srcMesh.name : std::format("mesh_{}", m);

        for (cgltf_size p = 0; p < srcMesh.primitives_count; ++p) {
            const cgltf_primitive& prim = srcMesh.primitives[p];
            if (prim.type != cgltf_primitive_type_triangles) {
                continue;
            }

            const cgltf_accessor* posAcc  = nullptr;
            const cgltf_accessor* normAcc = nullptr;
            const cgltf_accessor* uvAcc   = nullptr;
            const cgltf_accessor* colAcc  = nullptr;

            for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                const cgltf_attribute& attr = prim.attributes[a];
                if (attr.type == cgltf_attribute_type_position && attr.index == 0) {
                    posAcc = attr.data;
                } else if (attr.type == cgltf_attribute_type_normal && attr.index == 0) {
                    normAcc = attr.data;
                } else if (attr.type == cgltf_attribute_type_texcoord && attr.index == 0) {
                    uvAcc = attr.data;
                } else if (attr.type == cgltf_attribute_type_color && attr.index == 0) {
                    colAcc = attr.data;
                }
            }

            if (posAcc == nullptr || posAcc->count < 3) {
                continue;
            }

            GltfPrimitiveData dstPrim{};
            if (prim.material != nullptr) {
                const cgltf_size matIdx = cgltf_material_index(data, prim.material);
                if (matIdx < outData.materials.size()) {
                    dstPrim.materialIndex = static_cast<i32>(matIdx);
                }
            }

            const cgltf_size vertCount = posAcc->count;
            dstPrim.mesh.vertices.resize(vertCount);

            for (cgltf_size v = 0; v < vertCount; ++v) {
                Vertex& vert = dstPrim.mesh.vertices[v];
                cgltf_float pos[3]{0.0f, 0.0f, 0.0f};
                cgltf_accessor_read_float(posAcc, v, pos, 3);
                vert.position = {pos[0], pos[1], pos[2]};

                if (normAcc != nullptr && v < normAcc->count) {
                    cgltf_float nrm[3]{0.0f, 1.0f, 0.0f};
                    cgltf_accessor_read_float(normAcc, v, nrm, 3);
                    const math::Vec3 n{nrm[0], nrm[1], nrm[2]};
                    vert.normal = (n.lengthSquared() > 1.0e-12f) ? n.normalized() : math::Vec3::up();
                }

                if (uvAcc != nullptr && v < uvAcc->count) {
                    cgltf_float uv[2]{0.0f, 0.0f};
                    cgltf_accessor_read_float(uvAcc, v, uv, 2);
                    vert.uv = {uv[0], uv[1]};
                }

                if (colAcc != nullptr && v < colAcc->count) {
                    cgltf_float col[4]{1.0f, 1.0f, 1.0f, 1.0f};
                    const cgltf_size numComp = (colAcc->type == cgltf_type_vec3) ? 3u : 4u;
                    cgltf_accessor_read_float(colAcc, v, col, numComp);
                    vert.color = {col[0], col[1], col[2], numComp == 4u ? col[3] : 1.0f};
                }
            }

            if (prim.indices != nullptr) {
                const cgltf_size idxCount = prim.indices->count;
                if (idxCount < 3) {
                    continue;
                }
                const cgltf_size triIdxCount = (idxCount / 3u) * 3u;
                dstPrim.mesh.indices.resize(triIdxCount);
                bool validIndices = true;
                for (cgltf_size idx = 0; idx < triIdxCount; ++idx) {
                    const cgltf_size val = cgltf_accessor_read_index(prim.indices, idx);
                    if (val >= vertCount) {
                        validIndices = false;
                        break;
                    }
                    dstPrim.mesh.indices[idx] = static_cast<u32>(val);
                }
                if (!validIndices) {
                    setError(outError, std::format("glTF '{}': out-of-bounds vertex index in mesh '{}'.", pathStr, group.name));
                    return false;
                }
            } else {
                const cgltf_size triIdxCount = (vertCount / 3u) * 3u;
                if (triIdxCount < 3) {
                    continue;
                }
                dstPrim.mesh.indices.resize(triIdxCount);
                for (cgltf_size idx = 0; idx < triIdxCount; ++idx) {
                    dstPrim.mesh.indices[idx] = static_cast<u32>(idx);
                }
            }

            if (normAcc == nullptr) {
                computeSmoothNormals(dstPrim.mesh);
            }

            dstPrim.localBounds = computeVertexBounds(dstPrim.mesh.vertices);
            const auto primIdx  = static_cast<u32>(outData.primitives.size());
            outData.primitives.push_back(std::move(dstPrim));
            group.primitiveIndices.push_back(primIdx);
        }
    }

    if (outData.primitives.empty()) {
        setError(outError, std::format("glTF '{}' contains no triangle primitives.", pathStr));
        return false;
    }

    // 4. Nodes & hierarchy
    if (data->nodes_count > 0) {
        outData.nodes.resize(data->nodes_count);
        for (cgltf_size n = 0; n < data->nodes_count; ++n) {
            const cgltf_node& srcNode = data->nodes[n];
            GltfNodeData& dstNode     = outData.nodes[n];
            dstNode.name              = srcNode.name ? srcNode.name : std::format("node_{}", n);

            if (srcNode.parent != nullptr) {
                dstNode.parentIndex = static_cast<i32>(cgltf_node_index(data, srcNode.parent));
            }
            dstNode.children.reserve(srcNode.children_count);
            for (cgltf_size c = 0; c < srcNode.children_count; ++c) {
                dstNode.children.push_back(static_cast<u32>(cgltf_node_index(data, srcNode.children[c])));
            }

            if (srcNode.has_matrix) {
                dstNode.localTransform = decomposeMatrixToTransform(cgltfMatrixToAgiMat4(srcNode.matrix));
            } else {
                if (srcNode.has_translation) {
                    dstNode.localTransform.position = {srcNode.translation[0], srcNode.translation[1], srcNode.translation[2]};
                }
                if (srcNode.has_rotation) {
                    dstNode.localTransform.rotation = math::Quat{
                        srcNode.rotation[0], srcNode.rotation[1], srcNode.rotation[2], srcNode.rotation[3]
                    }.normalized();
                }
                if (srcNode.has_scale) {
                    dstNode.localTransform.scale = {srcNode.scale[0], srcNode.scale[1], srcNode.scale[2]};
                }
            }

            cgltf_float worldCm[16]{};
            cgltf_node_transform_world(&srcNode, worldCm);
            dstNode.worldMatrix = cgltfMatrixToAgiMat4(worldCm);
            if (srcNode.parent == nullptr && !srcNode.has_matrix) {
                dstNode.worldTransform = dstNode.localTransform;
            } else {
                dstNode.worldTransform = decomposeMatrixToTransform(dstNode.worldMatrix);
            }

            if (srcNode.mesh != nullptr) {
                const cgltf_size meshIdx = cgltf_mesh_index(data, srcNode.mesh);
                if (meshIdx < outData.meshGroups.size()) {
                    dstNode.meshGroupIndex = static_cast<i32>(meshIdx);
                }
            }
        }
    } else {
        // Fallback: synthesize one root node per meshGroup if file had meshes but 0 nodes
        outData.nodes.resize(outData.meshGroups.size());
        for (usize m = 0; m < outData.meshGroups.size(); ++m) {
            outData.nodes[m].name           = outData.meshGroups[m].name;
            outData.nodes[m].meshGroupIndex = static_cast<i32>(m);
        }
    }

    // 5. Compute overall model bounds & vertex/triangle counts across active mesh nodes
    bool hasBounds = false;
    usize meshNodeCount = 0;
    for (const GltfNodeData& node : outData.nodes) {
        if (node.meshGroupIndex < 0 || static_cast<usize>(node.meshGroupIndex) >= outData.meshGroups.size()) {
            continue;
        }
        ++meshNodeCount;
        const GltfMeshGroupData& group = outData.meshGroups[static_cast<usize>(node.meshGroupIndex)];
        for (const u32 primIdx : group.primitiveIndices) {
            const GltfPrimitiveData& prim = outData.primitives[primIdx];
            outData.totalVertices  += static_cast<u32>(prim.mesh.vertices.size());
            outData.totalTriangles += static_cast<u32>(prim.mesh.indices.size() / 3u);
            const AABB worldBox = transformAabb(prim.localBounds, node.worldMatrix);
            outData.modelBounds = hasBounds ? mergeAabb(outData.modelBounds, worldBox) : worldBox;
            hasBounds = true;
        }
    }

    // If no node referenced any mesh group, attach mesh groups to synthetic nodes
    if (meshNodeCount == 0) {
        for (usize m = 0; m < outData.meshGroups.size(); ++m) {
            GltfNodeData node{};
            node.name           = outData.meshGroups[m].name;
            node.meshGroupIndex = static_cast<i32>(m);
            for (const u32 primIdx : outData.meshGroups[m].primitiveIndices) {
                const GltfPrimitiveData& prim = outData.primitives[primIdx];
                outData.totalVertices  += static_cast<u32>(prim.mesh.vertices.size());
                outData.totalTriangles += static_cast<u32>(prim.mesh.indices.size() / 3u);
                outData.modelBounds = hasBounds ? mergeAabb(outData.modelBounds, prim.localBounds) : prim.localBounds;
                hasBounds = true;
            }
            outData.nodes.push_back(std::move(node));
        }
    }

    return true;
}

bool writeGlbFile(
    const std::filesystem::path& path,
    const GltfModelData& data,
    std::string* outError) {
    if (data.primitives.empty()) {
        setError(outError, "writeGlbFile called with empty primitives.");
        return false;
    }

    std::vector<u8> binChunk;
    auto alignBin4 = [&binChunk]() {
        while ((binChunk.size() % 4u) != 0u) {
            binChunk.push_back(0u);
        }
    };

    struct BufferViewEntry {
        usize byteOffset{0};
        usize byteLength{0};
        u32   target{0}; // 34962 ARRAY_BUFFER, 34963 ELEMENT_ARRAY_BUFFER, 0 image
    };
    struct AccessorEntry {
        u32        bufferView{0};
        u32        componentType{5126}; // 5126 FLOAT, 5125 UNSIGNED_INT
        usize      count{0};
        const char* type{"VEC3"};
        bool       hasMinMax{false};
        math::Vec3 minVal{};
        math::Vec3 maxVal{};
    };

    std::vector<BufferViewEntry> bufferViews;
    std::vector<AccessorEntry>   accessors;

    auto appendBufferView = [&](const void* bytes, usize byteLen, u32 target) -> u32 {
        alignBin4();
        const usize offset = binChunk.size();
        const auto* ptr = static_cast<const u8*>(bytes);
        binChunk.insert(binChunk.end(), ptr, ptr + byteLen);
        const auto idx = static_cast<u32>(bufferViews.size());
        bufferViews.push_back(BufferViewEntry{offset, byteLen, target});
        return idx;
    };

    // 1. Encode embedded images as PNG bufferViews
    std::vector<u32> imageBufferViews(data.images.size(), UINT32_MAX);
    for (usize i = 0; i < data.images.size(); ++i) {
        const GltfImageData& img = data.images[i];
        if (img.width > 0 && img.height > 0 && img.rgbaPixels.size() >= static_cast<usize>(img.width) * img.height) {
            const std::vector<u8> png = encodeUncompressedPngRGBA8(img.width, img.height, img.rgbaPixels.data());
            imageBufferViews[i] = appendBufferView(png.data(), png.size(), 0u);
        }
    }

    // 2. Encode primitive attribute & index accessors
    struct PrimAccessors {
        u32 posAcc{0};
        u32 normAcc{0};
        u32 uvAcc{0};
        u32 colAcc{0};
        u32 idxAcc{0};
        i32 materialIndex{-1};
    };
    std::vector<PrimAccessors> primAccs(data.primitives.size());

    for (usize p = 0; p < data.primitives.size(); ++p) {
        const GltfPrimitiveData& prim = data.primitives[p];
        const usize vCount            = prim.mesh.vertices.size();
        const usize iCount            = prim.mesh.indices.size();

        std::vector<math::Vec3> positions(vCount);
        std::vector<math::Vec3> normals(vCount);
        std::vector<math::Vec2> uvs(vCount);
        std::vector<math::Vec4> colors(vCount);

        AABB bounds = computeVertexBounds(prim.mesh.vertices);
        for (usize v = 0; v < vCount; ++v) {
            positions[v] = prim.mesh.vertices[v].position;
            normals[v]   = prim.mesh.vertices[v].normal;
            uvs[v]       = prim.mesh.vertices[v].uv;
            colors[v]    = prim.mesh.vertices[v].color;
        }

        const u32 posBv  = appendBufferView(positions.data(), positions.size() * sizeof(math::Vec3), 34962u);
        const u32 normBv = appendBufferView(normals.data(), normals.size() * sizeof(math::Vec3), 34962u);
        const u32 uvBv   = appendBufferView(uvs.data(), uvs.size() * sizeof(math::Vec2), 34962u);
        const u32 colBv  = appendBufferView(colors.data(), colors.size() * sizeof(math::Vec4), 34962u);
        const u32 idxBv  = appendBufferView(prim.mesh.indices.data(), iCount * sizeof(u32), 34963u);

        PrimAccessors pa{};
        pa.posAcc = static_cast<u32>(accessors.size());
        accessors.push_back(AccessorEntry{posBv, 5126u, vCount, "VEC3", true, bounds.min, bounds.max});
        pa.normAcc = static_cast<u32>(accessors.size());
        accessors.push_back(AccessorEntry{normBv, 5126u, vCount, "VEC3", false, {}, {}});
        pa.uvAcc = static_cast<u32>(accessors.size());
        accessors.push_back(AccessorEntry{uvBv, 5126u, vCount, "VEC2", false, {}, {}});
        pa.colAcc = static_cast<u32>(accessors.size());
        accessors.push_back(AccessorEntry{colBv, 5126u, vCount, "VEC4", false, {}, {}});
        pa.idxAcc = static_cast<u32>(accessors.size());
        accessors.push_back(AccessorEntry{idxBv, 5125u, iCount, "SCALAR", false, {}, {}});
        pa.materialIndex = prim.materialIndex;
        primAccs[p] = pa;
    }

    alignBin4();

    // 3. Build JSON chunk
    std::string json;
    json.reserve(8192);
    json += R"({"asset":{"version":"2.0","generator":"AGI Engine GLB Writer"},)";
    json += std::format(R"("buffers":[{{"byteLength":{}}}],)", binChunk.size());

    // BufferViews
    json += R"("bufferViews":[)";
    for (usize i = 0; i < bufferViews.size(); ++i) {
        if (i > 0) json += ',';
        const BufferViewEntry& bv = bufferViews[i];
        if (bv.target != 0u) {
            json += std::format(R"({{"buffer":0,"byteOffset":{},"byteLength":{},"target":{}}})", bv.byteOffset, bv.byteLength, bv.target);
        } else {
            json += std::format(R"({{"buffer":0,"byteOffset":{},"byteLength":{}}})", bv.byteOffset, bv.byteLength);
        }
    }
    json += "],";

    // Accessors
    json += R"("accessors":[)";
    for (usize i = 0; i < accessors.size(); ++i) {
        if (i > 0) json += ',';
        const AccessorEntry& acc = accessors[i];
        if (acc.hasMinMax) {
            json += std::format(
                R"({{"bufferView":{},"componentType":{},"count":{},"type":"{}","min":[{:.6f},{:.6f},{:.6f}],"max":[{:.6f},{:.6f},{:.6f}]}})",
                acc.bufferView, acc.componentType, acc.count, acc.type,
                acc.minVal.x, acc.minVal.y, acc.minVal.z,
                acc.maxVal.x, acc.maxVal.y, acc.maxVal.z);
        } else {
            json += std::format(
                R"({{"bufferView":{},"componentType":{},"count":{},"type":"{}"}})",
                acc.bufferView, acc.componentType, acc.count, acc.type);
        }
    }
    json += "],";

    // Images & Textures
    if (!data.images.empty()) {
        json += R"("images":[)";
        for (usize i = 0; i < data.images.size(); ++i) {
            if (i > 0) json += ',';
            json += std::format(
                R"({{"name":"{}","bufferView":{},"mimeType":"image/png"}})",
                data.images[i].name.empty() ? std::format("img_{}", i) : data.images[i].name,
                imageBufferViews[i]);
        }
        json += R"(],"textures":[)";
        for (usize i = 0; i < data.images.size(); ++i) {
            if (i > 0) json += ',';
            json += std::format(R"({{"source":{}}})", i);
        }
        json += "],";
    }

    // Materials
    if (!data.materials.empty()) {
        json += R"("materials":[)";
        for (usize i = 0; i < data.materials.size(); ++i) {
            if (i > 0) json += ',';
            const GltfMaterialData& mat = data.materials[i];
            json += std::format(
                R"({{"name":"{}","pbrMetallicRoughness":{{"baseColorFactor":[{:.5f},{:.5f},{:.5f},{:.5f}],"metallicFactor":{:.4f},"roughnessFactor":{:.4f})",
                mat.name.empty() ? std::format("mat_{}", i) : mat.name,
                mat.baseColor.x, mat.baseColor.y, mat.baseColor.z, mat.baseColor.w,
                mat.metallicFactor, mat.roughnessFactor);
            if (mat.baseColorImageIndex >= 0 && static_cast<usize>(mat.baseColorImageIndex) < data.images.size() &&
                imageBufferViews[static_cast<usize>(mat.baseColorImageIndex)] != UINT32_MAX) {
                json += std::format(R"(,"baseColorTexture":{{"index":{}}})", mat.baseColorImageIndex);
            }
            json += "}";
            if (mat.alphaMask) {
                json += R"(,"alphaMode":"MASK")";
            }
            if (mat.doubleSided) {
                json += R"(,"doubleSided":true)";
            }
            json += "}";
        }
        json += "],";
    }

    // Meshes
    std::vector<GltfMeshGroupData> groups = data.meshGroups;
    if (groups.empty()) {
        GltfMeshGroupData g{};
        g.name = "mesh_0";
        for (u32 p = 0; p < static_cast<u32>(data.primitives.size()); ++p) {
            g.primitiveIndices.push_back(p);
        }
        groups.push_back(std::move(g));
    }

    json += R"("meshes":[)";
    for (usize m = 0; m < groups.size(); ++m) {
        if (m > 0) json += ',';
        const GltfMeshGroupData& g = groups[m];
        json += std::format(R"({{"name":"{}","primitives":[)", g.name.empty() ? std::format("mesh_{}", m) : g.name);
        for (usize p = 0; p < g.primitiveIndices.size(); ++p) {
            if (p > 0) json += ',';
            const PrimAccessors& pa = primAccs[g.primitiveIndices[p]];
            json += std::format(
                R"({{"attributes":{{"POSITION":{},"NORMAL":{},"TEXCOORD_0":{},"COLOR_0":{}}},"indices":{},"mode":4)",
                pa.posAcc, pa.normAcc, pa.uvAcc, pa.colAcc, pa.idxAcc);
            if (pa.materialIndex >= 0 && static_cast<usize>(pa.materialIndex) < data.materials.size()) {
                json += std::format(R"(,"material":{}}})", pa.materialIndex);
            } else {
                json += '}';
            }
        }
        json += "]}";
    }
    json += "],";

    // Nodes & Scene
    std::vector<GltfNodeData> nodes = data.nodes;
    if (nodes.empty()) {
        for (usize m = 0; m < groups.size(); ++m) {
            GltfNodeData n{};
            n.name           = groups[m].name;
            n.meshGroupIndex = static_cast<i32>(m);
            nodes.push_back(std::move(n));
        }
    }

    std::vector<u32> rootNodes;
    json += R"("nodes":[)";
    for (usize n = 0; n < nodes.size(); ++n) {
        if (n > 0) json += ',';
        const GltfNodeData& nd = nodes[n];
        if (nd.parentIndex < 0) {
            rootNodes.push_back(static_cast<u32>(n));
        }
        const Transform& t = nd.localTransform;
        json += std::format(
            R"({{"name":"{}","translation":[{:.6f},{:.6f},{:.6f}],"rotation":[{:.6f},{:.6f},{:.6f},{:.6f}],"scale":[{:.6f},{:.6f},{:.6f}])",
            nd.name.empty() ? std::format("node_{}", n) : nd.name,
            t.position.x, t.position.y, t.position.z,
            t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w,
            t.scale.x, t.scale.y, t.scale.z);
        if (nd.meshGroupIndex >= 0 && static_cast<usize>(nd.meshGroupIndex) < groups.size()) {
            json += std::format(R"(,"mesh":{})", nd.meshGroupIndex);
        }
        if (!nd.children.empty()) {
            json += R"(,"children":[)";
            for (usize c = 0; c < nd.children.size(); ++c) {
                if (c > 0) json += ',';
                json += std::format("{}", nd.children[c]);
            }
            json += ']';
        }
        json += '}';
    }
    json += R"(],"scenes":[{"nodes":[)";
    for (usize r = 0; r < rootNodes.size(); ++r) {
        if (r > 0) json += ',';
        json += std::format("{}", rootNodes[r]);
    }
    json += R"(]}],"scene":0})";

    while ((json.size() % 4u) != 0u) {
        json.push_back(' ');
    }

    const u32 totalLength = static_cast<u32>(12u + 8u + json.size() + 8u + binChunk.size());

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
    }

    std::FILE* file = nullptr;
    const std::string pathStr = path.string();
    if (fopen_s(&file, pathStr.c_str(), "wb") != 0 || file == nullptr) {
        setError(outError, std::format("Failed to open '{}' for writing GLB.", pathStr));
        return false;
    }

    auto writeU32Le = [file](u32 v) -> bool {
        const u8 b[4] = {
            static_cast<u8>(v & 0xFFu),
            static_cast<u8>((v >> 8u) & 0xFFu),
            static_cast<u8>((v >> 16u) & 0xFFu),
            static_cast<u8>((v >> 24u) & 0xFFu)
        };
        return std::fwrite(b, 1, 4, file) == 4;
    };

    bool ok = true;
    ok = ok && writeU32Le(0x46546C67u); // 'glTF'
    ok = ok && writeU32Le(2u);          // version 2
    ok = ok && writeU32Le(totalLength);
    ok = ok && writeU32Le(static_cast<u32>(json.size()));
    ok = ok && writeU32Le(0x4E4F534Au); // 'JSON'
    ok = ok && (std::fwrite(json.data(), 1, json.size(), file) == json.size());
    ok = ok && writeU32Le(static_cast<u32>(binChunk.size()));
    ok = ok && writeU32Le(0x004E4942u); // 'BIN\0'
    ok = ok && (std::fwrite(binChunk.data(), 1, binChunk.size(), file) == binChunk.size());
    std::fclose(file);
    return ok;
}

// ============================================================================
// AssetCache
// ============================================================================

void AssetCache::clear() noexcept {
    m_cpuModels.clear();
    m_decodedImages.clear();
    m_gpuModels.clear();
    m_textures.clear();
    m_stats = AssetCacheStats{};
}

std::string AssetCache::normalizeKey(const std::filesystem::path& path) {
    std::error_code ec;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, ec);
    std::string key = (ec ? path.lexically_normal() : canonical).generic_string();
    for (char& ch : key) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return key;
}

std::shared_ptr<const GltfModelData> AssetCache::loadCpuModel(
    const std::filesystem::path& path,
    std::string* outError) {
    const std::string key = normalizeKey(path);
    if (const auto it = m_cpuModels.find(key); it != m_cpuModels.end()) {
        ++m_stats.cpuModelCacheHits;
        return it->second;
    }

    auto cpuModel = std::make_shared<GltfModelData>();
    if (!loadGltfModelData(path, *cpuModel, outError, GltfLoadOptions{GltfImageLoading::EmbeddedOnly})) {
        return nullptr;
    }
    ++m_stats.cpuModelsLoaded;
    m_cpuModels.emplace(key, cpuModel);
    return cpuModel;
}

namespace {

// Runs body(i) for i in [0, count) on up to hardware_concurrency threads. Every index
// runs exactly once; nothing is shared but the counters. Without `wait` the calling
// thread works too; with it the calling thread only calls wait() about every 10 ms until
// the workers are done (it keeps a window answering). A thread that cannot be started
// leaves its share to the others, and to the caller if none started.
template <typename Body>
void parallelFor(usize count, Body&& body, const std::function<void()>& wait) {
    if (count == 0) {
        return;
    }
    const usize hardware = std::max<usize>(1u, std::thread::hardware_concurrency());
    const usize workers  = std::min<usize>(count, hardware);
    std::atomic<usize> next{0};
    std::atomic<usize> finished{0};
    const auto run = [&] {
        for (usize i = next.fetch_add(1, std::memory_order_relaxed); i < count;
             i = next.fetch_add(1, std::memory_order_relaxed)) {
            body(i);
        }
        finished.fetch_add(1, std::memory_order_release);
    };
    std::vector<std::thread> threads;
    const usize spawn = wait ? workers : workers - 1u;
    threads.reserve(spawn);
    for (usize t = 0; t < spawn; ++t) {
        try {
            threads.emplace_back(run);
        } catch (...) {
            break;
        }
    }
    if (wait && !threads.empty()) {
        while (finished.load(std::memory_order_acquire) < threads.size()) {
            wait();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    } else {
        run();
    }
    for (std::thread& t : threads) {
        t.join();
    }
}

} // namespace

void AssetCache::preloadCpuModels(std::span<const std::filesystem::path> paths) {
    // 1. The models not cached yet, each once.
    std::vector<std::pair<std::string, std::filesystem::path>> models;
    for (const std::filesystem::path& path : paths) {
        std::string key = normalizeKey(path);
        if (m_cpuModels.contains(key) ||
            std::any_of(models.begin(), models.end(), [&](const auto& m) { return m.first == key; })) {
            continue;
        }
        models.emplace_back(std::move(key), path);
    }
    std::vector<std::shared_ptr<GltfModelData>> loaded(models.size());
    parallelFor(models.size(), [&](usize i) {
        auto data = std::make_shared<GltfModelData>();
        if (loadGltfModelData(models[i].second, *data, nullptr, GltfLoadOptions{GltfImageLoading::EmbeddedOnly})) {
            loaded[i] = std::move(data);
        }
    }, m_backgroundWait);
    // 2. The image files they name that have no texture and no pixels yet, each once.
    std::vector<std::string> images;
    for (usize i = 0; i < models.size(); ++i) {
        if (!loaded[i]) {
            continue; // loadModel reports it
        }
        for (const GltfImageData& img : loaded[i]->images) {
            if (!img.rgbaPixels.empty() || img.sourcePath.empty()) {
                continue;
            }
            std::string key = normalizeKey(img.sourcePath);
            if (!m_textures.contains(key) && !m_decodedImages.contains(key)) {
                m_decodedImages.emplace(key, DecodedImage{});
                images.push_back(img.sourcePath);
            }
        }
        ++m_stats.cpuModelsLoaded;
        m_cpuModels.emplace(models[i].first, std::move(loaded[i]));
    }
    std::vector<DecodedImage> decoded(images.size());
    parallelFor(images.size(), [&](usize i) {
        DecodedImage& out = decoded[i];
        if (!loadRgbaImageFile(images[i], out.width, out.height, out.pixels, &out.error) && out.error.empty()) {
            out.error = std::format("Failed to decode image '{}'.", images[i]);
        }
    }, m_backgroundWait);
    for (usize i = 0; i < images.size(); ++i) {
        m_decodedImages[normalizeKey(images[i])] = std::move(decoded[i]);
    }
}

std::shared_ptr<Texture2D> AssetCache::loadTexture(
    GraphicsDevice& device,
    const std::filesystem::path& path,
    std::string* outError) {
    const std::string key = normalizeKey(path);
    if (const auto it = m_textures.find(key); it != m_textures.end()) {
        ++m_stats.textureCacheHits;
        return it->second;
    }

    u32 width = 0;
    u32 height = 0;
    std::vector<u32> pixels;
    if (const auto decoded = m_decodedImages.find(key); decoded != m_decodedImages.end()) {
        // Decoded ahead by preloadCpuModels: upload it and let the pixels go.
        DecodedImage image = std::move(decoded->second);
        m_decodedImages.erase(decoded);
        if (!image.error.empty()) {
            setError(outError, std::move(image.error));
            return nullptr;
        }
        width  = image.width;
        height = image.height;
        pixels = std::move(image.pixels);
    } else if (!loadRgbaImageFile(path, width, height, pixels, outError)) {
        return nullptr;
    }

    auto tex = std::make_shared<Texture2D>();
    if (!tex->createRGBA8(device, width, height, pixels.data())) {
        setError(outError, std::format("Failed to upload Texture2D for '{}'.", path.string()));
        return nullptr;
    }

    ++m_stats.uniqueTexturesUploaded;
    m_textures.emplace(key, tex);
    return tex;
}

std::shared_ptr<const ModelAsset> AssetCache::loadModel(
    GraphicsDevice& device,
    const std::filesystem::path& path,
    std::string* outError) {
    std::vector<std::shared_ptr<const ModelAsset>> models;
    if (!loadModels(device, std::span<const std::filesystem::path>(&path, 1), &models, outError)) {
        return nullptr;
    }
    return models.front();
}

bool AssetCache::loadModels(
    GraphicsDevice& device,
    std::span<const std::filesystem::path> paths,
    std::vector<std::shared_ptr<const ModelAsset>>* outModels,
    std::string* outError) {
    if (outModels != nullptr) {
        outModels->assign(paths.size(), nullptr);
    }
    // The CPU side of what is not on the GPU yet, and the image files it names, on worker threads.
    {
        std::vector<std::filesystem::path> missing;
        for (const std::filesystem::path& path : paths) {
            if (!m_gpuModels.contains(normalizeKey(path))) {
                missing.push_back(path);
            }
        }
        if (missing.size() > 1u) {
            preloadCpuModels(missing);
        }
    }

    struct Pending {
        std::string                             key;
        std::filesystem::path                   path;
        std::shared_ptr<const GltfModelData>    cpuData;
        std::vector<std::shared_ptr<Texture2D>> textures;
        std::vector<std::shared_ptr<Mesh>>      meshes;
    };
    std::vector<Pending> pending;
    std::vector<usize>   slotOfPath(paths.size(), SIZE_MAX); // index into pending, SIZE_MAX: was cached
    for (usize p = 0; p < paths.size(); ++p) {
        std::string key = normalizeKey(paths[p]);
        if (m_gpuModels.contains(key)) {
            continue;
        }
        const auto same = std::find_if(pending.begin(), pending.end(), [&](const Pending& e) { return e.key == key; });
        if (same != pending.end()) {
            continue; // named twice in this call: the second is a cache hit, as with loadModel
        }
        std::shared_ptr<const GltfModelData> cpuData;
        if (const auto it = m_cpuModels.find(key); it != m_cpuModels.end() && it->second) {
            cpuData = it->second; // preloaded above (a hit only when loaded before this call)
        } else {
            cpuData = loadCpuModel(paths[p], outError);
        }
        if (!cpuData) {
            return false;
        }
        slotOfPath[p] = pending.size();
        pending.push_back(Pending{std::move(key), paths[p], std::move(cpuData), {}, {}});
    }

    // 1. Upload or share Texture2D for each image of each model.
    for (Pending& model : pending) {
        if (m_backgroundWait) {
            m_backgroundWait(); // a texture upload is a few milliseconds; a scene has a hundred and more
        }
        const GltfModelData& cpuData = *model.cpuData;
        model.textures.assign(cpuData.images.size(), nullptr);
        for (usize i = 0; i < cpuData.images.size(); ++i) {
            const GltfImageData& img = cpuData.images[i];
            if (img.rgbaPixels.empty() && !img.sourcePath.empty()) {
                // An image file: one texture for every model that names it, decoded once.
                std::string textureError;
                model.textures[i] = loadTexture(device, img.sourcePath, &textureError);
                if (!model.textures[i]) {
                    AGI_LOG_WARN("glTF '{}': {}", model.path.string(), textureError); // as before: drawn without it
                }
                continue;
            }
            if (img.width == 0 || img.height == 0 || img.rgbaPixels.empty()) {
                continue;
            }
            const std::string texKey = !img.sourcePath.empty()
                ? normalizeKey(img.sourcePath)
                : std::format("{}#img_{}", model.key, i);

            if (const auto texIt = m_textures.find(texKey); texIt != m_textures.end()) {
                model.textures[i] = texIt->second;
                ++m_stats.textureCacheHits;
            } else {
                auto tex = std::make_shared<Texture2D>();
                if (!tex->createRGBA8(device, img.width, img.height, img.rgbaPixels.data())) {
                    setError(outError, std::format("Failed to upload texture '{}' in '{}'.", img.name, model.path.string()));
                    return false;
                }
                ++m_stats.uniqueTexturesUploaded;
                m_textures.emplace(texKey, tex);
                model.textures[i] = std::move(tex);
            }
        }
    }

    // 2. One GPU Mesh per unique primitive of each model, all uploaded together
    //    (a few shared buffers and fence waits instead of four resources and a wait each).
    std::vector<Mesh*>            batchMeshes;
    std::vector<MeshUploadSource> batchSources;
    for (Pending& model : pending) {
        model.meshes.resize(model.cpuData->primitives.size());
        for (usize p = 0; p < model.cpuData->primitives.size(); ++p) {
            model.meshes[p] = std::make_shared<Mesh>();
            batchMeshes.push_back(model.meshes[p].get());
            const MeshData& mesh = model.cpuData->primitives[p].mesh;
            batchSources.push_back(MeshUploadSource{mesh.vertices, mesh.indices});
        }
    }
    if (!Mesh::uploadBatch(device, batchMeshes, batchSources)) {
        setError(outError, pending.size() == 1u
                               ? std::format("Failed to upload the primitives of '{}'.", pending.front().path.string())
                               : std::format("Failed to upload the primitives of {} models.", pending.size()));
        return false;
    }
    m_stats.uniqueMeshesUploaded += static_cast<u32>(batchMeshes.size());

    // 3. Build drawable ModelParts across the node hierarchy
    for (Pending& model : pending) {
        const GltfModelData& cpuData = *model.cpuData;
        auto asset = std::make_shared<ModelAsset>();
        asset->sourcePath     = model.path.string();
        asset->cpuData        = model.cpuData;
        asset->bounds         = cpuData.modelBounds;
        asset->totalVertices  = cpuData.totalVertices;
        asset->totalTriangles = cpuData.totalTriangles;

        for (const GltfNodeData& node : cpuData.nodes) {
            if (node.meshGroupIndex < 0 || static_cast<usize>(node.meshGroupIndex) >= cpuData.meshGroups.size()) {
                continue;
            }
            const GltfMeshGroupData& group = cpuData.meshGroups[static_cast<usize>(node.meshGroupIndex)];
            for (const u32 primIdx : group.primitiveIndices) {
                const GltfPrimitiveData& prim = cpuData.primitives[primIdx];
                ModelPart part{};
                part.name           = std::format("{}/{}", node.name, group.name);
                part.localMatrix    = node.worldMatrix;
                part.localTransform = node.worldTransform;
                part.mesh           = model.meshes[primIdx];
                part.localBounds    = prim.localBounds;
                part.modelBounds    = transformAabb(prim.localBounds, node.worldMatrix);

                if (prim.materialIndex >= 0 && static_cast<usize>(prim.materialIndex) < cpuData.materials.size()) {
                    const GltfMaterialData& srcMat = cpuData.materials[static_cast<usize>(prim.materialIndex)];
                    part.material.baseColor        = srcMat.baseColor;
                    part.material.uvScale          = srcMat.uvScale;
                    part.material.specularStrength = srcMat.specularStrength;
                    part.material.shininess        = srcMat.shininess;
                    part.material.alphaCutout      = srcMat.alphaMask || srcMat.doubleSided;
                    if (srcMat.baseColorImageIndex >= 0 &&
                        static_cast<usize>(srcMat.baseColorImageIndex) < model.textures.size()) {
                        part.material.albedoTexture = model.textures[static_cast<usize>(srcMat.baseColorImageIndex)];
                    }
                }

                asset->parts.push_back(std::move(part));
            }
        }

        ++m_stats.gpuModelsLoaded;
        m_gpuModels.emplace(model.key, std::move(asset));
    }

    // What each path names, in order: those that were already on the GPU are cache hits.
    for (usize p = 0; p < paths.size(); ++p) {
        if (slotOfPath[p] == SIZE_MAX) {
            ++m_stats.gpuModelCacheHits;
        }
        if (outModels != nullptr) {
            (*outModels)[p] = m_gpuModels.at(normalizeKey(paths[p]));
        }
    }
    return true;
}

void AssetCache::instantiate(
    Scene& scene,
    const ModelAsset& model,
    const Transform& instanceTransform,
    std::string_view baseName,
    bool castsShadow,
    std::vector<EntityHandle>* outEntities,
    const math::Vec4& tintColor,
    const math::Vec2& uvScaleMul) {
    const math::Mat4 instanceMatrix = instanceTransform.worldMatrix();
    for (usize i = 0; i < model.parts.size(); ++i) {
        const ModelPart& part = model.parts[i];
        const std::string entityName = (model.parts.size() == 1u)
            ? std::string(baseName)
            : std::format("{}#{}", baseName, i);
        const EntityHandle handle = scene.createEntity(entityName);
        Entity* entity = scene.get(handle);
        if (entity == nullptr) {
            continue;
        }
        entity->transform = decomposeMatrixToTransform(instanceMatrix * part.localMatrix);
        entity->mesh      = part.mesh;
        entity->material  = part.material;
        entity->material.baseColor = {
            part.material.baseColor.x * tintColor.x,
            part.material.baseColor.y * tintColor.y,
            part.material.baseColor.z * tintColor.z,
            part.material.baseColor.w * tintColor.w
        };
        entity->material.uvScale = {
            part.material.uvScale.x * uvScaleMul.x,
            part.material.uvScale.y * uvScaleMul.y
        };
        entity->castsShadow = castsShadow;
        entity->visible     = true;

        if (outEntities != nullptr) {
            outEntities->push_back(handle);
        }
        ++m_stats.entitiesCreated;
    }
    ++m_stats.instancesSpawned;
}

} // namespace agi
