#include "AnimatedCharacter.hpp"

#include "agi/core/Log.hpp"
#include "agi/renderer/GraphicsDevice.hpp"
#include "agi/renderer/Texture2D.hpp"

#include <format>
#include <fstream>
#include <sstream>

namespace agi::sandbox {

namespace {

[[nodiscard]] i32 findAny(const SkinnedModelData& d, const std::vector<std::string>& names) {
    for (const std::string& n : names)
        if (const i32 j = d.findJoint(n); j >= 0) return j;
    return -1;
}

// Weights of a joint's subtree (itself included): 1 inside, 0 elsewhere.
void markSubtree(const motion::Skeleton& sk, i32 root, f32 weight, std::vector<f32>& w) {
    if (root < 0) return;
    const auto parents = sk.parents();
    // Parents come before children (runtime order): one pass.
    std::vector<u8> inside(sk.size(), 0);
    inside[static_cast<usize>(root)] = 1;
    for (usize j = 0; j < sk.size(); ++j)
        if (parents[j] != motion::kNoParent && inside[parents[j]]) inside[j] = 1;
    for (usize j = 0; j < sk.size(); ++j)
        if (inside[j]) w[j] = std::max(w[j], weight);
}

// The regions of the body a manifest may name, as masks.
struct Regions {
    const motion::JointMask* upper{nullptr};
    const motion::JointMask* arms{nullptr};
    const motion::JointMask* offArm{nullptr};
    const motion::JointMask* torso{nullptr};
    const motion::JointMask* fingers{nullptr};
    const motion::JointMask* hand{nullptr};
    const motion::JointMask* full{nullptr};
    [[nodiscard]] const motion::JointMask* of(std::string_view name) const noexcept {
        if (name == "arms") return arms;
        if (name == "off_arm") return offArm;
        if (name == "torso") return torso;
        if (name == "upper_body") return upper;
        if (name == "dominant_hand") return hand;
        if (name == "full_body") return full;
        return nullptr;
    }
};

// M7: masks, the dominant hand and sockets. Load time (allocates).
void buildEquipment(const SkinnedModelData& d, const CharacterAssetConfig& config, const motion::LocomotionRig& rig,
                    motion::ActionSet& set, std::vector<motion::JointMask>& masks,
                    std::vector<std::pair<std::string, motion::Socket>>& sockets, Regions& regions) {
    const motion::Skeleton& sk = *d.skeleton;
    set = {};
    set.skeleton = &sk;
    masks.clear();
    masks.reserve(10); // pointers are taken below: no reallocation after this
    const auto addMask = [&](const std::vector<f32>& w) -> const motion::JointMask* {
        auto m = motion::JointMask::build(sk, w);
        if (!m) return nullptr;
        masks.push_back(std::move(*m));
        return &masks.back();
    };
    // Regions.
    std::vector<f32> upper(sk.size(), 0.0f), arms(sk.size(), 0.0f), torso(sk.size(), 0.0f), fingers(sk.size(), 0.0f);
    markSubtree(sk, d.findJoint(config.upperBodyRoot), 1.0f, upper);
    for (const std::string& a : config.armRoots) markSubtree(sk, d.findJoint(a), 1.0f, arms);
    for (const std::string& t : config.torsoJoints)
        if (const i32 j = d.findJoint(t); j >= 0) torso[static_cast<usize>(j)] = 1.0f;
    const i32 handRoot = d.findJoint(config.dominantHandRoot);
    markSubtree(sk, handRoot, 1.0f, fingers);
    if (handRoot >= 0) fingers[static_cast<usize>(handRoot)] = 0.0f; // the fingers, not the wrist
    std::vector<f32> wholeHand(sk.size(), 0.0f), full(sk.size(), 1.0f), offArm(sk.size(), 0.0f);
    markSubtree(sk, handRoot, 1.0f, wholeHand);
    markSubtree(sk, d.findJoint(config.offArmRoot), 1.0f, offArm);
    set.fadeMask = addMask(upper);
    set.fingerMask = addMask(fingers);
    regions.upper = set.fadeMask;
    regions.arms = addMask(arms);
    regions.offArm = addMask(offArm);
    regions.torso = addMask(torso);
    regions.fingers = set.fingerMask;
    regions.hand = addMask(wholeHand);
    regions.full = addMask(full);
    // The dominant hand.
    if (config.handJoints.size() == 4 && config.handMeasure.size() == 4) {
        motion::HandRig& hand = set.hand;
        hand.clavicle = d.findJoint(config.handJoints[0]);
        hand.upper = d.findJoint(config.handJoints[1]);
        hand.lower = d.findJoint(config.handJoints[2]);
        hand.hand = d.findJoint(config.handJoints[3]);
        const motion::HandMeasureJoints m{d.findJoint(config.handMeasure[0]), d.findJoint(config.handMeasure[1]),
                                          d.findJoint(config.handMeasure[2]), d.findJoint(config.handMeasure[3])};
        hand.elbowHint = rig.skeletonToCharacter.conjugate().rotate(config.elbowHint.normalized());
        if (config.gripFingers.size() == 12)
            for (usize f = 0; f < 4; ++f)
                for (usize k = 0; k < 3; ++k) hand.fingers[f][k] = d.findJoint(config.gripFingers[f * 3 + k]);
        motion::Pose bind(sk);
        if (!hand.valid() || !bind.evaluate(sk) || !motion::measureHandHold(sk, bind, m, hand)) {
            AGI_LOG_WARN("AGI Motion: the dominant hand's joints are missing or degenerate; nothing is held");
            hand = {};
        }
    }
    if (const i32 g = d.findClip(config.gripClip); g >= 0 && set.hand.valid()) {
        set.gripClip = &d.clips[static_cast<usize>(g)].clip;
        set.gripClipTime = config.gripClipTime;
    }
    // Sockets: from the character's frame at the bind pose into the joint's frame.
    sockets.clear();
    motion::Pose bind(sk);
    if (bind.evaluate(sk)) {
        const math::Quat c2s = rig.skeletonToCharacter.conjugate();
        for (const CharacterAssetConfig::SocketSpec& spec : config.sockets) {
            const i32 j = d.findJoint(spec.joint);
            if (j < 0) {
                AGI_LOG_WARN("AGI Motion: socket '{}' names no joint '{}'", spec.name, spec.joint);
                continue;
            }
            const math::Affine3x4& m = bind.models()[static_cast<usize>(j)];
            const math::Vec3 jointAt{m.m[0][3], m.m[1][3], m.m[2][3]};
            const math::Quat jointRot = motion::jointModelRotation(sk, bind, static_cast<u32>(j));
            const math::Vec3 origin = jointAt + c2s.rotate(spec.position);
            // Equipment frame in skeleton space: +Z the axis, +X the across.
            const math::Vec3 z = c2s.rotate(spec.axis).normalized();
            math::Vec3 x = c2s.rotate(spec.across);
            x = (x - z * math::Vec3::dot(x, z)).normalized();
            const math::Vec3 y = math::Vec3::cross(z, x);
            math::Mat4 rm = math::Mat4::identity();
            rm.m[0][0] = x.x; rm.m[0][1] = y.x; rm.m[0][2] = z.x;
            rm.m[1][0] = x.y; rm.m[1][1] = y.y; rm.m[1][2] = z.y;
            rm.m[2][0] = x.z; rm.m[2][1] = y.z; rm.m[2][2] = z.z;
            const math::Quat frame = decomposeMatrixToTransform(rm).rotation;
            motion::Socket s{};
            s.joint = j;
            s.position = jointRot.conjugate().rotate(origin - jointAt);
            s.rotation = (jointRot.conjugate() * frame).normalized();
            sockets.emplace_back(spec.name, s);
        }
    }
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
    set.finalize();
    if (!set.valid()) return fail(std::format("'{}': gaits must have distinct, increasing ground speeds", path.string()));
    // M7: equipment and actions (the hand, the masks, the sockets).
    {
        const math::Affine3x4& r = d.skeletonRoot;
        math::Mat4 rm = math::Mat4::identity();
        for (usize i = 0; i < 3; ++i)
            for (usize k = 0; k < 3; ++k) rm.m[i][k] = r.m[i][k];
        asset->m_rootRotation = decomposeMatrixToTransform(rm).rotation;
        Regions regions{};
        buildEquipment(d, config, set.rig, asset->m_actions, asset->m_masks, asset->m_sockets, regions);
        // The actions the asset's manifest declares, each checked against the
        // asset (the clip exists, has the duration it was written for, was made
        // on this rig, its windows fit it). A manifest that does not fit is
        // refused whole, with the reason: the body then shows no action.
        const std::filesystem::path manifest =
            config.actionsPath.empty() ? std::filesystem::path(path).replace_extension(".actions") : config.actionsPath;
        std::error_code ec;
        if (std::filesystem::exists(manifest, ec)) {
            std::ifstream in(manifest, std::ios::binary);
            std::stringstream text;
            text << in.rdbuf();
            std::vector<motion::ActionClipSpec> specs;
            std::string why;
            bool ok = motion::parseActionManifest(text.str(), specs, &why);
            std::vector<motion::ActionClip> clips;
            for (const motion::ActionClipSpec& s : specs) {
                if (!ok) break;
                const i32 c = d.findClip(s.clip);
                const auto refuse = [&](std::string reason) {
                    why = std::format("action '{}' (line {}): {}", s.action, s.line, reason);
                    ok = false;
                };
                if (c < 0) { refuse(std::format("no clip '{}' in the asset", s.clip)); break; }
                const motion::AnimationClip& clip = d.clips[static_cast<usize>(c)].clip;
                if (s.rig != config.rigName) { refuse(std::format("authored on rig '{}', the asset is '{}'", s.rig, config.rigName)); break; }
                if (std::fabs(s.duration - clip.duration()) > 0.02f) {
                    refuse(std::format("written for {:.3f} s, the clip lasts {:.3f} s (the clip changed)", s.duration, clip.duration()));
                    break;
                }
                if (s.facing != "model") { refuse("facing must be 'model' (the asset's measured front)"); break; }
                if (s.grip != "dominant" && s.grip != "none") { refuse("grip dominant | none"); break; }
                motion::ActionClip a{};
                a.clip = &clip;
                a.windows = s.windows;
                a.overrideMask = regions.of(s.overrideRegion);
                a.additiveMask = regions.of(s.additiveRegion);
                a.referenceTime = s.referenceTime;
                a.additiveWeight = s.additiveWeight;
                if (!s.referenceClip.empty()) {
                    const i32 rc = d.findClip(s.referenceClip);
                    if (rc < 0) { refuse(std::format("no reference clip '{}'", s.referenceClip)); break; }
                    a.referenceClip = &d.clips[static_cast<usize>(rc)].clip;
                }
                a.holdRate = s.holdRate;
                for (const motion::ClipWindow& w : a.windows)
                    if (w.valid() && w.end > clip.duration() + 1.0e-4f) { refuse("a window ends after the clip"); break; }
                if (!ok) break;
                clips.push_back(a);
            }
            if (ok) {
                asset->m_actions.actions = std::move(clips);
                asset->m_actionSpecs = std::move(specs);
                for (const motion::ActionClipSpec& s : asset->m_actionSpecs) asset->m_actionNames.push_back(s.action);
            } else {
                asset->m_actionsError = std::format("'{}': {}", manifest.string(), why);
                AGI_LOG_ERROR("AGI Motion: actions refused: {}", asset->m_actionsError);
            }
        }
        if (!asset->m_actions.finalize())
            return fail(std::format("'{}': the actions do not fit the skeleton (clips, windows or masks)", path.string()));
        AGI_LOG_INFO("AGI Motion equipment: hand {}, hold {:.3f} m from the wrist, grip clip {}, {} socket(s), {} action(s)",
                     asset->m_actions.hand.valid() ? "ok" : "none", asset->m_actions.hand.holdPoint.length(),
                     asset->m_actions.gripClip ? config.gripClip : std::string("none"), asset->m_sockets.size(),
                     asset->m_actions.actions.size());
    }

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

u16 CharacterAsset::actionIndex(std::string_view name) const noexcept {
    for (usize i = 0; i < m_actionNames.size(); ++i)
        if (m_actionNames[i] == name) return static_cast<u16>(i);
    return motion::kNoAction;
}

u16 CharacterAsset::actionIndex(std::string_view name, std::string_view equipment) const noexcept {
    u16 any = motion::kNoAction;
    for (usize i = 0; i < m_actionSpecs.size(); ++i) {
        if (m_actionSpecs[i].action != name) continue;
        if (m_actionSpecs[i].equipment == equipment) return static_cast<u16>(i);
        if (m_actionSpecs[i].equipment == "any" && any == motion::kNoAction) any = static_cast<u16>(i);
    }
    return any;
}

const motion::Socket* CharacterAsset::socket(std::string_view name) const noexcept {
    for (const auto& [n, s] : m_sockets)
        if (n == name) return &s;
    return nullptr;
}

AnimatedCharacter::AnimatedCharacter(std::shared_ptr<const CharacterAsset> asset, GraphicsDevice* device)
    : m_asset(std::move(asset)), m_animator(m_asset->locomotion(), &m_asset->actions()),
      m_palette(m_asset->data().skeleton->size()) {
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
