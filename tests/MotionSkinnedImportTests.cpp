// AGI Motion — skinned glTF import and the scalar skinning reference.
// Analytic oracles on a generated two-joint file, explicit rejection of every
// unsupported or invalid variant, and real files (Khronos CesiumMan and
// RiggedFigure): bind pose rebuilt from the inverse bind matrices, the
// right-to-left-handed mirror commuting with skinning, conservative bounds.
#include "agi/assets/GltfSkinnedModel.hpp"
#include "agi/motion/Skinning.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace agi;
using math::Affine3x4;
using math::Vec3;

namespace {
int g_failures = 0;
void check(bool ok, const char* expr, int line) {
    if (!ok) { std::cerr << "[FAIL] line " << line << ": " << expr << '\n'; ++g_failures; }
}
#define AGI_EXPECT(x) check((x), #x, __LINE__)

bool near(const Vec3& a, const Vec3& b, f32 eps) {
    return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps && std::fabs(a.z - b.z) <= eps;
}

const std::filesystem::path kRoot{AGI_SOURCE_ROOT};
std::filesystem::path tempDir() {
    std::filesystem::path p = std::filesystem::temp_directory_path() / "agi_motion_skinned_import";
    std::filesystem::create_directories(p);
    return p;
}

// ---------------------------------------------------------------- generator
std::string base64(const std::vector<unsigned char>& bytes) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    usize i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const u32 n = (u32(bytes[i]) << 16) | (u32(bytes[i + 1]) << 8) | bytes[i + 2];
        out += t[(n >> 18) & 63]; out += t[(n >> 12) & 63]; out += t[(n >> 6) & 63]; out += t[n & 63];
    }
    if (i + 1 == bytes.size()) {
        const u32 n = u32(bytes[i]) << 16;
        out += t[(n >> 18) & 63]; out += t[(n >> 12) & 63]; out += "==";
    } else if (i + 2 == bytes.size()) {
        const u32 n = (u32(bytes[i]) << 16) | (u32(bytes[i + 1]) << 8);
        out += t[(n >> 18) & 63]; out += t[(n >> 12) & 63]; out += t[(n >> 6) & 63]; out += '=';
    }
    return out;
}

struct Spec {
    std::array<std::array<f32, 4>, 3> weights{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0.5f, 0.5f, 0, 0}}};
    std::array<std::array<u16, 4>, 3> joints{{{0, 1, 0, 0}, {0, 1, 0, 0}, {0, 1, 0, 0}}};
    f32 positionX0{2.0f};
    std::string interpolation{"LINEAR"};
    std::array<f32, 2> times{0.0f, 1.0f};
    std::array<f32, 16> ibmTip{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -2, -1, 0, 1};
    int animTarget{2};           // node index driven by the rotation channel
    bool joints1{false};
    bool morph{false};
    bool betweenNode{false};     // non-joint node between root and tip
    bool staticMesh{false};
    bool twoSkins{false};
    bool cycle{false};
    std::string requiredExtension;
};

void putF32(std::vector<unsigned char>& b, f32 v) { unsigned char c[4]; std::memcpy(c, &v, 4); b.insert(b.end(), c, c + 4); }
void putU16(std::vector<unsigned char>& b, u16 v) { b.push_back(static_cast<unsigned char>(v & 0xFF)); b.push_back(static_cast<unsigned char>(v >> 8)); }

// Two joints under a translated armature: root at (2,0,0), tip one metre
// above. Vertex 0 follows the root, 1 the tip, 2 half of each. The animation
// turns the tip 90 degrees about +Z between t = 0 and t = 1.
std::filesystem::path writeGltf(const Spec& s, const std::string& name) {
    std::vector<unsigned char> b;
    const f32 pos[3][3] = {{s.positionX0, 0, 0}, {2, 1.5f, 0}, {2.5f, 0.5f, 0}};
    for (auto& p : pos) for (f32 v : p) putF32(b, v);                 // 0: positions 36
    for (int i = 0; i < 3; ++i) { putF32(b, 0); putF32(b, 0); putF32(b, 1); } // 36: normals
    for (auto& j : s.joints) for (u16 v : j) putU16(b, v);            // 72: joints 24
    for (auto& w : s.weights) for (f32 v : w) putF32(b, v);           // 96: weights 48
    putU16(b, 0); putU16(b, 1); putU16(b, 2); putU16(b, 0);           // 144: indices 6 (+2)
    const f32 ibmRoot[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -2, 0, 0, 1};
    for (f32 v : ibmRoot) putF32(b, v);                               // 152: IBM 128
    for (f32 v : s.ibmTip) putF32(b, v);
    putF32(b, s.times[0]); putF32(b, s.times[1]);                     // 280: times 8
    const f32 h = std::sqrt(0.5f);
    const f32 rot[2][4] = {{0, 0, 0, 1}, {0, 0, h, h}};               // 288: rotations 32
    for (auto& q : rot) for (f32 v : q) putF32(b, v);
    if (s.interpolation == "CUBICSPLINE") { // three values per key
        for (int k = 0; k < 4; ++k) for (f32 v : rot[k % 2]) putF32(b, v); // 320: 64 more
    }
    const usize total = b.size();

    std::string attrs = R"("POSITION":0,"NORMAL":1,"JOINTS_0":2,"WEIGHTS_0":3)";
    if (s.joints1) attrs += R"(,"JOINTS_1":2,"WEIGHTS_1":3)";
    std::string prim = "{\"attributes\":{" + attrs + "},\"indices\":4";
    if (s.morph) prim += R"(,"targets":[{"POSITION":0}])";
    prim += "}";
    const int outputCount = s.interpolation == "CUBICSPLINE" ? 6 : 2;
    std::string j = "{\"asset\":{\"version\":\"2.0\"},";
    if (!s.requiredExtension.empty())
        j += "\"extensionsUsed\":[\"" + s.requiredExtension + "\"],\"extensionsRequired\":[\"" + s.requiredExtension + "\"],";
    j += "\"buffers\":[{\"byteLength\":" + std::to_string(total) + ",\"uri\":\"data:application/octet-stream;base64," + base64(b) + "\"}],";
    j += R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},)"
         R"({"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":48},)"
         R"({"buffer":0,"byteOffset":144,"byteLength":6},{"buffer":0,"byteOffset":152,"byteLength":128},)"
         R"({"buffer":0,"byteOffset":280,"byteLength":8},{"buffer":0,"byteOffset":288,"byteLength":)" +
         std::to_string(outputCount * 16) + "}],";
    j += R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-10,-10,-10],"max":[10,10,10]},)"
         R"({"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},)"
         R"({"bufferView":2,"componentType":5123,"count":3,"type":"VEC4"},)"
         R"({"bufferView":3,"componentType":5126,"count":3,"type":"VEC4"},)"
         R"({"bufferView":4,"componentType":5123,"count":3,"type":"SCALAR"},)"
         R"({"bufferView":5,"componentType":5126,"count":2,"type":"MAT4"},)"
         R"({"bufferView":6,"componentType":5126,"count":2,"type":"SCALAR","min":[0],"max":[1]},)"
         R"({"bufferView":7,"componentType":5126,"count":)" + std::to_string(outputCount) + R"(,"type":"VEC4"}],)";
    j += "\"meshes\":[{\"name\":\"m\",\"primitives\":[" + prim + "]}],";
    // nodes: 0 armature, 1 root joint, 2 tip joint, 3 skinned mesh [4 between] [5 extra mesh]
    std::string nodes = R"({"name":"armature","translation":[2,0,0],"children":[1]},)";
    if (s.betweenNode) nodes += R"({"name":"root","children":[4]},{"name":"tip","translation":[0,1,0]},)";
    else if (s.cycle) nodes += R"({"name":"root","children":[2]},{"name":"tip","translation":[0,1,0],"children":[1]},)";
    else nodes += R"({"name":"root","children":[2]},{"name":"tip","translation":[0,1,0]},)";
    nodes += R"({"name":"body","mesh":0,"skin":0})";
    if (s.betweenNode) nodes += R"(,{"name":"between","children":[2]})";
    else if (s.staticMesh || s.twoSkins) nodes += R"(,{"name":"unused"})";
    if (s.staticMesh) nodes += R"(,{"name":"prop","mesh":0})";
    if (s.twoSkins) nodes += R"(,{"name":"second","mesh":0,"skin":1})";
    j += "\"nodes\":[" + nodes + "],";
    std::string sceneNodes = "0,3";
    if (s.staticMesh || s.twoSkins) sceneNodes += ",5";
    j += "\"scenes\":[{\"nodes\":[" + sceneNodes + "]}],\"scene\":0,";
    j += R"("skins":[{"joints":[1,2],"inverseBindMatrices":5})";
    if (s.twoSkins) j += R"(,{"joints":[1,2],"inverseBindMatrices":5})";
    j += "],";
    j += "\"animations\":[{\"name\":\"bend\",\"samplers\":[{\"input\":6,\"output\":7,\"interpolation\":\"" +
         s.interpolation + "\"}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":" + std::to_string(s.animTarget) +
         ",\"path\":\"rotation\"}}]}]}";
    const std::filesystem::path path = tempDir() / (name + ".gltf");
    std::ofstream(path, std::ios::binary) << j;
    return path;
}

// Skins every vertex of `data` with `pose`.
std::vector<Vec3> skinAll(const SkinnedModelData& data, motion::Pose& pose, std::vector<Vec3>* normals = nullptr,
                          motion::SkinBounds* bounds = nullptr) {
    const motion::Skeleton& sk = *data.skeleton;
    std::vector<Affine3x4> palette(sk.size());
    std::vector<Vec3> out(data.vertices.size());
    if (!pose.evaluate(sk) ||
        !motion::buildSkinningPalette(sk, pose, data.skeletonRoot, data.inverseBind, palette, data.jointBounds, bounds)) {
        AGI_EXPECT(!"palette");
        return out;
    }
    if (normals) normals->resize(out.size());
    for (usize v = 0; v < out.size(); ++v) {
        Vec3 n;
        motion::skinVertex(data.vertices[v].position, data.vertices[v].normal, data.influences[v], palette, out[v], n);
        if (normals) (*normals)[v] = n;
    }
    return out;
}

bool loads(const std::filesystem::path& p, SkinnedModelData& d, bool mirror = true) {
    SkinnedImportOptions o{};
    o.convertToLeftHanded = mirror;
    std::string err;
    return loadGltfSkinnedModel(p, d, &err, o);
}

void expectRejected(const Spec& s, const std::string& name, const char* fragment) {
    SkinnedModelData d;
    std::string err;
    const bool ok = loadGltfSkinnedModel(writeGltf(s, name), d, &err);
    const bool mentions = err.find(fragment) != std::string::npos;
    if (ok || !mentions) {
        std::cerr << "[FAIL] case " << name << ": expected rejection mentioning '" << fragment << "', got "
                  << (ok ? "success" : err) << '\n';
        ++g_failures;
    }
    AGI_EXPECT(!d.skeleton && d.vertices.empty()); // nothing half-loaded
}

// ---------------------------------------------------------------- cases
void analyticTwoJoints() {
    for (const bool mirror : {false, true}) {
        SkinnedModelData d;
        AGI_EXPECT(loads(writeGltf(Spec{}, "valid"), d, mirror));
        if (!d.skeleton) return;
        const f32 sx = mirror ? -1.0f : 1.0f;
        AGI_EXPECT(d.skeleton->size() == 2 && d.clips.size() == 1 && d.submeshes.size() == 1);
        AGI_EXPECT(d.jointNames[0] == "root" && d.jointNames[1] == "tip");
        AGI_EXPECT(near(d.vertices[1].position, {sx * 2.0f, 1.5f, 0.0f}, 1e-6f));
        AGI_EXPECT(d.report.restPoseVertexDeviation < 1e-6f); // exported in its bind pose
        AGI_EXPECT(d.skeletonRoot.m[0][3] == sx * 2.0f);      // the armature's translation
        // Winding: mirrored files swap two indices of the triangle.
        AGI_EXPECT(mirror ? (d.indices[1] == 2 && d.indices[2] == 1) : (d.indices[1] == 1 && d.indices[2] == 2));

        motion::Pose pose(*d.skeleton);
        const motion::AnimationClip& clip = d.clips[0].clip;
        AGI_EXPECT(clip.duration() == 1.0f);
        AGI_EXPECT(clip.sample(*d.skeleton, pose, 1.0f, motion::TimeMode::Clamp) == motion::SampleError::None);
        std::vector<Vec3> normals;
        const std::vector<Vec3> p = skinAll(d, pose, &normals);
        // Tip turned +90 deg about +Z (right-handed): (0, 0.5, 0) -> (-0.5, 0, 0).
        AGI_EXPECT(near(p[0], {sx * 2.0f, 0.0f, 0.0f}, 1e-5f));
        AGI_EXPECT(near(p[1], {sx * 1.5f, 1.0f, 0.0f}, 1e-5f));
        // Half/half: average of (2.5, 0.5) under root and its tip-rotated image
        // (tip at (2,1): (0.5,-0.5) -> (0.5, 0.5) => (2.5, 1.5)).
        AGI_EXPECT(near(p[2], {sx * 2.5f, 1.0f, 0.0f}, 1e-5f));
        AGI_EXPECT(near(normals[1], {0.0f, 0.0f, 1.0f}, 1e-5f)); // rotation about Z keeps +Z
        // Halfway: 45 degrees.
        AGI_EXPECT(clip.sample(*d.skeleton, pose, 0.5f, motion::TimeMode::Clamp) == motion::SampleError::None);
        const std::vector<Vec3> half = skinAll(d, pose);
        const f32 r = 0.5f * std::sqrt(0.5f);
        AGI_EXPECT(near(half[1], {sx * (2.0f - r), 1.0f + r, 0.0f}, 1e-5f));
    }
}

void renormalisesNearOne() {
    Spec s;
    s.weights[2] = {0.4975f, 0.4975f, 0, 0}; // 0.995: within 1 %
    SkinnedModelData d;
    AGI_EXPECT(loads(writeGltf(s, "renorm"), d));
    AGI_EXPECT(d.report.renormalizedVertices == 1);
    AGI_EXPECT(std::fabs(d.influences[2].weight[0] + d.influences[2].weight[1] - 1.0f) < 1e-6f);
}

void rejections() {
    { Spec s; s.weights[2] = {1.5f, -0.5f, 0, 0}; expectRejected(s, "negative_weight", "negative or non-finite weight"); }
    { Spec s; s.weights[2] = {std::numeric_limits<f32>::quiet_NaN(), 1, 0, 0}; expectRejected(s, "nan_weight", "negative or non-finite weight"); }
    { Spec s; s.weights[2] = {0.25f, 0.25f, 0, 0}; expectRejected(s, "weight_sum", "weights sum"); }
    { Spec s; s.weights[0] = {0, 0, 0, 0}; expectRejected(s, "zero_weights", "weights sum"); }
    { Spec s; s.joints[2] = {0, 7, 0, 0}; expectRejected(s, "joint_range", "references joint"); }
    { Spec s; s.positionX0 = std::numeric_limits<f32>::infinity(); expectRejected(s, "inf_position", ""); }
    { Spec s; s.interpolation = "STEP"; expectRejected(s, "step", "only LINEAR"); }
    { Spec s; s.interpolation = "CUBICSPLINE"; expectRejected(s, "cubic", "only LINEAR"); }
    { Spec s; s.times = {1.0f, 0.5f}; expectRejected(s, "times", ""); }
    { Spec s; s.animTarget = 0; expectRejected(s, "ancestor", "ancestor of the skeleton"); }
    { Spec s; s.joints1 = true; expectRejected(s, "joints1", "more than four influences"); }
    { Spec s; s.morph = true; expectRejected(s, "morph", "morph targets"); }
    { Spec s; s.betweenNode = true; expectRejected(s, "between", "lies between joints"); }
    { Spec s; s.staticMesh = true; expectRejected(s, "static", "has no skin"); }
    { Spec s; s.twoSkins = true; expectRejected(s, "two_skins", "more than one skin"); }
    { Spec s; s.cycle = true; expectRejected(s, "cycle", ""); }
    { Spec s; s.requiredExtension = "KHR_draco_mesh_compression"; expectRejected(s, "draco", "required extension"); }
    { Spec s; s.ibmTip = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}; expectRejected(s, "ibm_singular", "singular"); }
    { Spec s; s.ibmTip[0] = std::numeric_limits<f32>::quiet_NaN(); expectRejected(s, "ibm_nan", "not affine or not finite"); }
    { Spec s; s.ibmTip[3] = 0.5f; expectRejected(s, "ibm_projective", "not affine or not finite"); }
    { // A clip asked for by name that the file does not have.
        SkinnedModelData d;
        SkinnedImportOptions o{};
        o.clips = {"walk"};
        std::string err;
        AGI_EXPECT(!loadGltfSkinnedModel(writeGltf(Spec{}, "named"), d, &err, o) && err.find("not found") != std::string::npos);
    }
}

// Bind locals rebuilt from the inverse bind matrices must give back the mesh.
bool bindPoseFromInverseBind(const SkinnedModelData& d, motion::Pose& pose) {
    const motion::Skeleton& sk = *d.skeleton;
    Affine3x4 rootInverse;
    if (!d.skeletonRoot.tryInverse(rootInverse)) return false;
    std::vector<Affine3x4> model(sk.size());
    for (usize j = 0; j < sk.size(); ++j) {
        Affine3x4 bindWorld;
        if (!d.inverseBind[j].tryInverse(bindWorld)) return false;
        model[j] = rootInverse * bindWorld;
        const u32 parent = sk.parents()[j];
        Affine3x4 local = model[j];
        if (parent != motion::kNoParent) {
            Affine3x4 parentInverse;
            if (!model[parent].tryInverse(parentInverse)) return false;
            local = parentInverse * model[j];
        }
        const Transform t = decomposeMatrixToTransform(local.toMat4());
        if (!pose.setLocal(j, {t.position, t.rotation, t.scale})) return false;
    }
    return true;
}

void realFile(const char* file, usize joints, usize clips) {
    const std::filesystem::path path = kRoot / "assets" / "characters" / file;
    SkinnedModelData lh, rh;
    std::string err;
    if (!loadGltfSkinnedModel(path, lh, &err)) { std::cerr << err << '\n'; AGI_EXPECT(!"load"); return; }
    AGI_EXPECT(loads(path, rh, false));
    std::cout << file << ": joints " << lh.skeleton->size() << " vertices " << lh.vertices.size() << " triangles "
              << lh.indices.size() / 3 << " submeshes " << lh.submeshes.size() << " clips " << lh.clips.size()
              << " rest-vs-bind " << lh.report.restPoseVertexDeviation << " m, renormalised "
              << lh.report.renormalizedVertices << ", max |sum-1| " << lh.report.maxWeightSumError
              << ", memory " << lh.memoryBytes() << " B\n";
    AGI_EXPECT(lh.skeleton->size() == joints && lh.clips.size() == clips);

    // 1. Bind pose: a pose rebuilt from the inverse bind matrices reproduces
    //    the stored mesh (positions and normals).
    motion::Pose pose(*lh.skeleton);
    AGI_EXPECT(bindPoseFromInverseBind(lh, pose));
    std::vector<Vec3> normals;
    const std::vector<Vec3> bind = skinAll(lh, pose, &normals);
    const f32 size = (lh.bindBounds.max - lh.bindBounds.min).length();
    f32 worstP = 0, worstN = 0;
    for (usize v = 0; v < bind.size(); ++v) {
        worstP = std::max(worstP, (bind[v] - lh.vertices[v].position).length());
        worstN = std::max(worstN, (normals[v] - lh.vertices[v].normal).length());
    }
    std::cout << "  bind pose from inverse bind: worst position " << worstP << " m (model " << size
              << " m), worst normal " << worstN << '\n';
    AGI_EXPECT(worstP <= 2e-5f * size + 1e-6f && worstN <= 1e-3f);

    // 2. The mirror commutes with skinning, at every sampled time, and the
    //    joint boxes bound the deformed mesh.
    motion::Pose pl(*lh.skeleton), pr(*rh.skeleton);
    f32 worstMirror = 0, worstOutside = 0, slack = 0;
    for (const SkinnedClip& c : lh.clips) {
        const SkinnedClip& cr = rh.clips[static_cast<usize>(rh.findClip(c.name))];
        for (int k = 0; k <= 16; ++k) {
            const f32 t = c.clip.duration() * k / 16.0f;
            AGI_EXPECT(c.clip.sample(*lh.skeleton, pl, t, motion::TimeMode::Clamp) == motion::SampleError::None);
            AGI_EXPECT(cr.clip.sample(*rh.skeleton, pr, t, motion::TimeMode::Clamp) == motion::SampleError::None);
            motion::SkinBounds box;
            const std::vector<Vec3> a = skinAll(lh, pl, nullptr, &box);
            const std::vector<Vec3> b = skinAll(rh, pr);
            motion::SkinBounds exact;
            for (usize v = 0; v < a.size(); ++v) {
                worstMirror = std::max(worstMirror, (a[v] - Vec3{-b[v].x, b[v].y, b[v].z}).length());
                exact.add(a[v]);
                const Vec3 below = box.min - a[v], above = a[v] - box.max;
                worstOutside = std::max({worstOutside, below.x, below.y, below.z, above.x, above.y, above.z});
            }
            slack = std::max(slack, ((box.max - box.min) - (exact.max - exact.min)).length());
        }
    }
    std::cout << "  mirror vs skin: worst " << worstMirror << " m; bounds: worst outside " << worstOutside
              << " m, largest slack " << slack << " m\n";

    // 3. The animated character stands: +Y is its height, feet near y = 0 and
    //    (glTF front +Z) the nose ahead of the heels. A wrong hierarchy (root
    //    frame or mesh node transform applied twice or not at all) lays it down.
    AGI_EXPECT(lh.clips[0].clip.sample(*lh.skeleton, pl, 0.0f, motion::TimeMode::Clamp) == motion::SampleError::None);
    motion::SkinBounds standing;
    for (const Vec3& p : skinAll(lh, pl)) standing.add(p);
    const Vec3 extent = standing.max - standing.min;
    std::cout << "  animated t=0: min (" << standing.min.x << ", " << standing.min.y << ", " << standing.min.z
              << ") max (" << standing.max.x << ", " << standing.max.y << ", " << standing.max.z << ")\n";
    AGI_EXPECT(extent.y > 1.3f && extent.y > 1.5f * extent.z && extent.y > 1.5f * extent.x);
    AGI_EXPECT(std::fabs(standing.min.y) < 0.1f);
    AGI_EXPECT(worstMirror <= 2e-5f * size + 1e-6f);
    AGI_EXPECT(worstOutside <= 1e-5f * size);
}

void sharedAssetIndependentInstances() {
    SkinnedModelData d;
    AGI_EXPECT(loads(kRoot / "assets" / "characters" / "cesium_man.glb", d));
    if (!d.skeleton) return;
    // Two characters on one immutable asset: each owns its pose; sampling one
    // never changes the other (the asset is const, poses are separate).
    motion::Pose a(*d.skeleton), b(*d.skeleton);
    const motion::AnimationClip& clip = d.clips[0].clip;
    AGI_EXPECT(clip.sample(*d.skeleton, a, 0.25f, motion::TimeMode::Loop) == motion::SampleError::None);
    AGI_EXPECT(clip.sample(*d.skeleton, b, 0.75f, motion::TimeMode::Loop) == motion::SampleError::None);
    const std::vector<Vec3> pa = skinAll(d, a);
    AGI_EXPECT(clip.sample(*d.skeleton, b, 0.5f, motion::TimeMode::Loop) == motion::SampleError::None);
    const std::vector<Vec3> pa2 = skinAll(d, a);
    AGI_EXPECT(pa.size() == pa2.size() && std::memcmp(pa.data(), pa2.data(), pa.size() * sizeof(Vec3)) == 0);
}

} // namespace

int main() {
    analyticTwoJoints();
    renormalisesNearOne();
    rejections();
    realFile("cesium_man.glb", 19, 1);
    realFile("rigged_figure.glb", 19, 1);
    sharedAssetIndependentInstances();
    if (g_failures == 0) std::cout << "agi_motion_skinned_import_tests: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
