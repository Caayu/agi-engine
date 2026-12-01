#include "AnimatedCharacter.hpp"

#include "agi/core/Log.hpp"
#include "agi/renderer/GraphicsDevice.hpp"
#include "agi/renderer/Texture2D.hpp"

#include <format>

namespace agi::sandbox {

namespace {

[[nodiscard]] i32 findAny(const SkinnedModelData& d, const std::vector<std::string>& names) {
    for (const std::string& n : names)
        if (const i32 j = d.findJoint(n); j >= 0) return j;
    return -1;
}

} // namespace

u64 CharacterAsset::gpuBytes() const noexcept {
    u64 bytes = m_gpu ? m_gpu->gpuBytes() : 0;
    for (const auto& t : m_textures)
        if (t) bytes += static_cast<u64>(t->width()) * t->height() * 4u;
    return bytes;
}

std::shared_ptr<const CharacterAsset> CharacterAsset::load(GraphicsDevice* device, const std::filesystem::path& path,
                                                           const CharacterAssetConfig& config, std::string* error) {
    auto fail = [&](std::string message) -> std::shared_ptr<const CharacterAsset> {
        AGI_LOG_ERROR("{}", message);
        if (error) *error = std::move(message);
        return nullptr;
    };
    auto asset = std::make_shared<CharacterAsset>();
    // Every clip of the file (directional ones and the dodge are optional);
    // the idle and the gaits must be there.
    std::string importError;
    if (!loadGltfSkinnedModel(path, asset->m_data, &importError, SkinnedImportOptions{})) return fail(importError);
    for (const std::string& name : config.gaitClips)
        if (asset->m_data.findClip(name) < 0) return fail(std::format("'{}': no clip '{}'", path.string(), name));
    if (asset->m_data.findClip(config.idleClip) < 0)
        return fail(std::format("'{}': no clip '{}'", path.string(), config.idleClip));
    const SkinnedModelData& d = asset->m_data;
    const i32 left = findAny(d, config.leftFoot), right = findAny(d, config.rightFoot);
    if (left < 0 || right < 0) return fail(std::format("'{}': no foot joints among the configured names", path.string()));

    motion::LocomotionSet& set = asset->m_set;
    set.skeleton = &*d.skeleton;
    set.idle = &d.clips[static_cast<usize>(d.findClip(config.idleClip))].clip;
    for (const std::string& name : config.gaitClips) {
        const motion::AnimationClip& clip = d.clips[static_cast<usize>(d.findClip(name))].clip;
        const motion::GaitAnalysis a = motion::analyseGait(*d.skeleton, clip, d.skeletonRoot, static_cast<u32>(left),
                                                           static_cast<u32>(right));
        asset->m_gaits.push_back({name, a});
        if (!a.ok) return fail(std::format("'{}': clip '{}' is not an in-place gait (planted foot does not slide back)",
                                           path.string(), name));
        set.gaits.push_back({&clip, a.groundSpeed, a.contactPhase, 0.0f, a.startPhase});
    }
    // Every gait must agree on where the model faces (within 20 degrees).
    {
        math::Vec3 front = math::Vec3::zero();
        for (const GaitReport& g : asset->m_gaits) front = front + g.analysis.forward;
        front = front.normalized();
        for (const GaitReport& g : asset->m_gaits)
            if (math::Vec3::dot(g.analysis.forward, front) < std::cos(20.0f * 3.14159265f / 180.0f))
                return fail(std::format("'{}': clip '{}' walks towards another front than the other gaits", path.string(), g.name));
        asset->m_modelToCharacter = math::Quat::fromAxisAngle({0, 1, 0}, -std::atan2(front.x, front.z));
        // Directional clips: where each travels from that front (+ to the right).
        const math::Vec3 rightDir = math::Vec3::cross({0, 1, 0}, front);
        for (const std::string& name : config.strafeClips) {
            const i32 c = d.findClip(name);
            if (c < 0) continue;
            const motion::AnimationClip& clip = d.clips[static_cast<usize>(c)].clip;
            const motion::GaitAnalysis a = motion::analyseGait(*d.skeleton, clip, d.skeletonRoot, static_cast<u32>(left),
                                                               static_cast<u32>(right));
            asset->m_gaits.push_back({name, a});
            if (!a.ok) return fail(std::format("'{}': clip '{}' is not an in-place gait", path.string(), name));
            const f32 angle = std::atan2(math::Vec3::dot(a.forward, rightDir), math::Vec3::dot(a.forward, front));
            set.strafeGaits.push_back({&clip, a.groundSpeed, a.contactPhase, angle, a.startPhase});
        }
    }
    std::sort(set.gaits.begin(), set.gaits.end(),
              [](const motion::GaitClip& x, const motion::GaitClip& y) { return x.groundSpeed < y.groundSpeed; });
    if (const i32 dodge = d.findClip(config.dodgeClip); dodge >= 0) set.dodge = &d.clips[static_cast<usize>(dodge)].clip;
    // Rig of the procedural layers. They work in skeleton space: the toe's
    // rest height is measured there, and the skeleton's own root transform
    // must be a plain rotation (no scale) for distances to be metres.
    {
        motion::LocomotionRig& rig = set.rig;
        rig.root = d.findJoint(config.rootJoint);
        rig.pelvis = d.findJoint(config.pelvisJoint);
        for (usize i = 0; i < 3 && i < config.spineJoints.size(); ++i) rig.spine[i] = d.findJoint(config.spineJoints[i]);
        if (config.legJoints.size() == 8)
            for (usize s = 0; s < 2; ++s) {
                rig.thigh[s] = d.findJoint(config.legJoints[s * 4 + 0]);
                rig.calf[s] = d.findJoint(config.legJoints[s * 4 + 1]);
                rig.foot[s] = d.findJoint(config.legJoints[s * 4 + 2]);
                rig.toe[s] = d.findJoint(config.legJoints[s * 4 + 3]);
            }
        const math::Affine3x4& r = d.skeletonRoot;
        f32 scaleError = 0.0f;
        for (usize i = 0; i < 3; ++i) {
            const f32 len = std::sqrt(r.m[0][i] * r.m[0][i] + r.m[1][i] * r.m[1][i] + r.m[2][i] * r.m[2][i]);
            scaleError = std::max(scaleError, std::fabs(len - 1.0f));
        }
        if (scaleError > 1.0e-3f || std::fabs(r.m[1][3]) > 1.0e-4f) {
            AGI_LOG_WARN("'{}': the skeleton's root transform scales or lifts it; foot contact is off", path.string());
            rig.thigh = {-1, -1};
        } else {
            math::Mat4 rm = math::Mat4::identity();
            for (usize i = 0; i < 3; ++i)
                for (usize k = 0; k < 3; ++k) rm.m[i][k] = r.m[i][k];
            rig.skeletonToCharacter = (asset->m_modelToCharacter * decomposeMatrixToTransform(rm).rotation).normalized();
        }
        if (rig.legs()) {
            motion::Pose bind(*d.skeleton);
            if (bind.evaluate(*d.skeleton)) {
                const auto m = bind.models();
                const auto h = [&](i32 j) { return (r * m[static_cast<usize>(j)]).m[1][3]; };
                rig.toeRestHeight = 0.5f * (h(rig.toe[0]) + h(rig.toe[1])) - d.bindBounds.min.y;
                rig.ankleRestHeight = 0.5f * (h(rig.foot[0]) + h(rig.foot[1])) - d.bindBounds.min.y;
            }
        }
        // M6: captured jumps, measured (take-off, touch-down, which foot).
        if (rig.legs() && rig.pelvis >= 0) {
            const auto measure = [&](const std::string& name, motion::JumpClip& out) {
                const i32 c = d.findClip(name);
                if (c < 0) return;
                const motion::AnimationClip& clip = d.clips[static_cast<usize>(c)].clip;
                const motion::JumpAnalysis a = motion::analyseJump(*d.skeleton, clip, d.skeletonRoot,
                                                                   static_cast<u32>(rig.toe[0]), static_cast<u32>(rig.toe[1]),
                                                                   static_cast<u32>(rig.pelvis));
                if (!a.ok) {
                    AGI_LOG_WARN("'{}': clip '{}' has no flight (both feet up); not used as a jump", path.string(), name);
                    return;
                }
                out = {&clip, a};
                AGI_LOG_INFO("AGI Motion jump '{}': take-off {:.3f} s ({} foot), touch-down {:.3f} s ({} foot), flight {:.3f} s, "
                             "pelvis {:.2f} -> {:.2f} m, clip {:.2f} s",
                             name, a.takeoff, a.takeoffFoot == 0 ? "left" : "right", a.touchdown,
                             a.landingFoot == 0 ? "left" : "right", a.touchdown - a.takeoff, a.pelvisTakeoff,
                             a.pelvisTouchdown, clip.duration());
            };
            measure(config.jumpStandClip, set.jumpStand);
            for (const std::string& name : config.jumpRunClips) {
                motion::JumpClip j{};
                measure(name, j);
                if (j.valid() && !set.jumpRun[j.at.takeoffFoot].valid()) set.jumpRun[j.at.takeoffFoot] = j;
            }
        }
    }
    if (!config.proceduralLayers) {
        set.footLock = false;
        set.leanPerAccel = 0.0f;
        set.maxWarp = 0.0f;
    }
    set.finalize();
    if (!set.valid()) return fail(std::format("'{}': gaits must have distinct, increasing ground speeds", path.string()));

    // Standing height of the mesh as bound (for scaling checks and the HUD).
    asset->m_height = d.bindBounds.max.y - d.bindBounds.min.y;

    // Materials: the static importer's conversion (cut-out for MASK/BLEND or double-sided).
    std::vector<std::shared_ptr<Texture2D>> textures(d.images.size());
    if (device) {
        for (usize i = 0; i < d.images.size(); ++i) {
            const GltfImageData& img = d.images[i];
            if (img.width == 0 || img.rgbaPixels.empty()) continue;
            auto tex = std::make_shared<Texture2D>();
            if (!tex->createRGBA8(*device, img.width, img.height, img.rgbaPixels.data()))
                return fail(std::format("'{}': texture '{}' upload failed", path.string(), img.name));
            textures[i] = std::move(tex);
        }
    }
    for (const SkinnedSubmesh& sub : d.submeshes) {
        Material m{};
        if (sub.materialIndex >= 0) {
            const GltfMaterialData& src = d.materials[static_cast<usize>(sub.materialIndex)];
            m.baseColor = src.baseColor;
            m.uvScale = src.uvScale;
            m.specularStrength = src.specularStrength;
            m.shininess = src.shininess;
            m.alphaCutout = src.alphaMask || src.doubleSided;
            if (src.baseColorImageIndex >= 0 && static_cast<usize>(src.baseColorImageIndex) < textures.size())
                m.albedoTexture = textures[static_cast<usize>(src.baseColorImageIndex)];
        }
        asset->m_materials.push_back(std::move(m));
    }
    asset->m_textures = std::move(textures);

    if (device) {
        std::vector<SkinnedMeshRange> ranges;
        for (const SkinnedSubmesh& s : d.submeshes) ranges.push_back({s.firstIndex, s.indexCount});
        asset->m_gpu = std::make_unique<SkinnedMesh>();
        if (!asset->m_gpu->upload(*device, d.vertices, d.influences, d.indices, ranges,
                                  static_cast<u32>(d.skeleton->size())))
            return fail(std::format("'{}': GPU upload failed", path.string()));
    }
    return asset;
}

AnimatedCharacter::AnimatedCharacter(std::shared_ptr<const CharacterAsset> asset, GraphicsDevice* device)
    : m_asset(std::move(asset)), m_animator(m_asset->locomotion()), m_palette(m_asset->data().skeleton->size()) {
    if (device && m_asset->gpuMesh()) {
        m_instance = std::make_unique<SkinnedMeshInstance>();
        if (!m_instance->create(*device, *m_asset->gpuMesh())) m_instance.reset();
    }
}

usize AnimatedCharacter::cpuBytes() const noexcept {
    return sizeof(*this) + m_animator.memoryBytes() + m_palette.capacity() * sizeof(math::Affine3x4);
}

bool AnimatedCharacter::update(const motion::AnimatorInput& input) noexcept {
    const SkinnedModelData& d = m_asset->data();
    if (!m_animator.update(input) && m_paletteValid) return false; // keep last frame's palette
    motion::SkinBounds bounds;
    if (!m_animator.pose().modelsValid() ||
        !motion::buildSkinningPalette(*d.skeleton, m_animator.pose(), d.skeletonRoot, d.inverseBind, m_palette,
                                      d.jointBounds, &bounds))
        return false;
    m_bounds = bounds;
    m_paletteValid = true;
    return true;
}

SkinnedDraw AnimatedCharacter::draw(const Transform& world, SkinningPath path, bool castsShadow) {
    SkinnedDraw d{};
    const SkinnedModelData& data = m_asset->data();
    d.mesh = m_asset->gpuMesh();
    d.instance = m_instance.get();
    d.palette = m_palette;
    d.cpuBindVertices = data.vertices;
    d.cpuInfluences = data.influences;
    d.materials = m_asset->materials();
    d.transform = world;
    d.transform.rotation = (world.rotation * m_asset->modelToCharacter()).normalized();
    d.modelBounds = AABB{m_bounds.min, m_bounds.max};
    d.path = path;
    d.castsShadow = castsShadow;
    d.visible = m_paletteValid && d.mesh != nullptr;
    return d;
}

} // namespace agi::sandbox
