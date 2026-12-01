#include "VillageMotion.hpp"

#include "agi/core/Log.hpp"

#include <chrono>
#include <cmath>
#include <format>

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

bool VillageMotion::load(GraphicsDevice& device, const VillageMotionOptions& options, std::string* error) {
    m_options = options;
    m_device = &device;
    if (!options.enabled) return false;
    const auto t0 = Clock::now();
    m_asset = CharacterAsset::load(&device, options.characterPath, CharacterAssetConfig{}, error);
    if (!m_asset) return false;
    m_player = std::make_unique<AnimatedCharacter>(m_asset, &device);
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
    math::Vec3 wanted = m_playerForward;
    if (s.combat) wanted = s.bodyFacing.rotate({0, 0, 1});
    else if (speed > 0.35f) wanted = horizontal * (1.0f / speed);
    wanted = wanted - up * math::Vec3::dot(wanted, up);
    if (wanted.lengthSquared() > 1.0e-8f) {
        wanted = wanted.normalized();
        // Fast, rate-bounded turn (about 0.1 s for a half turn): the input is
        // never delayed, only the drawn body swings round.
        const f32 blend = 1.0f - std::exp(-22.0f * s.dt);
        math::Vec3 f = m_playerForward + (wanted - m_playerForward) * blend;
        if (math::Vec3::dot(wanted, m_playerForward) < -0.95f) f = math::Vec3::cross(up, m_playerForward) * blend + m_playerForward;
        f = f - up * math::Vec3::dot(f, up);
        if (f.lengthSquared() > 1.0e-8f) m_playerForward = f.normalized();
    }
    motion::AnimatorInput in{};
    in.dt = s.dt;
    in.speed = speed;
    in.grounded = s.grounded;
    in.dodging = s.dodging;
    in.dodgeProgress = s.dodgeProgress;
    if (!m_player->update(in)) ++m_stats.failures;
    m_playerWorld.position = s.feet;
    m_playerWorld.rotation = frameRotation(up, m_playerForward);
    m_playerWorld.scale = math::Vec3::one();
    m_playerVisible = s.visible;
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
                       m_stats.animateUs, m_options.path == SkinningPath::Gpu ? "GPU" : "CPU", m_stats.failures);
}

} // namespace agi::sandbox
