#include "agi/assets/GltfSkinnedModel.hpp"
#include "GltfInternal.hpp"
#include "agi/core/Log.hpp"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "../../third_party/cgltf.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <algorithm>
#include <cmath>
#include <format>
#include <string_view>
#include <unordered_map>

namespace agi {

namespace {

using math::Affine3x4;
using math::Quat;
using math::Vec3;

struct Failure {
    std::string message;
};

// Mirror across the YZ plane (glTF right-handed -> engine left-handed).
struct Axes {
    bool mirror{true};
    [[nodiscard]] Vec3 point(Vec3 v) const noexcept { if (mirror) v.x = -v.x; return v; }
    [[nodiscard]] Quat rotation(Quat q) const noexcept { if (mirror) { q.y = -q.y; q.z = -q.z; } return q; }
    [[nodiscard]] Affine3x4 matrix(Affine3x4 m) const noexcept {
        if (!mirror) return m;
        // S M S with S = diag(-1, 1, 1): flip every element whose row or
        // column (but not both) is X; translation follows its row.
        for (usize r = 0; r < 3; ++r)
            for (usize c = 0; c < 4; ++c) {
                const bool rowX = r == 0;
                const bool colX = c == 0;
                if (c == 3 ? rowX : (rowX != colX)) m.m[r][c] = -m.m[r][c];
            }
        return m;
    }
};

[[nodiscard]] bool finite(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

[[nodiscard]] bool finite(const Affine3x4& m) noexcept {
    for (const auto& row : m.m)
        for (const f32 v : row)
            if (!std::isfinite(v)) return false;
    return true;
}

[[nodiscard]] std::string nodeName(const cgltf_data* data, const cgltf_node* node) {
    if (node && node->name) return node->name;
    return std::format("node_{}", node ? cgltf_node_index(data, node) : 0u);
}

// Column-major glTF matrix -> affine rows; false when the bottom row is not
// (0, 0, 0, 1) or a value is not finite.
[[nodiscard]] bool affineFromColumnMajor(const cgltf_float* cm, Affine3x4& out) noexcept {
    for (usize r = 0; r < 3; ++r)
        for (usize c = 0; c < 4; ++c) out.m[r][c] = cm[c * 4 + r];
    const bool lastRow = std::fabs(cm[3]) <= 1.0e-5f && std::fabs(cm[7]) <= 1.0e-5f &&
                         std::fabs(cm[11]) <= 1.0e-5f && std::fabs(cm[15] - 1.0f) <= 1.0e-5f;
    return lastRow && finite(out);
}

[[nodiscard]] f32 maxDifference(const Affine3x4& a, const Affine3x4& b) noexcept {
    f32 worst = 0.0f;
    for (usize r = 0; r < 3; ++r)
        for (usize c = 0; c < 4; ++c) worst = std::max(worst, std::fabs(a.m[r][c] - b.m[r][c]));
    return worst;
}

// Node rest transform as TRS, in glTF axes. A matrix with shear cannot be a
// joint local (the skeleton stores TRS): rejected.
[[nodiscard]] std::optional<motion::LocalTransform> nodeLocal(const cgltf_node& node) {
    motion::LocalTransform local{};
    if (node.has_matrix) {
        Affine3x4 m;
        if (!affineFromColumnMajor(node.matrix, m)) return std::nullopt;
        math::Mat4 m4 = m.toMat4();
        const Transform t = decomposeMatrixToTransform(m4);
        local.translation = t.position;
        local.rotation = t.rotation;
        local.scale = t.scale;
        const Affine3x4 back = Affine3x4::fromTrs(local.translation, local.rotation, local.scale);
        f32 scaleRef = std::max({std::fabs(local.scale.x), std::fabs(local.scale.y), std::fabs(local.scale.z), 1.0f});
        if (maxDifference(back, m) > 1.0e-4f * scaleRef) return std::nullopt;
        return local;
    }
    if (node.has_translation) local.translation = {node.translation[0], node.translation[1], node.translation[2]};
    if (node.has_rotation) local.rotation = Quat{node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]};
    if (node.has_scale) local.scale = {node.scale[0], node.scale[1], node.scale[2]};
    return local;
}

[[nodiscard]] Affine3x4 nodeWorld(const cgltf_node* node) {
    if (!node) return Affine3x4::identity();
    cgltf_float cm[16]{};
    cgltf_node_transform_world(node, cm);
    Affine3x4 out;
    for (usize r = 0; r < 3; ++r)
        for (usize c = 0; c < 4; ++c) out.m[r][c] = cm[c * 4 + r];
    return out;
}

[[nodiscard]] bool isAncestor(const cgltf_node* ancestor, const cgltf_node* node) noexcept {
    for (const cgltf_node* n = node ? node->parent : nullptr; n; n = n->parent)
        if (n == ancestor) return true;
    return false;
}

[[nodiscard]] const char* skeletonErrorText(motion::SkeletonError e) noexcept {
    switch (e) {
    case motion::SkeletonError::Empty: return "empty";
    case motion::SkeletonError::TooManyJoints: return "too many joints";
    case motion::SkeletonError::InvalidParent: return "invalid parent";
    case motion::SkeletonError::Cycle: return "cycle";
    case motion::SkeletonError::InvalidTransform: return "invalid (non-finite or singular) joint transform";
    case motion::SkeletonError::SingularBind: return "singular bind pose";
    default: return "unknown";
    }
}

[[nodiscard]] const char* clipErrorText(motion::ClipError e) noexcept {
    switch (e) {
    case motion::ClipError::InvalidDuration: return "invalid duration";
    case motion::ClipError::InvalidJoint: return "invalid joint";
    case motion::ClipError::DuplicateJoint: return "duplicate joint";
    case motion::ClipError::InvalidTimestamp: return "keys not strictly increasing in [0, duration]";
    case motion::ClipError::InvalidValue: return "non-finite, zero-length rotation or singular scale key";
    case motion::ClipError::TooManyKeys: return "too many keys";
    default: return "unknown";
    }
}

class Importer {
public:
    Importer(const cgltf_data* data, std::string path, const SkinnedImportOptions& options, SkinnedModelData& out)
        : m_data(data), m_path(std::move(path)), m_options(options), m_out(out), m_axes{options.convertToLeftHanded} {}

    void run() {
        checkExtensions();
        findSkin();
        buildSkeleton();
        readPrimitives();
        computeBounds();
        measureRestPose();
        readAnimations();
    }

private:
    const cgltf_data*           m_data;
    std::string                 m_path;
    const SkinnedImportOptions& m_options;
    SkinnedModelData&           m_out;
    Axes                        m_axes;
    const cgltf_skin*           m_skin{nullptr};
    std::vector<const cgltf_node*> m_meshNodes;
    std::unordered_map<const cgltf_node*, u32> m_jointSource; // node -> skin joint index
    std::vector<u32>            m_runtimeOfSource;            // skin joint index -> runtime
    const cgltf_node*           m_rootParent{nullptr};        // shared non-joint parent of roots

    [[noreturn]] void fail(std::string message) const {
        throw Failure{std::format("glTF '{}': {}", m_path, message)};
    }

    void checkExtensions() const {
        for (cgltf_size i = 0; i < m_data->extensions_required_count; ++i) {
            const std::string_view ext = m_data->extensions_required[i];
            if (ext != "KHR_texture_transform") fail(std::format("required extension {} is not supported", ext));
        }
    }

    void findSkin() {
        for (cgltf_size n = 0; n < m_data->nodes_count; ++n) {
            const cgltf_node& node = m_data->nodes[n];
            if (!node.mesh) continue;
            if (!node.skin)
                fail(std::format("mesh node '{}' has no skin; a skinned model cannot carry static meshes yet "
                                 "(attachments to joints are a separate contract)", nodeName(m_data, &node)));
            if (m_skin && node.skin != m_skin) fail("more than one skin is not supported");
            m_skin = node.skin;
            m_meshNodes.push_back(&node);
        }
        if (!m_skin) fail("no skinned mesh node");
        if (m_skin->joints_count == 0) fail("skin without joints");
        if (m_skin->joints_count > 65535u) fail("more than 65535 joints");
        for (cgltf_size j = 0; j < m_skin->joints_count; ++j) {
            if (!m_jointSource.emplace(m_skin->joints[j], static_cast<u32>(j)).second)
                fail(std::format("joint '{}' listed twice", nodeName(m_data, m_skin->joints[j])));
        }
    }

    void buildSkeleton() {
        const usize count = m_skin->joints_count;
        std::vector<motion::JointInput> input(count);
        bool haveRoot = false;
        Affine3x4 rootFrame;
        for (usize j = 0; j < count; ++j) {
            const cgltf_node* node = m_skin->joints[j];
            const cgltf_node* parent = node->parent;
            if (parent && m_jointSource.contains(parent)) {
                input[j].parent = m_jointSource.at(parent);
            } else {
                for (const cgltf_node* up = parent; up; up = up->parent)
                    if (m_jointSource.contains(up))
                        fail(std::format("non-joint node '{}' lies between joints '{}' and '{}'",
                                         nodeName(m_data, parent), nodeName(m_data, up), nodeName(m_data, node)));
                const Affine3x4 frame = nodeWorld(parent);
                if (!finite(frame)) fail("non-finite transform above the skeleton");
                if (haveRoot && maxDifference(frame, rootFrame) > 1.0e-5f)
                    fail(std::format("skeleton roots have different non-joint ancestors ('{}')", nodeName(m_data, node)));
                if (!haveRoot) m_rootParent = parent;
                rootFrame = frame;
                haveRoot = true;
            }
            const std::optional<motion::LocalTransform> local = nodeLocal(*node);
            if (!local) fail(std::format("joint '{}' has a non-affine, non-finite or sheared matrix", nodeName(m_data, node)));
            motion::LocalTransform converted = *local;
            converted.translation = m_axes.point(converted.translation);
            converted.rotation = m_axes.rotation(converted.rotation);
            input[j].bindLocal = converted;
        }
        motion::SkeletonError error{};
        m_out.skeleton = motion::Skeleton::build(input, &error);
        if (!m_out.skeleton) fail(std::format("skeleton rejected: {}", skeletonErrorText(error)));
        m_out.skeletonRoot = m_axes.matrix(rootFrame);

        const auto sources = m_out.skeleton->sourceIndices();
        m_runtimeOfSource.assign(count, 0u);
        for (u32 r = 0; r < count; ++r) m_runtimeOfSource[sources[r]] = r;
        m_out.jointNames.resize(count);
        m_out.inverseBind.assign(count, Affine3x4::identity());
        for (u32 r = 0; r < count; ++r) m_out.jointNames[r] = nodeName(m_data, m_skin->joints[sources[r]]);

        if (const cgltf_accessor* ibm = m_skin->inverse_bind_matrices) {
            if (ibm->is_sparse) fail("sparse inverse bind matrices are not supported");
            if (ibm->type != cgltf_type_mat4 || ibm->count < count) fail("inverse bind matrices: wrong type or count");
            for (usize j = 0; j < count; ++j) {
                cgltf_float cm[16]{};
                if (!cgltf_accessor_read_float(ibm, j, cm, 16)) fail("inverse bind matrices: unreadable");
                Affine3x4 m;
                if (!affineFromColumnMajor(cm, m))
                    fail(std::format("inverse bind matrix of '{}' is not affine or not finite", nodeName(m_data, m_skin->joints[j])));
                Affine3x4 inverse;
                if (!m.tryInverse(inverse))
                    fail(std::format("inverse bind matrix of '{}' is singular", nodeName(m_data, m_skin->joints[j])));
                m_out.inverseBind[m_runtimeOfSource[j]] = m_axes.matrix(m);
            }
        }
    }

    void readPrimitives() {
        const u32 jointCount = static_cast<u32>(m_skin->joints_count);
        for (const cgltf_node* node : m_meshNodes) {
            const cgltf_mesh& mesh = *node->mesh;
            for (cgltf_size p = 0; p < mesh.primitives_count; ++p) {
                const cgltf_primitive& prim = mesh.primitives[p];
                const std::string label = std::format("mesh '{}' primitive {}", mesh.name ? mesh.name : "?", p);
                if (prim.type != cgltf_primitive_type_triangles) fail(label + ": only triangles are supported");
                if (prim.targets_count > 0) fail(label + ": morph targets are not supported");
                const cgltf_accessor *pos = nullptr, *nrm = nullptr, *uv = nullptr, *col = nullptr, *jnt = nullptr, *wgt = nullptr;
                for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                    const cgltf_attribute& attr = prim.attributes[a];
                    if (attr.data && attr.data->is_sparse) fail(label + ": sparse accessors are not supported");
                    switch (attr.type) {
                    case cgltf_attribute_type_position: if (attr.index == 0) pos = attr.data; break;
                    case cgltf_attribute_type_normal: if (attr.index == 0) nrm = attr.data; break;
                    case cgltf_attribute_type_texcoord: if (attr.index == 0) uv = attr.data; break;
                    case cgltf_attribute_type_color: if (attr.index == 0) col = attr.data; break;
                    case cgltf_attribute_type_joints:
                        if (attr.index != 0) fail(label + ": more than four influences (JOINTS_1) are not supported");
                        jnt = attr.data; break;
                    case cgltf_attribute_type_weights:
                        if (attr.index != 0) fail(label + ": more than four influences (WEIGHTS_1) are not supported");
                        wgt = attr.data; break;
                    default: break;
                    }
                }
                if (!pos || pos->count < 3) fail(label + ": no positions");
                if (!jnt || !wgt) fail(label + ": skinned primitive without JOINTS_0 and WEIGHTS_0");
                const cgltf_size vertexCount = pos->count;
                for (const cgltf_accessor* acc : {nrm, uv, col, jnt, wgt})
                    if (acc && acc->count != vertexCount) fail(label + ": attribute counts differ");
                if (jnt->type != cgltf_type_vec4 || wgt->type != cgltf_type_vec4) fail(label + ": JOINTS_0/WEIGHTS_0 must be VEC4");
                if (vertexCount > 0xFFFFFFFFull - m_out.vertices.size()) fail(label + ": too many vertices");

                const u32 base = static_cast<u32>(m_out.vertices.size());
                for (cgltf_size v = 0; v < vertexCount; ++v) {
                    Vertex vert{};
                    cgltf_float f[4]{0, 0, 0, 0};
                    cgltf_accessor_read_float(pos, v, f, 3);
                    vert.position = m_axes.point({f[0], f[1], f[2]});
                    if (!finite(vert.position)) fail(label + ": non-finite position");
                    if (nrm) {
                        cgltf_accessor_read_float(nrm, v, f, 3);
                        const Vec3 n{f[0], f[1], f[2]};
                        const f32 len2 = n.lengthSquared();
                        if (!std::isfinite(len2) || len2 < 1.0e-12f) fail(label + ": zero or non-finite normal");
                        vert.normal = m_axes.point(n.normalized());
                    }
                    if (uv) {
                        cgltf_accessor_read_float(uv, v, f, 2);
                        vert.uv = {f[0], f[1]};
                    }
                    if (col) {
                        f[3] = 1.0f;
                        const cgltf_size comps = col->type == cgltf_type_vec3 ? 3u : 4u;
                        cgltf_accessor_read_float(col, v, f, comps);
                        vert.color = {f[0], f[1], f[2], comps == 4u ? f[3] : 1.0f};
                    }
                    cgltf_uint joints[4]{0, 0, 0, 0};
                    if (!cgltf_accessor_read_uint(jnt, v, joints, 4)) fail(label + ": unreadable JOINTS_0");
                    cgltf_float weights[4]{0, 0, 0, 0};
                    if (!cgltf_accessor_read_float(wgt, v, weights, 4)) fail(label + ": unreadable WEIGHTS_0");
                    motion::SkinInfluence influence{};
                    f32 sum = 0.0f;
                    for (usize i = 0; i < 4; ++i) {
                        if (!std::isfinite(weights[i]) || weights[i] < 0.0f)
                            fail(std::format("{}: vertex {} has a negative or non-finite weight", label, v));
                        if (joints[i] >= jointCount)
                            fail(std::format("{}: vertex {} references joint {} of {}", label, v, joints[i], jointCount));
                        if (weights[i] == 0.0f) ++m_out.report.droppedZeroInfluences;
                        influence.joint[i] = static_cast<u16>(m_runtimeOfSource[joints[i]]);
                        influence.weight[i] = weights[i];
                        sum += weights[i];
                    }
                    const f32 error = std::fabs(sum - 1.0f);
                    m_out.report.maxWeightSumError = std::max(m_out.report.maxWeightSumError, error);
                    if (!(error <= 0.01f))
                        fail(std::format("{}: vertex {} weights sum to {} (must be 1 within 1 %)", label, v, sum));
                    if (error > 1.0e-6f) {
                        for (f32& w : influence.weight) w /= sum;
                        ++m_out.report.renormalizedVertices;
                    }
                    m_out.vertices.push_back(vert);
                    m_out.influences.push_back(influence);
                }

                SkinnedSubmesh sub{};
                sub.name = label;
                sub.firstIndex = static_cast<u32>(m_out.indices.size());
                if (prim.material) sub.materialIndex = static_cast<i32>(cgltf_material_index(m_data, prim.material));
                const cgltf_size indexCount = prim.indices ? prim.indices->count : vertexCount;
                if (prim.indices && prim.indices->is_sparse) fail(label + ": sparse indices are not supported");
                if (indexCount < 3 || indexCount % 3 != 0) fail(label + ": index count is not a multiple of three");
                for (cgltf_size i = 0; i < indexCount; i += 3) {
                    u32 tri[3];
                    for (usize k = 0; k < 3; ++k) {
                        const cgltf_size idx = prim.indices ? cgltf_accessor_read_index(prim.indices, i + k) : i + k;
                        if (idx >= vertexCount) fail(label + ": index out of range");
                        tri[k] = base + static_cast<u32>(idx);
                    }
                    if (m_axes.mirror) std::swap(tri[1], tri[2]); // keep front faces front after the mirror
                    m_out.indices.insert(m_out.indices.end(), tri, tri + 3);
                }
                sub.indexCount = static_cast<u32>(indexCount);
                if (!nrm) computeNormals(sub, base, static_cast<u32>(vertexCount));
                m_out.submeshes.push_back(std::move(sub));
                ++m_out.report.skinnedPrimitives;
            }
        }
        if (m_out.submeshes.empty()) fail("no primitives");
    }

    // Area-weighted smooth normals; engine winding (clockwise front in a
    // left-handed frame): n = cross(p1 - p0, p2 - p0).
    void computeNormals(const SkinnedSubmesh& sub, u32 base, u32 count) {
        std::vector<Vec3> acc(count, Vec3::zero());
        for (u32 i = sub.firstIndex; i < sub.firstIndex + sub.indexCount; i += 3) {
            const u32 a = m_out.indices[i], b = m_out.indices[i + 1], c = m_out.indices[i + 2];
            const Vec3 n = Vec3::cross(m_out.vertices[b].position - m_out.vertices[a].position,
                                       m_out.vertices[c].position - m_out.vertices[a].position);
            acc[a - base] = acc[a - base] + n;
            acc[b - base] = acc[b - base] + n;
            acc[c - base] = acc[c - base] + n;
        }
        for (u32 v = 0; v < count; ++v)
            m_out.vertices[base + v].normal = acc[v].lengthSquared() > 1.0e-20f ? acc[v].normalized() : Vec3::up();
        m_out.report.notes.push_back(std::format("{}: normals computed (none in the file)", sub.name));
    }

    void computeBounds() {
        m_out.jointBounds.assign(m_out.inverseBind.size(), motion::SkinBounds{});
        for (usize v = 0; v < m_out.vertices.size(); ++v) {
            const Vec3& p = m_out.vertices[v].position;
            m_out.bindBounds.add(p);
            const motion::SkinInfluence& in = m_out.influences[v];
            for (usize i = 0; i < 4; ++i)
                if (in.weight[i] > 0.0f)
                    m_out.jointBounds[in.joint[i]].add(m_out.inverseBind[in.joint[i]].transformPoint(p));
        }
    }

    void measureRestPose() {
        const motion::Skeleton& skeleton = *m_out.skeleton;
        motion::Pose pose(skeleton);
        if (!pose.evaluate(skeleton)) fail("rest pose does not evaluate");
        std::vector<Affine3x4> palette(skeleton.size());
        if (!motion::buildSkinningPalette(skeleton, pose, m_out.skeletonRoot, m_out.inverseBind, palette))
            fail("rest pose palette");
        f32 worst = 0.0f;
        for (usize v = 0; v < m_out.vertices.size(); ++v) {
            Vec3 p, n;
            motion::skinVertex(m_out.vertices[v].position, m_out.vertices[v].normal, m_out.influences[v], palette, p, n);
            if (!finite(p)) fail("rest pose produces non-finite vertices");
            worst = std::max(worst, (p - m_out.vertices[v].position).length());
        }
        m_out.report.restPoseVertexDeviation = worst;
    }

    [[nodiscard]] bool selected(std::string_view name) const {
        if (m_options.clips.empty()) return true;
        return std::find(m_options.clips.begin(), m_options.clips.end(), name) != m_options.clips.end();
    }

    void readAnimations() {
        const motion::Skeleton& skeleton = *m_out.skeleton;
        for (cgltf_size a = 0; a < m_data->animations_count; ++a) {
            const cgltf_animation& anim = m_data->animations[a];
            const std::string name = anim.name ? anim.name : std::format("animation_{}", a);
            if (!selected(name)) continue;
            struct Track {
                std::vector<motion::Vec3Key> translation, scale;
                std::vector<motion::QuatKey> rotation;
            };
            std::vector<Track> tracks(skeleton.size());
            f32 start = std::numeric_limits<f32>::max();
            f32 end = -std::numeric_limits<f32>::max();
            u32 kept = 0, ignored = 0;
            for (cgltf_size c = 0; c < anim.channels_count; ++c) {
                const cgltf_animation_channel& channel = anim.channels[c];
                const cgltf_node* target = channel.target_node;
                const std::string where = std::format("animation '{}' channel {}", name, c);
                if (!target || !channel.sampler) fail(where + ": no target or sampler");
                if (channel.target_path == cgltf_animation_path_type_weights)
                    fail(where + ": morph target weights are not supported");
                const auto joint = m_jointSource.find(target);
                if (joint == m_jointSource.end()) {
                    if (target == m_rootParent || isAncestor(target, m_skin->joints[0]))
                        fail(std::format("{}: animates '{}', an ancestor of the skeleton (not supported)", where, nodeName(m_data, target)));
                    ++ignored; // does not move the skin (glTF ignores the mesh node's transform)
                    continue;
                }
                const cgltf_animation_sampler& sampler = *channel.sampler;
                if (sampler.interpolation != cgltf_interpolation_type_linear)
                    fail(where + ": only LINEAR interpolation is supported (STEP and CUBICSPLINE are rejected)");
                if (!sampler.input || !sampler.output || sampler.input->is_sparse || sampler.output->is_sparse)
                    fail(where + ": missing or sparse sampler data");
                if (sampler.input->count == 0 || sampler.output->count != sampler.input->count)
                    fail(where + ": key and value counts differ");
                Track& track = tracks[m_runtimeOfSource[joint->second]];
                const usize keys = sampler.input->count;
                std::vector<f32> times(keys);
                for (usize k = 0; k < keys; ++k) {
                    cgltf_accessor_read_float(sampler.input, k, &times[k], 1);
                    if (!std::isfinite(times[k])) fail(where + ": non-finite key time");
                }
                start = std::min(start, times.front());
                end = std::max(end, times.back());
                switch (channel.target_path) {
                case cgltf_animation_path_type_translation:
                case cgltf_animation_path_type_scale: {
                    const bool isScale = channel.target_path == cgltf_animation_path_type_scale;
                    auto& dst = isScale ? track.scale : track.translation;
                    if (!dst.empty()) fail(where + ": two channels drive the same property");
                    dst.resize(keys);
                    for (usize k = 0; k < keys; ++k) {
                        cgltf_float f[3]{};
                        cgltf_accessor_read_float(sampler.output, k, f, 3);
                        const Vec3 v{f[0], f[1], f[2]};
                        dst[k] = {times[k], isScale ? v : m_axes.point(v)};
                    }
                    break;
                }
                case cgltf_animation_path_type_rotation: {
                    if (!track.rotation.empty()) fail(where + ": two channels drive the same property");
                    track.rotation.resize(keys);
                    for (usize k = 0; k < keys; ++k) {
                        cgltf_float f[4]{};
                        cgltf_accessor_read_float(sampler.output, k, f, 4);
                        track.rotation[k] = {times[k], m_axes.rotation(Quat{f[0], f[1], f[2], f[3]})};
                    }
                    break;
                }
                default:
                    fail(where + ": unsupported target path");
                }
                ++kept;
            }
            if (kept == 0) fail(std::format("animation '{}' moves no joint", name));
            const f32 duration = end - start;
            if (!(duration > 0.0f)) fail(std::format("animation '{}' has zero duration", name));
            std::vector<motion::JointTrackInput> input;
            for (u32 j = 0; j < tracks.size(); ++j) {
                Track& t = tracks[j];
                if (t.translation.empty() && t.rotation.empty() && t.scale.empty()) continue;
                for (auto& k : t.translation) k.time -= start;
                for (auto& k : t.rotation) k.time -= start;
                for (auto& k : t.scale) k.time -= start;
                input.push_back({j, t.translation, t.rotation, t.scale});
            }
            motion::ClipError error{};
            std::optional<motion::AnimationClip> clip = motion::AnimationClip::build(skeleton, duration, input, &error);
            if (!clip) fail(std::format("animation '{}' rejected: {}", name, clipErrorText(error)));
            m_out.clips.push_back(SkinnedClip{name, std::move(*clip), start, kept, ignored});
        }
        for (const std::string& wanted : m_options.clips)
            if (m_out.findClip(wanted) < 0) fail(std::format("animation '{}' not found", wanted));
    }
};

} // namespace

i32 SkinnedModelData::findClip(std::string_view name) const noexcept {
    for (usize i = 0; i < clips.size(); ++i)
        if (clips[i].name == name) return static_cast<i32>(i);
    return -1;
}

i32 SkinnedModelData::findJoint(std::string_view name) const noexcept {
    for (usize i = 0; i < jointNames.size(); ++i)
        if (jointNames[i] == name) return static_cast<i32>(i);
    return -1;
}

usize SkinnedModelData::memoryBytes() const noexcept {
    usize bytes = sizeof(*this) + vertices.capacity() * sizeof(Vertex) +
                  influences.capacity() * sizeof(motion::SkinInfluence) + indices.capacity() * sizeof(u32) +
                  inverseBind.capacity() * sizeof(math::Affine3x4) + jointBounds.capacity() * sizeof(motion::SkinBounds);
    if (skeleton) bytes += skeleton->memoryBytes();
    for (const SkinnedClip& c : clips) bytes += c.clip.memoryBytes();
    for (const GltfImageData& img : images) bytes += img.rgbaPixels.capacity() * sizeof(u32);
    return bytes;
}

bool loadGltfSkinnedModel(const std::filesystem::path& path, SkinnedModelData& outData, std::string* outError,
                          const SkinnedImportOptions& options) {
    outData = SkinnedModelData{};
    const std::string pathStr = path.string();
    auto setError = [&](std::string msg) {
        AGI_LOG_ERROR("{}", msg);
        if (outError) *outError = std::move(msg);
        outData = SkinnedModelData{};
        return false;
    };
    cgltf_options cgOptions{};
    cgltf_data* data = nullptr;
    cgltf_result res = cgltf_parse_file(&cgOptions, pathStr.c_str(), &data);
    if (res != cgltf_result_success || !data)
        return setError(std::format("cgltf_parse_file failed for '{}' (code {}).", pathStr, static_cast<int>(res)));
    struct Guard { cgltf_data* p; ~Guard() { cgltf_free(p); } } guard{data};
    res = cgltf_load_buffers(&cgOptions, data, pathStr.c_str());
    if (res != cgltf_result_success)
        return setError(std::format("cgltf_load_buffers failed for '{}' (code {}).", pathStr, static_cast<int>(res)));
    res = cgltf_validate(data);
    if (res != cgltf_result_success)
        return setError(std::format("glTF '{}' failed validation (cgltf code {}).", pathStr, static_cast<int>(res)));
    try {
        outData.sourcePath = pathStr;
        Importer(data, pathStr, options, outData).run();
        readGltfImagesAndMaterials(data, path.parent_path(), pathStr, outData.images, outData.materials);
    } catch (const Failure& failure) {
        return setError(failure.message);
    }
    for (SkinnedSubmesh& sub : outData.submeshes)
        if (sub.materialIndex >= static_cast<i32>(outData.materials.size())) sub.materialIndex = -1;
    return true;
}

} // namespace agi
