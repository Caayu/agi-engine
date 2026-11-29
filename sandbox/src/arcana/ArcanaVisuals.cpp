#include "ArcanaVisuals.hpp"

#include <algorithm>
#include <cmath>

namespace agi::sandbox {

namespace {

using namespace agi::arcana;
using math::Quat;
using math::Vec3;
using math::Vec4;

constexpr usize kMaxBursts    = 48;
constexpr f32   kBurstSeconds = 0.45f;

constexpr Vec4 kSteel{0.74f, 0.76f, 0.80f, 1.0f};
constexpr Vec4 kNullifier{0.50f, 0.22f, 0.78f, 1.0f};
constexpr Vec4 kReflector{0.55f, 0.88f, 1.00f, 1.0f};
constexpr Vec4 kAbsorberEmpty{0.36f, 0.06f, 0.06f, 1.0f};
constexpr Vec4 kAbsorberFull{1.00f, 0.30f, 0.12f, 1.0f};
constexpr Vec4 kHold{0.35f, 0.92f, 1.00f, 1.0f};
constexpr Vec4 kHoldLimit{1.00f, 0.68f, 0.12f, 1.0f};
constexpr Vec4 kForeignHold{0.72f, 0.48f, 1.00f, 1.0f};
constexpr Vec4 kWhite{1.0f, 1.0f, 1.0f, 1.0f};

[[nodiscard]] Vec4 mix(const Vec4& a, const Vec4& b, f32 t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, 1.0f};
}

[[nodiscard]] Vec4 dim(const Vec4& c, f32 k) noexcept { return {c.x * k, c.y * k, c.z * k, 1.0f}; }

[[nodiscard]] Vec4 swordColor(Sword sword, f32 chargeFraction) noexcept {
    switch (sword) {
        case Sword::Steel:     return kSteel;
        case Sword::Nullifier: return kNullifier;
        case Sword::Reflector: return kReflector;
        case Sword::Absorber:  return mix(kAbsorberEmpty, kAbsorberFull, chargeFraction);
    }
    return kSteel;
}

[[nodiscard]] Vec4 fieldColor(const Manifestation& f) noexcept {
    if (f.mode == GravityFieldMode::Attract) return {1.00f, 0.86f, 0.30f, 1.0f};
    if (f.mode == GravityFieldMode::Repel) return {1.00f, 0.40f, 0.56f, 1.0f};
    if (f.direction.lengthSquared() > 0.0f) return {0.40f, 1.00f, 0.60f, 1.0f}; // redirected
    if (f.scale == 0.0f) return {0.92f, 0.92f, 1.00f, 1.0f};                    // weightless
    if (f.scale < 0.0f) return {0.76f, 0.50f, 1.00f, 1.0f};                     // inverted
    return f.scale < 1.0f ? Vec4{0.45f, 0.85f, 1.00f, 1.0f} : Vec4{1.00f, 0.52f, 0.20f, 1.0f};
}

[[nodiscard]] Vec4 slashColor(const Manifestation& s, CasterId player) noexcept {
    if (s.reflections > 0u) return kWhite;
    if ((s.eligibility & (kReflectable | kAbsorbable)) == 0u) return {1.00f, 0.60f, 0.10f, 1.0f}; // sealed
    return s.source == player ? Vec4{0.50f, 0.95f, 1.00f, 1.0f} : Vec4{1.00f, 0.45f, 0.90f, 1.0f};
}

[[nodiscard]] Vec4 profileColor(TargetProfile profile) noexcept {
    switch (profile) {
        case TargetProfile::Plain:      return {0.30f, 0.30f, 0.34f, 1.0f};
        case TargetProfile::Common:     return {0.85f, 0.85f, 0.82f, 1.0f};
        case TargetProfile::Armoured:   return {0.35f, 0.55f, 0.95f, 1.0f};
        case TargetProfile::Warded:     return {0.70f, 0.35f, 1.00f, 1.0f};
        case TargetProfile::Vulnerable: return {1.00f, 0.60f, 0.15f, 1.0f};
        case TargetProfile::Immune:     return {0.30f, 0.95f, 0.95f, 1.0f};
        case TargetProfile::Emitter:    return {1.00f, 0.40f, 0.85f, 1.0f};
    }
    return {0.30f, 0.30f, 0.34f, 1.0f};
}

// Eight directions spread over the sphere, for bursts.
constexpr Vec3 kSpokes[8] = {{0.58f, 0.58f, 0.58f},  {-0.58f, 0.58f, 0.58f},  {0.58f, 0.58f, -0.58f},  {-0.58f, 0.58f, -0.58f},
                             {0.82f, -0.2f, 0.53f},  {-0.82f, -0.2f, -0.53f}, {0.53f, -0.2f, -0.82f},  {-0.53f, -0.2f, 0.82f}};

} // namespace

void ArcanaVisuals::reset() noexcept {
    m_shapes.reset();
    m_bursts.clear();
}

void ArcanaVisuals::drawSword(Scene& scene, const ArcanaGame& game, const View& view) {
    const combat::SwordFighter& fighter = game.fighter();
    const combat::SwordFrame frame{view.swordOrigin, view.forward, view.up};
    const Capsule blade   = fighter.blade(frame);
    const Vec3 along      = blade.pointB - blade.pointA;
    const f32 length      = along.length();
    if (!(length > 1.0e-3f)) {
        return;
    }
    const Vec3 dir        = along / length;
    const Quat rotation   = rotationFromZ(dir);
    const f32 charge      = game.charge() / std::max(game.config().absorberCapacity, 1.0f);
    const Vec4 color      = swordColor(game.sword(), charge);
    const bool striking   = fighter.phase() == combat::SwordPhase::Active;
    // Blade, cross-guard, grip and pommel.
    m_shapes.solidBox(scene, blade.pointA + dir * (0.5f * length), rotation, {0.036f, 0.008f, 0.5f * length},
                      striking ? mix(color, kWhite, 0.35f) : color, 0.9f);
    m_shapes.solidBox(scene, blade.pointA, rotation, {0.085f, 0.016f, 0.016f}, dim(color, 0.55f), 0.4f);
    m_shapes.solidBox(scene, blade.pointA - dir * 0.10f, rotation, {0.017f, 0.017f, 0.09f}, {0.24f, 0.17f, 0.11f, 1.0f});
    m_shapes.solidBox(scene, blade.pointA - dir * 0.21f, rotation, {0.028f, 0.028f, 0.028f}, dim(color, 0.7f), 0.4f);
    if (game.sword() == Sword::Absorber) {
        // Five pips along the blade: the charge, a fifth each.
        for (u32 i = 0; i < 5u; ++i) {
            const bool lit = charge >= static_cast<f32>(i + 1u) * 0.2f - 1.0e-3f;
            m_shapes.solidBox(scene, blade.pointA + dir * (0.14f + 0.13f * static_cast<f32>(i)) + rotation.rotate({0.0f, 0.016f, 0.0f}),
                              rotation, {0.02f, 0.008f, 0.04f}, lit ? Vec4{1.0f, 0.85f, 0.3f, 1.0f} : Vec4{0.12f, 0.03f, 0.03f, 1.0f});
        }
    }
    if (fighter.isGuarding()) {
        // The guard: an arc in front of the wielder, in the sword's colour.
        Vec3 right = Vec3::cross(view.up, view.forward);
        right      = right.lengthSquared() > 1.0e-6f ? right.normalized() : Vec3::unitX();
        const Vec3 above  = Vec3::cross(view.forward, right);
        const Vec3 centre = view.swordOrigin + view.forward * 0.95f - right * 0.22f + above * 0.12f;
        Vec3 previous     = centre + right * 0.55f;
        for (u32 i = 1; i <= 12u; ++i) {
            const f32 a     = math::kPi * static_cast<f32>(i) / 12.0f;
            const Vec3 next = centre + (right * std::cos(a) + above * std::sin(a)) * 0.55f;
            m_shapes.line(scene, previous, next, color, 0.014f);
            previous = next;
        }
        m_shapes.line(scene, centre + right * 0.55f, centre - right * 0.55f, dim(color, 0.6f), 0.008f);
    }
}

void ArcanaVisuals::drawTelekinesis(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view) {
    const ArcanaWorld& arcana = game.arcana();
    const std::span<const Manifestation> all = arcana.manifestations();
    for (usize i = 0; i < all.size(); ++i) {
        const Manifestation& m = all[i];
        if (m.kind != ManifestationKind::Telekinesis) {
            continue;
        }
        const RigidBody* body = world.getBody(m.target);
        if (body == nullptr) {
            continue;
        }
        const bool mine   = m.owner == game.playerCaster();
        const Vec4 color  = mine ? (m.load > 1.0f ? kHoldLimit : kHold) : kForeignHold;
        const Vec3 margin{0.035f, 0.035f, 0.035f};
        if (body->collider.type == ColliderType::Sphere) {
            m_shapes.sphere(scene, body->position, body->collider.radius + 0.035f, color, 0.02f, 16);
        } else {
            m_shapes.wireBox(scene, body->position, body->rotation, body->collider.halfExtents + margin, color, 0.02f);
        }
        // The tether, from the hand (or the fixture) to the body, and where it is being held.
        const Vec3 from = mine ? view.swordOrigin + view.forward * 0.55f : m.anchor;
        m_shapes.line(scene, from, body->position, dim(color, 0.8f), 0.010f);
        const f32 s = 0.12f;
        m_shapes.line(scene, m.holdPoint - Vec3{s, 0.0f, 0.0f}, m.holdPoint + Vec3{s, 0.0f, 0.0f}, color, 0.012f);
        m_shapes.line(scene, m.holdPoint - Vec3{0.0f, s, 0.0f}, m.holdPoint + Vec3{0.0f, s, 0.0f}, color, 0.012f);
        m_shapes.line(scene, m.holdPoint - Vec3{0.0f, 0.0f, s}, m.holdPoint + Vec3{0.0f, 0.0f, s}, color, 0.012f);
    }
    // What telekinesis would take now.
    if (const RigidBody* aimed = world.getBody(game.aimedBody())) {
        if (aimed->collider.type == ColliderType::Sphere) {
            m_shapes.sphere(scene, aimed->position, aimed->collider.radius + 0.02f, kWhite, 0.012f, 16);
        } else {
            m_shapes.wireBox(scene, aimed->position, aimed->rotation, aimed->collider.halfExtents + Vec3{0.02f, 0.02f, 0.02f}, kWhite, 0.012f);
        }
    }
}

void ArcanaVisuals::drawFields(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world) {
    const ArcanaWorld& arcana = game.arcana();
    for (const Manifestation& f : arcana.manifestations()) {
        if (f.kind != ManifestationKind::GravityField) {
            continue;
        }
        // Fades as it runs out and flickers in its last two seconds.
        f32 life = 1.0f;
        if (f.duration > 0.0f) {
            const f32 left = std::max(f.duration - f.age, 0.0f);
            life           = 0.45f + 0.55f * std::min(left / f.duration, 1.0f);
            if (left < 2.0f && std::fmod(m_time, 0.3f) < 0.12f) {
                life *= 0.4f;
            }
        }
        const Vec4 color = dim(fieldColor(f), life);
        m_shapes.sphere(scene, f.center, f.radius, color, 0.03f, 40);
        m_shapes.sphere(scene, f.center, f.coreRadius, mix(color, kWhite, 0.5f), 0.02f, 16);

        if (f.mode == GravityFieldMode::Directional) {
            // What rules the centre of this field (a newer field over it may).
            Vec3 gravity = world.config().gravity;
            if (!arcana.fieldGravityAt(f.center, world.config().gravity, gravity)) {
                gravity = world.config().gravity;
            }
            const f32 g = gravity.length();
            if (g > 0.05f) {
                // Four arrows the way things fall here, longer for stronger gravity.
                const Vec3 dir = gravity / g;
                Vec3 side      = Vec3::cross(dir, Vec3::unitX());
                if (side.lengthSquared() < 0.01f) {
                    side = Vec3::cross(dir, Vec3::unitZ());
                }
                side            = side.normalized();
                const Vec3 fore = Vec3::cross(dir, side);
                const f32 len   = std::clamp(0.14f * g, 0.35f, 2.2f);
                for (const Vec3& offset : {side, side * -1.0f, fore, fore * -1.0f}) {
                    const Vec3 start = f.center + offset * (0.55f * f.radius) - dir * (0.5f * len);
                    m_shapes.arrow(scene, start, start + dir * len, color, 0.03f);
                }
            } else {
                m_shapes.circle(scene, f.center, Vec3::unitX(), Vec3::unitZ(), 0.5f * f.radius, color, 0.02f, 24); // weightless
            }
        } else {
            const bool inwards = f.mode == GravityFieldMode::Attract;
            for (const Vec3& spoke : kSpokes) {
                const Vec3 outer = f.center + spoke * (0.80f * f.radius);
                const Vec3 inner = f.center + spoke * (0.40f * f.radius);
                m_shapes.arrow(scene, inwards ? outer : inner, inwards ? inner : outer, color, 0.025f);
            }
        }
    }
    // Where a field would be cast now.
    Vec3 centre{};
    f32 radius = 0.0f;
    if (game.fieldPreview(centre, radius)) {
        m_shapes.circle(scene, centre, Vec3::unitX(), Vec3::unitZ(), radius, {0.85f, 0.85f, 0.85f, 1.0f}, 0.012f, 40);
        m_shapes.line(scene, centre - Vec3{0.0f, 0.35f, 0.0f}, centre + Vec3{0.0f, 0.35f, 0.0f}, kWhite, 0.015f);
    }
}

void ArcanaVisuals::drawSlashes(Scene& scene, const ArcanaGame& game) {
    for (const Manifestation& s : game.arcana().manifestations()) {
        if (s.kind != ManifestationKind::EnergySlash) {
            continue;
        }
        const Vec4 color    = slashColor(s, game.playerCaster());
        const f32 thickness = 0.045f * (0.7f + 0.3f * std::min(s.intensity, 3.0f));
        // A crescent bowed backwards, across the direction of travel.
        constexpr int kPoints = 8;
        Vec3 previous{};
        for (int k = 0; k <= kPoints; ++k) {
            const f32 t      = -1.0f + 2.0f * static_cast<f32>(k) / static_cast<f32>(kPoints);
            const Vec3 point = s.position + s.lateral * (t * (s.halfSpan + s.slashRadius)) - s.direction * (0.45f * t * t);
            if (k > 0) {
                m_shapes.line(scene, previous, point, color, thickness);
            }
            previous = point;
        }
        m_shapes.line(scene, s.position - s.direction * 0.15f, s.position - s.direction * 1.5f, dim(color, 0.6f), 0.02f);
    }
}

void ArcanaVisuals::drawFixtures(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view) {
    const ArcanaGameConfig& cfg = game.config();
    for (const Emitter& e : game.emitters()) {
        // The lane on the ground: stand in it and the stone fires (unless it was defeated).
        const Vec4 color = !game.rpg().isAlive(e.combatant) ? Vec4{0.2f, 0.2f, 0.22f, 1.0f} : e.active ? (e.sealed ? Vec4{1.0f, 0.6f, 0.1f, 1.0f} : Vec4{1.0f, 0.45f, 0.9f, 1.0f})
                                    : Vec4{0.45f, 0.42f, 0.5f, 1.0f};
        const Vec3 side  = Vec3::cross(Vec3::unitY(), e.forward).normalized() * cfg.laneHalfWidth;
        const Vec3 base  = e.muzzle - Vec3{0.0f, 1.31f, 0.0f};
        const Vec3 a     = base + e.forward * cfg.laneStart - side;
        const Vec3 b     = base + e.forward * cfg.laneStart + side;
        const Vec3 c     = base + e.forward * cfg.laneLength + side;
        const Vec3 d     = base + e.forward * cfg.laneLength - side;
        m_shapes.line(scene, a, b, color, 0.03f);
        m_shapes.line(scene, b, c, color, 0.03f);
        m_shapes.line(scene, c, d, color, 0.03f);
        m_shapes.line(scene, d, a, color, 0.03f);
        // The muzzle swells before a shot.
        const f32 charge = e.active ? std::clamp(1.0f - e.timer / std::max(cfg.emitterPeriod, 0.1f), 0.0f, 1.0f) : 0.0f;
        m_shapes.sphere(scene, e.muzzle, 0.10f + 0.14f * charge, color, 0.02f, 12);
    }
    for (const TrainingTarget& t : game.targets()) {
        const RigidBody* body = world.getBody(t.body);
        if (body == nullptr) {
            continue;
        }
        const AABB bounds = body->collider.computeWorldAABB(body->position, body->rotation);
        const Vec3 top{body->position.x, bounds.max.y + 0.30f, body->position.z};
        const rpg::Combatant* combatant = game.rpg().get(t.combatant);
        const bool defeated             = combatant != nullptr && !combatant->alive;
        // A marker in the colour of what the target is; it flashes on a hit
        // and lies flat and grey once the target is defeated.
        const f32 flash  = std::clamp(1.0f - t.sinceHit / 0.6f, 0.0f, 1.0f);
        const Vec4 color = defeated ? Vec4{0.22f, 0.22f, 0.24f, 1.0f} : mix(profileColor(t.profile), {1.0f, 0.25f, 0.15f, 1.0f}, flash);
        const f32 size   = 0.07f + 0.07f * flash;
        m_shapes.solidBox(scene, top, Quat::fromAxisAngle(Vec3::unitY(), defeated ? 0.0f : m_time),
                          defeated ? Vec3{0.16f, 0.02f, 0.16f} : Vec3{size, size, size}, color);
        if (combatant != nullptr) {
            // Health: a bar facing the viewer, green to red as it empties.
            Vec3 across = Vec3::cross(Vec3::unitY(), view.eye - top);
            across      = across.lengthSquared() > 1.0e-6f ? across.normalized() : Vec3::unitX();
            const Quat facing  = rotationFromZ(Vec3::cross(across, Vec3::unitY()).normalized());
            const f32 fraction = std::clamp(combatant->resource(rpg::Resource::Health) / std::max(combatant->resourceMax(rpg::Resource::Health), 1.0f), 0.0f, 1.0f);
            const Vec3 centre  = top + Vec3{0.0f, 0.20f, 0.0f};
            constexpr f32 kHalf = 0.34f;
            m_shapes.solidBox(scene, centre, facing, {kHalf + 0.012f, 0.034f, 0.006f}, {0.05f, 0.05f, 0.06f, 1.0f});
            if (fraction > 0.0f) {
                m_shapes.solidBox(scene, centre - across * (kHalf * (1.0f - fraction)) + (view.eye - centre).normalized() * 0.01f, facing,
                                  {kHalf * fraction, 0.024f, 0.006f}, mix({0.95f, 0.16f, 0.12f, 1.0f}, {0.25f, 0.9f, 0.3f, 1.0f}, fraction));
            }
        }
        const u32 pips = std::min(t.hits, 10u);
        for (u32 i = 0; i < pips; ++i) {
            const f32 x = (static_cast<f32>(i) - 0.5f * static_cast<f32>(pips - 1u)) * 0.09f;
            m_shapes.solidBox(scene, top + Vec3{x, combatant != nullptr ? 0.36f : 0.24f, 0.0f}, Quat::identity(), {0.03f, 0.03f, 0.03f},
                              {1.0f, 0.85f, 0.3f, 1.0f});
        }
    }
}

void ArcanaVisuals::drawPlayerEffects(Scene& scene, const ArcanaGame& game, const View& view) {
    const ArcanaWorld& arcana = game.arcana();
    const Manifestation* boost = arcana.get(arcana.find(game.playerCaster(), ManifestationKind::Enhancement));
    if (boost == nullptr) {
        return;
    }
    // Rings around the feet while enhanced, closing in as it runs out.
    const f32 left   = boost->duration > 0.0f ? std::clamp((boost->duration - boost->age) / boost->duration, 0.0f, 1.0f) : 1.0f;
    const f32 pulse  = 0.06f * std::sin(m_time * 7.0f);
    const Vec4 color = dim({1.0f, 0.82f, 0.25f, 1.0f}, 0.5f + 0.5f * left);
    const Vec3 base  = view.feet + view.up * 0.06f;
    m_shapes.circle(scene, base, Vec3::unitX(), Vec3::unitZ(), 0.55f + pulse, color, 0.025f, 28);
    m_shapes.circle(scene, base, Vec3::unitX(), Vec3::unitZ(), 0.55f + 0.5f * left - pulse, color, 0.018f, 28);
    if (!view.firstPerson) {
        m_shapes.circle(scene, view.feet + view.up * 1.0f, Vec3::unitX(), Vec3::unitZ(), 0.48f - pulse, color, 0.018f, 24);
    }
}

// Health, mana and stamina on the view itself: three bars in the lower left,
// drawn every frame from the game state, so what a blow or a cast did is seen
// in the frame it happened (the text panel is refreshed five times a second).
// Boxes on a plane a short way in front of the camera: the renderer has no 2D path.
void ArcanaVisuals::drawVitals(Scene& scene, const ArcanaGame& game, const View& view) {
    const rpg::Combatant* player = game.rpg().get(game.player());
    if (player == nullptr) {
        return;
    }
    const Vec3 forward = view.cameraForward.normalized();
    const f32 yaw      = std::atan2(forward.x, forward.z);
    const f32 pitch    = std::asin(std::clamp(forward.y, -1.0f, 1.0f));
    const Quat facing  = Quat::fromAxisAngle(Vec3::unitY(), yaw) * Quat::fromAxisAngle(Vec3::unitX(), -pitch);
    const Vec3 right   = facing.rotate(Vec3::unitX());
    const Vec3 above   = facing.rotate(Vec3::unitY());
    constexpr f32 kDistance = 0.30f;
    const f32 halfHeight    = kDistance * std::max(view.tanHalfFovY, 0.05f);
    const f32 halfWidth     = halfHeight * std::max(view.aspect, 0.1f);
    // Positions in units of half the view: (-1, -1) is the lower left corner.
    const auto at = [&](f32 x, f32 y, f32 nearer) {
        return view.eye + forward * (kDistance - nearer) + right * (x * halfWidth) + above * (y * halfHeight);
    };
    const auto box = [&](f32 x0, f32 x1, f32 y, f32 half, f32 nearer, const Vec4& color) {
        if (x1 > x0) {
            m_shapes.solidBox(scene, at(0.5f * (x0 + x1), y, nearer), facing, {0.5f * (x1 - x0) * halfWidth, half * halfHeight, 0.0004f}, color);
        }
    };

    // The boxes are lit like everything else (the renderer has no unlit
    // material): colours above 1 keep a bar readable when it faces away from
    // the sun and only the ambient term reaches it.
    constexpr f32 kGlow = 2.4f;
    struct Bar {
        rpg::Resource resource;
        Vec4          color;
    };
    const Bar bars[] = {{rpg::Resource::Health, {0.90f * kGlow, 0.16f * kGlow, 0.14f * kGlow, 1.0f}},
                        {rpg::Resource::Mana, {0.22f * kGlow, 0.50f * kGlow, 1.00f * kGlow, 1.0f}},
                        {rpg::Resource::Stamina, {0.30f * kGlow, 0.88f * kGlow, 0.34f * kGlow, 1.0f}}};
    constexpr f32 kLeft = -0.95f, kRight = -0.55f;
    for (usize i = 0; i < 3u; ++i) {
        const f32 y        = -0.74f - 0.075f * static_cast<f32>(i);
        const f32 maximum  = std::max(player->resourceMax(bars[i].resource), 1.0f);
        const f32 fraction = std::clamp(player->resource(bars[i].resource) / maximum, 0.0f, 1.0f);
        // Refused for want of this: the bar's frame blinks for a moment.
        const f32 refused  = game.refusalAge(bars[i].resource);
        const bool blink   = refused < 0.9f && std::fmod(refused, 0.3f) < 0.15f;
        box(kLeft - 0.006f, kRight + 0.006f, y, 0.027f, 0.0f, blink ? Vec4{2.4f, 2.2f, 0.4f, 1.0f} : Vec4{0.04f, 0.04f, 0.05f, 1.0f});
        box(kLeft, kLeft + (kRight - kLeft) * fraction, y, 0.019f, 0.001f, player->alive ? bars[i].color : dim(bars[i].color, 0.5f));
    }
    // The absorbing sword's charge, under the bars, while that sword is in hand.
    if (game.sword() == Sword::Absorber) {
        const f32 charge = std::clamp(game.charge() / std::max(game.config().absorberCapacity, 1.0f), 0.0f, 1.0f);
        box(kLeft - 0.006f, kRight + 0.006f, -0.965f, 0.014f, 0.0f, {0.04f, 0.04f, 0.05f, 1.0f});
        box(kLeft, kLeft + (kRight - kLeft) * charge, -0.965f, 0.009f, 0.001f, mix(kAbsorberEmpty, kAbsorberFull, charge));
    }
    // Defeated: the view is framed until the experiment is reset.
    if (!player->alive) {
        const Vec4 frame{1.8f, 0.12f, 0.12f, 1.0f};
        box(-1.0f, 1.0f, 0.97f, 0.03f, 0.0f, frame);
        box(-1.0f, 1.0f, -0.97f, 0.03f, 0.0f, frame);
        m_shapes.solidBox(scene, at(-0.985f, 0.0f, 0.0f), facing, {0.015f * halfWidth, halfHeight, 0.0004f}, frame);
        m_shapes.solidBox(scene, at(0.985f, 0.0f, 0.0f), facing, {0.015f * halfWidth, halfHeight, 0.0004f}, frame);
    }
}

void ArcanaVisuals::drawBursts(Scene& scene, f32 frameDt) {
    for (usize i = 0; i < m_bursts.size();) {
        Burst& burst = m_bursts[i];
        burst.age += frameDt;
        if (burst.age > kBurstSeconds) {
            m_bursts[i] = m_bursts.back();
            m_bursts.pop_back();
            continue;
        }
        const f32 t      = burst.age / kBurstSeconds;
        const Vec3& p    = burst.feedback.position;
        const Vec3& dir  = burst.feedback.direction;
        const f32 fade   = 1.0f - t;
        switch (burst.feedback.kind) {
            case Feedback::Kind::MeleeHit:
            case Feedback::Kind::SlashImpact:
            case Feedback::Kind::PlayerHit:
            case Feedback::Kind::Thrown: {
                // Sparks flying out; bigger for a harder blow.
                const Vec4 color = burst.feedback.kind == Feedback::Kind::MeleeHit ? Vec4{1.0f, 0.95f, 0.7f, 1.0f}
                                 : burst.feedback.kind == Feedback::Kind::PlayerHit ? Vec4{1.0f, 0.2f, 0.2f, 1.0f}
                                 : Vec4{0.6f, 0.95f, 1.0f, 1.0f};
                const f32 reach  = 0.25f + 0.45f * std::clamp(burst.feedback.magnitude / 300.0f, 0.2f, 1.5f);
                for (const Vec3& spoke : kSpokes) {
                    m_shapes.line(scene, p + spoke * (reach * t), p + spoke * (reach * (t + 0.35f * fade)), dim(color, 0.4f + 0.6f * fade), 0.022f);
                }
                break;
            }
            case Feedback::Kind::Blocked: {
                const Vec4 color = dim({1.0f, 0.9f, 0.3f, 1.0f}, 0.4f + 0.6f * fade);
                m_shapes.sphere(scene, p, 0.25f + 0.5f * t, color, 0.02f, 14);
                break;
            }
            case Feedback::Kind::Nullified: {
                // Collapses and is crossed out.
                const Vec4 color = dim(kNullifier, 0.5f + 0.5f * fade);
                m_shapes.sphere(scene, p, 0.9f * fade + 0.05f, color, 0.03f, 16);
                const f32 s = 0.45f;
                m_shapes.line(scene, p + Vec3{-s, -s, 0.0f}, p + Vec3{s, s, 0.0f}, color, 0.03f);
                m_shapes.line(scene, p + Vec3{-s, s, 0.0f}, p + Vec3{s, -s, 0.0f}, color, 0.03f);
                m_shapes.line(scene, p + Vec3{0.0f, -s, -s}, p + Vec3{0.0f, s, s}, color, 0.03f);
                break;
            }
            case Feedback::Kind::Reflected: {
                const Vec4 color = dim(kReflector, 0.5f + 0.5f * fade);
                m_shapes.arrow(scene, p, p + dir * (0.8f + 2.0f * t), color, 0.035f);
                m_shapes.sphere(scene, p, 0.3f + 0.3f * t, color, 0.02f, 12);
                break;
            }
            case Feedback::Kind::Absorbed: {
                // Drawn inwards.
                const Vec4 color = dim(kAbsorberFull, 0.5f + 0.5f * fade);
                for (const Vec3& spoke : kSpokes) {
                    m_shapes.line(scene, p + spoke * (0.9f * fade), p + spoke * (0.9f * fade + 0.25f), color, 0.025f);
                }
                break;
            }
            case Feedback::Kind::Refused: {
                const Vec4 color = dim({0.75f, 0.1f, 0.1f, 1.0f}, 0.5f + 0.5f * fade);
                m_shapes.sphere(scene, p, 0.35f, color, 0.025f, 12);
                m_shapes.line(scene, p + Vec3{-0.3f, -0.3f, 0.0f}, p + Vec3{0.3f, 0.3f, 0.0f}, color, 0.03f);
                break;
            }
            case Feedback::Kind::Discharge: {
                const Vec4 color = dim({1.0f, 0.55f, 0.2f, 1.0f}, 0.5f + 0.5f * fade);
                m_shapes.sphere(scene, p + dir * (2.0f * t), 0.3f + 0.8f * t, color, 0.03f, 14);
                break;
            }
            case Feedback::Kind::Damage: {
                // Health lost: red shards thrown upwards, more of them the more it took.
                const Vec4 color = dim({1.0f, 0.12f, 0.10f, 1.0f}, 0.4f + 0.6f * fade);
                const f32 reach  = 0.20f + 0.50f * std::clamp(burst.feedback.magnitude / 40.0f, 0.15f, 1.5f);
                for (const Vec3& spoke : kSpokes) {
                    const Vec3 out = Vec3{spoke.x, std::fabs(spoke.y) + 0.4f, spoke.z};
                    m_shapes.line(scene, p + out * (reach * t), p + out * (reach * (t + 0.25f * fade)), color, 0.03f);
                }
                break;
            }
            case Feedback::Kind::Defeated: {
                // A ring that closes and a cross through it.
                const Vec4 color = dim({0.9f, 0.9f, 0.9f, 1.0f}, 0.4f + 0.6f * fade);
                m_shapes.circle(scene, p, Vec3::unitX(), Vec3::unitZ(), 1.2f * fade + 0.1f, color, 0.035f, 24);
                m_shapes.line(scene, p + Vec3{-0.5f, 0.0f, -0.5f}, p + Vec3{0.5f, 0.9f, 0.5f}, color, 0.035f);
                m_shapes.line(scene, p + Vec3{-0.5f, 0.9f, -0.5f}, p + Vec3{0.5f, 0.0f, 0.5f}, color, 0.035f);
                break;
            }
            case Feedback::Kind::GuardBreak: {
                const Vec4 color = dim({1.0f, 0.55f, 0.1f, 1.0f}, 0.5f + 0.5f * fade);
                for (const Vec3& spoke : kSpokes) {
                    m_shapes.line(scene, p + spoke * 0.15f, p + spoke * (0.15f + 0.6f * t), color, 0.04f);
                }
                break;
            }
            case Feedback::Kind::Dispelled: {
                const Vec4 color = dim(kNullifier, 0.5f + 0.5f * fade);
                m_shapes.circle(scene, p, Vec3::unitX(), Vec3::unitZ(), 0.3f + 0.9f * t, color, 0.03f, 20);
                m_shapes.circle(scene, p + Vec3{0.0f, 0.4f * t, 0.0f}, Vec3::unitX(), Vec3::unitZ(), 0.2f + 0.6f * t, color, 0.02f, 20);
                break;
            }
        }
        ++i;
    }
}

void ArcanaVisuals::update(Scene& scene, ArcanaGame& game, const PhysicsWorld& world, const View& view, f32 frameDt) {
    m_time += std::max(frameDt, 0.0f);
    for (const Feedback& feedback : game.feedback()) {
        if (m_bursts.size() < kMaxBursts) {
            m_bursts.push_back({feedback, 0.0f});
        }
    }
    game.clearFeedback();

    m_shapes.begin(view.eye);
    drawSword(scene, game, view);
    drawTelekinesis(scene, game, world, view);
    drawFields(scene, game, world);
    drawSlashes(scene, game);
    drawFixtures(scene, game, world, view);
    drawPlayerEffects(scene, game, view);
    drawVitals(scene, game, view);
    drawBursts(scene, std::max(frameDt, 0.0f));
    m_shapes.end(scene);
}

} // namespace agi::sandbox
