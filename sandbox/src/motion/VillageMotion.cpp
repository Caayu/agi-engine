#include "VillageMotion.hpp"

#include "agi/core/Log.hpp"

#include <chrono>
#include <cmath>
#include <format>
#include <limits>

namespace agi::sandbox {

namespace {

using Clock = std::chrono::steady_clock;

[[nodiscard]] f64 microsSince(Clock::time_point t0) {
    return std::chrono::duration<f64, std::micro>(Clock::now() - t0).count();
}

// Rotation whose +Y is `up` and whose +Z is `forward` projected off `up`.
[[nodiscard]] math::Quat frameRotation(math::Vec3 up, math::Vec3 forward) {
    up = up.normalized();
    forward = forward - up * math::Vec3::dot(forward, up);
    if (forward.lengthSquared() < 1.0e-8f) forward = std::fabs(up.z) < 0.9f ? math::Vec3{0, 0, 1} : math::Vec3{1, 0, 0};
    forward = forward.normalized();
    const math::Vec3 right = math::Vec3::cross(up, forward);
    math::Mat4 m = math::Mat4::identity();
    m.m[0][0] = right.x; m.m[0][1] = up.x; m.m[0][2] = forward.x;
    m.m[1][0] = right.y; m.m[1][1] = up.y; m.m[1][2] = forward.y;
    m.m[2][0] = right.z; m.m[2][1] = up.z; m.m[2][2] = forward.z;
    return decomposeMatrixToTransform(m).rotation;
}

[[nodiscard]] f32 groundAt(const PhysicsWorld& physics, const QueryFilter& filter, math::Vec3 p, f32 fallback) {
    const RaycastHit hit = physics.raycast(p + math::Vec3{0, 4, 0}, {0, -1, 0}, 12.0f, filter);
    return hit.hit ? hit.point.y : fallback;
}

} // namespace

const char* playerActionName(PlayerAction action) noexcept {
    switch (action) {
        case PlayerAction::None: return "none";
        case PlayerAction::LightAttack: return "light_attack";
        case PlayerAction::HeavyAttack: return "heavy_attack";
        case PlayerAction::ArcaneAttack: return "arcane_attack";
        case PlayerAction::Guard: return "guard";
        case PlayerAction::CastRelease: return "cast_release";
        case PlayerAction::CastSustain: return "cast_sustain";
        case PlayerAction::Count: break;
    }
    return "?";
}

math::Quat VillageMotion::skeletonToWorldRotation() const noexcept {
    return (m_playerWorld.rotation * m_asset->modelToCharacter() * m_asset->skeletonRootRotation()).normalized();
}

math::Vec3 VillageMotion::skeletonToWorld(const math::Vec3& p) const noexcept {
    const math::Quat r = (m_playerWorld.rotation * m_asset->modelToCharacter()).normalized();
    return m_playerWorld.position + r.rotate(m_asset->data().skeletonRoot.transformPoint(p));
}

math::Vec3 VillageMotion::worldToSkeleton(const math::Vec3& p) const noexcept {
    const math::Quat r = (m_playerWorld.rotation * m_asset->modelToCharacter()).normalized();
    const math::Vec3 model = r.conjugate().rotate(p - m_playerWorld.position);
    const math::Affine3x4& root = m_asset->data().skeletonRoot;
    // A plain rotation and a translation (checked at load): its inverse.
    const math::Vec3 t{root.m[0][3], root.m[1][3], root.m[2][3]};
    return m_asset->skeletonRootRotation().conjugate().rotate(model - t);
}

f32 VillageMotion::GroundProbe::groundHeight(const math::Vec3& skeletonPoint) const noexcept {
    if (!physics) return std::numeric_limits<f32>::quiet_NaN();
    const math::Vec3 world = feet + rotation.rotate(skeletonRoot.transformPoint(skeletonPoint));
    // From above the point (over the highest step a foot may meet) straight down.
    const math::Vec3 above = world - up * math::Vec3::dot(world - feet, up) + up * 0.6f;
    const RaycastHit hit = physics->raycast(above, up * -1.0f, 1.2f, filter);
    if (!hit.hit || math::Vec3::dot(hit.normal, up) <= 0.5f) return std::numeric_limits<f32>::quiet_NaN();
    return math::Vec3::dot(hit.point - feet, up);
}

bool VillageMotion::load(GraphicsDevice& device, const VillageMotionOptions& options, std::string* error) {
    return loadWith(&device, options, error);
}

bool VillageMotion::loadHeadless(const VillageMotionOptions& options, std::string* error) {
    VillageMotionOptions o = options;
    o.path = SkinningPath::Cpu;
    return loadWith(nullptr, o, error);
}

bool VillageMotion::playerJointWorld(u32 joint, math::Vec3& out) const noexcept {
    if (!m_player || !m_player->animator().pose().modelsValid()) return false;
    const auto models = m_player->animator().pose().models();
    if (joint >= models.size()) return false;
    const math::Affine3x4 m = m_asset->data().skeletonRoot * models[joint];
    const math::Quat r = (m_playerWorld.rotation * m_asset->modelToCharacter()).normalized();
    out = m_playerWorld.position + r.rotate(math::Vec3{m.m[0][3], m.m[1][3], m.m[2][3]});
    return true;
}

bool VillageMotion::loadWith(GraphicsDevice* device, const VillageMotionOptions& options, std::string* error) {
    m_options = options;
    m_device = device;
    if (!options.enabled) return false;
    const auto t0 = Clock::now();
    CharacterAssetConfig config{};
    config.actionsPath = options.actionsPath;
    m_asset = CharacterAsset::load(device, options.characterPath, config, error);
    if (!m_asset) return false;
    m_player = std::make_unique<AnimatedCharacter>(m_asset, device);

    m_toe[0] = m_asset->locomotion().rig.toe[0];
    m_toe[1] = m_asset->locomotion().rig.toe[1];
    if (m_options.path == SkinningPath::Gpu && !m_player->gpuReady()) m_options.path = SkinningPath::Cpu;
    const SkinnedModelData& d = m_asset->data();
    AGI_LOG_INFO("AGI Motion: '{}' {} joints, {} vertices, {} triangles, {} submeshes, {} clips, height {:.2f} m, "
                 "{:.0f} ms to load; CPU {} KB, GPU {} KB shared + {} KB per character",
                 options.characterPath.string(), d.skeleton->size(), d.vertices.size(), d.indices.size() / 3,
                 d.submeshes.size(), d.clips.size(), m_asset->height(), microsSince(t0) / 1000.0,
                 d.memoryBytes() / 1024, m_asset->gpuBytes() / 1024,
                 d.vertices.size() * sizeof(Vertex) / 1024);
    for (const GaitReport& g : m_asset->gaits())
        AGI_LOG_INFO("AGI Motion gait '{}': ground {:.2f} m/s, stride {:.2f} m per cycle, contact phase {:.2f}, foot lift {:.2f} m, "
                     "front ({:.2f}, {:.2f}), agreement {:.2f}",
                     g.name, g.analysis.groundSpeed, g.analysis.strideLength, g.analysis.contactPhase, g.analysis.footLift,
                     g.analysis.forward.x, g.analysis.forward.z, g.analysis.forwardAgreement);
    return true;
}

void VillageMotion::placeShowcase(const PhysicsWorld& physics, const QueryFilter& ground, const math::Vec3& centre) {
    m_walkers.clear();
    if (!m_asset || !m_options.showcase) return;
    // One standing, then one per gait on its own circle (the gait's own speed:
    // the feet plant exactly), all sharing the asset.
    const auto& gaits = m_asset->locomotion().gaits;
    Walker idle{};
    idle.character = std::make_unique<AnimatedCharacter>(m_asset, m_device);
    idle.centre = centre + math::Vec3{-2.5f, 0, -4.0f};
    idle.yaw = 3.14159265f; // facing the arrival
    m_walkers.push_back(std::move(idle));
    f32 radius = 3.0f;
    for (usize g = 0; g < gaits.size(); ++g) {
        Walker w{};
        w.character = std::make_unique<AnimatedCharacter>(m_asset, m_device);
        w.centre = centre;
        w.radius = radius;
        w.speed = gaits[g].groundSpeed;
        w.angle = 1.3f * static_cast<f32>(g);
        m_walkers.push_back(std::move(w));
        radius += 2.2f;
    }
    // GPU instances, made once here (never per frame).
    (void)physics;
    (void)ground;
}

void VillageMotion::beginFrame() noexcept {
    m_stats = {};
    m_draws.clear(); // capacity kept
}

bool VillageMotion::updatePlayer(const PlayerMotionState& s) {
    m_playerVisible = false;
    if (!m_player) return false;
    const auto t0 = Clock::now();
    const math::Vec3 up = s.up.lengthSquared() > 0.0f ? s.up.normalized() : math::Vec3{0, 1, 0};
    const math::Vec3 horizontal = s.velocity - up * math::Vec3::dot(s.velocity, up);
    const f32 speed = horizontal.length();
    m_playerSpeed = speed;
    // Facing: where the sword aims while it acts; otherwise where the body
    // goes (free locomotion), and where it last went when it stops. A visual
    // turn only: the controller's facing and aim are untouched.
    // A dodge keeps the facing it began with (a backstep is not a turn), and a
    // moment after it while the exit speed dies.
    math::Vec3 wanted = m_playerForward;
    if (s.dodging) m_holdFacing = 0.15f;
    else m_holdFacing = std::max(0.0f, m_holdFacing - s.dt);
    if (s.combat) wanted = s.aim.lengthSquared() > 1.0e-8f ? s.aim : s.bodyFacing.rotate({0, 0, 1});
    else if (s.dodging || m_holdFacing > 0.0f) wanted = m_playerForward;
    else if (speed > 0.35f) wanted = horizontal * (1.0f / speed);
    wanted = wanted - up * math::Vec3::dot(wanted, up);
    // The facing of the last frame, kept on the plane of the current up.
    m_playerForward = m_playerForward - up * math::Vec3::dot(m_playerForward, up);
    if (m_playerForward.lengthSquared() < 1.0e-8f) m_playerForward = math::Vec3::cross(up, {1, 0, 0});
    m_playerForward = m_playerForward.normalized();
    const math::Vec3 before = m_playerForward;
    if (wanted.lengthSquared() > 1.0e-8f && s.dt > 0.0f) {
        wanted = wanted.normalized();
        // Visual turn only (the controller's facing and aim are untouched, the
        // input is never delayed): a critically damped turn bounded in rate,
        // about 0.25 s for a half turn, the same way round once begun.
        f32 error = std::atan2(math::Vec3::dot(math::Vec3::cross(m_playerForward, wanted), up),
                               math::Vec3::dot(m_playerForward, wanted));
        if (std::fabs(error) > 2.9f && m_turnRate != 0.0f && (error > 0.0f) != (m_turnRate > 0.0f))
            error -= std::copysign(6.2831853f, error);
        constexpr f32 kOmega = 20.0f, kMaxRate = 16.0f;
        f32 left = s.dt, turned = 0.0f;
        while (left > 0.0f) {
            const f32 h = std::min(left, 1.0f / 240.0f);
            m_turnRate += (kOmega * kOmega * (error - turned) - 2.0f * kOmega * m_turnRate) * h;
            m_turnRate = std::clamp(m_turnRate, -kMaxRate, kMaxRate);
            turned += m_turnRate * h;
            left -= h;
        }
        m_playerForward = math::Quat::fromAxisAngle(up, turned).rotate(m_playerForward);
        m_playerForward = (m_playerForward - up * math::Vec3::dot(m_playerForward, up)).normalized();
    }
    // In the body's frame: where it goes, how it accelerates, how it turned.
    const math::Vec3 right = math::Vec3::cross(up, m_playerForward);
    motion::AnimatorInput in{};
    in.dt = s.dt;
    in.speed = speed;
    in.grounded = s.grounded;
    in.dodging = s.dodging;
    in.dodgeProgress = s.dodgeProgress;
    in.strafe = s.combat || s.dodging || m_holdFacing > 0.0f;
    in.moveAngle = speed > 1.0e-3f ? std::atan2(math::Vec3::dot(horizontal, right), math::Vec3::dot(horizontal, m_playerForward)) : 0.0f;
    if (m_havePrevious && s.dt > 0.0f && !s.teleported) {
        const math::Vec3 accel = (horizontal - (m_previousVelocity - up * math::Vec3::dot(m_previousVelocity, up))) * (1.0f / s.dt);
        in.accelForward = std::clamp(math::Vec3::dot(accel, m_playerForward), -60.0f, 60.0f);
        in.accelRight = std::clamp(math::Vec3::dot(accel, right), -60.0f, 60.0f);
    }
    if (s.dt > 0.0f) {
        m_previousVelocity = s.velocity;
        m_havePrevious = true;
    }
    in.yawDelta = std::atan2(math::Vec3::dot(math::Vec3::cross(before, m_playerForward), up), math::Vec3::dot(before, m_playerForward));
    in.resetContact = s.teleported;
    // Air: the controller's speed along up and its events.
    in.verticalSpeed = math::Vec3::dot(s.velocity, up);
    in.jumped = s.jumped;
    in.landed = s.landed;
    in.landingSpeed = s.landingSpeed;
    // Where the body is drawn this frame (known before the pose: the feet, the
    // up, the visual facing): the ground under each foot is asked there.
    m_playerWorld.position = s.feet;
    m_playerWorld.rotation = frameRotation(up, m_playerForward);
    m_playerWorld.scale = math::Vec3::one();
    in.groundLeft = in.groundRight = 0.0f;
    if (s.physics) {
        m_groundProbe.physics = s.physics;
        m_groundProbe.filter = s.groundFilter;
        m_groundProbe.feet = s.feet;
        m_groundProbe.up = up;
        m_groundProbe.rotation = (m_playerWorld.rotation * m_asset->modelToCharacter()).normalized();
        m_groundProbe.skeletonRoot = m_asset->data().skeletonRoot;
        in.ground = &m_groundProbe;
    }
    // M7: what the hand holds (the solid sword as drawn), in skeleton space.
    m_grip = {};
    if (s.held.active) {
        m_grip.active = true;
        m_grip.origin = worldToSkeleton(s.held.guard);
        m_grip.axis = skeletonToWorldRotation().conjugate().rotate(s.held.axis).normalized();
        m_grip.holdNominal = s.held.holdNominal;
        m_grip.holdMin = s.held.holdMin;
        m_grip.holdMax = s.held.holdMax;
        m_grip.handleRadius = s.held.handleRadius;
    }
    in.grip = &m_grip;
    // M7: the action, by meaning, as the asset knows it.
    m_action = {};
    m_action.action = s.action.action == PlayerAction::None ? motion::kNoAction
                                                             : m_asset->actionIndex(playerActionName(s.action.action), s.equipment);
    m_action.phase = s.action.phase;
    m_action.progress = s.action.progress;
    m_action.phaseTime = s.action.phaseTime;
    m_action.instance = s.action.instance;
    in.action = &m_action;
    if (!m_player->update(in)) ++m_stats.failures;
    m_playerVisible = s.visible;
    // M7: the equipment as the body shows it.
    m_equipment = {};
    m_equipment.drawn = s.visible;
    m_equipment.grip = m_player->animator().debug().grip;
    if (m_equipment.grip.state != motion::GripState::None)
        m_equipment.heldRotation = (skeletonToWorldRotation() * m_equipment.grip.held.rotation).normalized();
    if (s.stowed) {
        motion::EquipmentFrame f{};
        if (const motion::Socket* socket = m_asset->socket(s.stowSocket);
            socket && motion::socketFrame(m_player->animator().pose(), *socket, f)) {
            m_equipment.stowed = true;
            m_equipment.stowOrigin = skeletonToWorld(f.origin);
            m_equipment.stowRotation = (skeletonToWorldRotation() * f.rotation).normalized();
        }
    }
    m_stats.animateUs += microsSince(t0);
    ++m_stats.characters;
    if (m_playerVisible) m_draws.push_back(m_player->draw(m_playerWorld, m_options.path));
    return s.visible;
}

void VillageMotion::updateShowcase(f32 dt, const PhysicsWorld& physics, const QueryFilter& ground) {
    if (m_walkers.empty()) return;
    const auto t0 = Clock::now();
    for (Walker& w : m_walkers) {
        math::Vec3 p = w.centre;
        f32 yaw = w.yaw;
        if (w.radius > 0.0f) {
            w.angle += dt * w.speed / w.radius;
            if (w.angle > 6.2831853f) w.angle -= 6.2831853f;
            p = w.centre + math::Vec3{std::cos(w.angle) * w.radius, 0, std::sin(w.angle) * w.radius};
            // Counter-clockwise seen from above: the tangent is the derivative.
            const math::Vec3 tangent{-std::sin(w.angle), 0, std::cos(w.angle)};
            yaw = std::atan2(tangent.x, tangent.z);
        }
        p.y = groundAt(physics, ground, p, w.centre.y);
        motion::AnimatorInput in{};
        in.dt = dt;
        in.speed = w.speed;
        if (!w.character->update(in)) ++m_stats.failures;
        w.world.position = p;
        w.world.rotation = math::Quat::fromAxisAngle({0, 1, 0}, yaw);
        ++m_stats.characters;
    }
    m_stats.animateUs += microsSince(t0);
    for (Walker& w : m_walkers)
        m_draws.push_back(w.character->draw(w.world, w.character->gpuReady() ? m_options.path : SkinningPath::Cpu));
}

std::span<const SkinnedDraw> VillageMotion::draws() { return m_draws; }

std::string VillageMotion::describe() const {
    if (!m_player) return "AGI Motion: desligado (cápsula)";
    const motion::AnimatorDebug& dbg = m_player->animator().debug();
    const auto& gaits = m_asset->gaits();
    const char* stateName = dbg.state == motion::AnimatorState::Dodge ? "esquiva" : "locomoção";
    return std::format("AGI Motion: {} | {:.2f} m/s | idle {:.0f}% | {} {:.0f}% / {} | fase {:.2f} | taxa {:.2f} | {} personagens, "
                       "animação {:.0f} µs | skinning {} | falhas {}",
                       stateName, m_playerSpeed, 100.0f * dbg.idleWeight,
                       dbg.gaitA < gaits.size() ? gaits[dbg.gaitA].name : "?", 100.0f * (1.0f - dbg.gaitBlend),
                       dbg.gaitB < gaits.size() ? gaits[dbg.gaitB].name : "?", dbg.phase, dbg.rate, m_stats.characters,
                       m_stats.animateUs, m_options.path == SkinningPath::Gpu ? "GPU" : "CPU", m_stats.failures) +
           // M7: the hand on the solid sword, and the action shown.
           std::format("\nAGI Motion M7: mão {} (falta {:.3f} m, cotovelo {:.0f}°, clavícula {:.0f}°) | ação {} {} {:.2f} s | "
                       "desvanecendo {:.0f}% | trocas {}",
                       motion::gripStateName(m_equipment.grip.state), m_equipment.grip.shortfall, m_equipment.grip.elbow * 57.2958f,
                       m_equipment.grip.clavicle * 57.2958f,
                       dbg.action == motion::kNoAction ? "nenhuma" : std::format("#{}", dbg.action), motion::actionPhaseName(dbg.actionPhase),
                       dbg.actionTime, 100.0f * dbg.upperFade, dbg.actionChanges);
}

} // namespace agi::sandbox
