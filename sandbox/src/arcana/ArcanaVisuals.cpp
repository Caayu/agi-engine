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
// The village look: light that telekinesis gives off, and sparks.
constexpr Vec4 kMote{0.75f, 1.45f, 1.75f, 1.0f};
constexpr Vec4 kMoteLimit{1.9f, 1.15f, 0.35f, 1.0f};
constexpr Vec4 kMoteForeign{1.3f, 0.85f, 1.8f, 1.0f};
constexpr Vec4 kSpark{2.4f, 1.7f, 0.7f, 1.0f};
// Outside the bench look, a bench's markers are drawn only this near the player.
constexpr f32 kFixtureSight = 16.0f;
// v0.6.2. Above 1 on purpose: the renderer has no unlit material, and these
// have to read in the shade (see the vitals).
constexpr Vec4 kFlameCore{3.2f, 2.0f, 0.45f, 1.0f};
constexpr Vec4 kFlameEdge{2.8f, 0.65f, 0.10f, 1.0f};
constexpr Vec4 kFrostColor{0.85f, 1.70f, 2.30f, 1.0f};
constexpr Vec4 kWaterColor{0.30f, 0.80f, 2.20f, 1.0f};
constexpr Vec4 kIceColor{1.70f, 1.95f, 2.10f, 1.0f};
constexpr Vec4 kSparkColor{2.70f, 2.60f, 1.30f, 1.0f};
constexpr Vec4 kWindColor{1.50f, 1.60f, 1.65f, 1.0f};
constexpr Vec4 kCharred{0.07f, 0.06f, 0.06f, 1.0f};

[[nodiscard]] Vec4 elementColor(Element element) noexcept {
    switch (element) {
        case Element::Fire:      return kFlameEdge;
        case Element::Frost:     return kFrostColor;
        case Element::Lightning: return kSparkColor;
        case Element::Water:     return kWaterColor;
    }
    return kWhite;
}

// A number in [0, 1] that wanders with time, differently for each index.
[[nodiscard]] f32 flicker(f32 time, u32 index) noexcept {
    const f32 i = static_cast<f32>(index);
    return 0.5f + 0.5f * std::sin(time * (7.0f + 1.3f * i) + 2.1f * i);
}

// A fixed number in [0, 1] for an index.
[[nodiscard]] f32 scatter(u32 index) noexcept {
    const f32 v = std::sin(static_cast<f32>(index) * 12.9898f) * 43758.5453f;
    return v - std::floor(v);
}

// From dull red at 60 deg C to white-hot at 600.
[[nodiscard]] Vec4 glowColor(f32 temperature) noexcept {
    const f32 k = std::clamp((temperature - 60.0f) / 540.0f, 0.0f, 1.0f);
    return {0.55f + 2.6f * k, 0.06f + 1.6f * k * k, 0.04f + 0.9f * k * k * k, 1.0f};
}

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
        case TargetProfile::Fireproof:  return {1.00f, 0.35f, 0.10f, 1.0f};
        case TargetProfile::FrostWeak:  return {0.55f, 0.85f, 1.00f, 1.0f};
        case TargetProfile::Grounded:   return {1.00f, 0.95f, 0.30f, 1.0f};
        case TargetProfile::Wooden:     return {0.62f, 0.42f, 0.22f, 1.0f};
    }
    return {0.30f, 0.30f, 0.34f, 1.0f};
}

// Eight directions spread over the sphere, for bursts.
constexpr Vec3 kSpokes[8] = {{0.58f, 0.58f, 0.58f},  {-0.58f, 0.58f, 0.58f},  {0.58f, 0.58f, -0.58f},  {-0.58f, 0.58f, -0.58f},
                             {0.82f, -0.2f, 0.53f},  {-0.82f, -0.2f, -0.53f}, {0.53f, -0.2f, -0.82f},  {-0.53f, -0.2f, 0.82f}};

} // namespace

void ArcanaVisuals::reset() noexcept {
    m_shapes.reset();
    m_swordParts.clear(); // the entities went with the scene
    m_bursts.clear();
}

// The sword is drawn where the fighter keeps it (v0.6.7A): the solid pose, in
// the world, on the path the last tick swept, at the moment of this frame.
// What is drawn is what collides: the same pose and the same dimensions
// (SwordConfig::bladeShape), in first and in third person alike. Until the
// fighter has a solid pose (before its first tick) it is the pose asked for,
// at the shoulder the view gives.
void ArcanaVisuals::drawSword(Scene& scene, const ArcanaGame& game, const View& view) {
    // Empty hands (the Northern Valley starts with the sword at the belt): no blade is drawn.
    // There is no arm model yet (AGI Motion), so a blow of the fist is not drawn either.
    if (!game.armed()) {
        return;
    }
    const combat::SwordFighter& fighter = game.fighter();
    const combat::BladeShape shape      = fighter.config().bladeShape();
    const combat::BladePose pose        = fighter.hasSolidPose()
        ? fighter.renderPose(view.alpha)
        : fighter.worldPose(combat::SwordFrame{view.swordOrigin, view.forward, view.up}, fighter.pose());
    const Vec3 dir        = pose.direction;
    const Vec3 guard      = pose.guard();
    const Quat rotation   = rotationFromZ(dir);
    const f32 charge      = game.charge() / std::max(game.absorberCapacity(), 1.0f);
    const Vec4 color      = swordColor(game.sword(), charge);
    const bool striking   = fighter.phase() == combat::SwordPhase::Active;
    if (m_swordModel) {
        // The model at the guard, its blade along the pose's direction. Its blade
        // is authored at the default shape: scaled to the shape in use, along and across.
        constexpr combat::BladeShape authored{};
        const Vec3 bladeScale{shape.halfWidth / authored.halfWidth, shape.halfThickness / authored.halfThickness, shape.length / authored.length};
        const auto& parts = m_swordModel->parts;
        if (m_swordParts.size() != parts.size()) {
            m_swordParts.clear();
            for (usize i = 0; i < parts.size(); ++i) {
                const EntityHandle h = scene.createEntity("player_sword_part");
                if (Entity* e = scene.get(h)) {
                    e->mesh        = parts[i].mesh;
                    e->material    = parts[i].material;
                    e->castsShadow = false;
                }
                m_swordParts.push_back(h);
            }
        }
        const Vec4 blade = striking ? mix(color, kWhite, 0.35f) : color;
        for (usize i = 0; i < parts.size(); ++i) {
            Entity* e = scene.get(m_swordParts[i]);
            if (e == nullptr) continue;
            const ModelPart& part = parts[i];
            const bool isBlade    = part.name.find("blade") != std::string::npos;
            const bool isSteel    = part.name.rfind("steel_", 0) == 0;
            Transform at{};
            at.position  = guard;
            at.rotation  = rotation;
            at.scale     = isBlade ? bladeScale : Vec3{1.0f, 1.0f, 1.0f};
            e->transform = decomposeMatrixToTransform(at.worldMatrix() * part.localMatrix);
            e->visible   = true;
            if (isSteel && part.material.albedoTexture) {
                // The photograph is the steel: a plain sword is drawn as it was made;
                // another kind tints it by its colour (the fittings by half), and the
                // blade of a sword of power brightens while it strikes.
                Vec4 tint{color.x / kSteel.x, color.y / kSteel.y, color.z / kSteel.z, 1.0f};
                if (isBlade && striking && game.sword() != Sword::Steel) tint = mix(tint, {1.6f, 1.6f, 1.6f, 1.0f}, 0.3f);
                if (!isBlade) tint = mix(kWhite, tint, 0.5f);
                e->material.baseColor = tint;
            } else if (isSteel) {
                // Steel by the kind's colour: the blade a little darker than the box was
                // (it has faces that catch the sun now), the fittings darker still.
                const Vec4 tone       = isBlade ? blade : dim(color, 0.55f);
                const f32 level       = isBlade ? 0.72f : 1.0f;
                e->material.baseColor = {tone.x * level, tone.y * level, tone.z * level, 1.0f};
            }
        }
    }
    // Blade, cross-guard, grip and pommel. The blade's length is the sword's, whatever the arm does.
    if (!m_swordModel) {
    m_shapes.solidBox(scene, guard + dir * (0.5f * shape.length), rotation, {shape.halfWidth, shape.halfThickness, 0.5f * shape.length},
                      striking ? mix(color, kWhite, 0.35f) : color, 0.9f);
    m_shapes.solidBox(scene, guard, rotation, {shape.guardHalfWidth, shape.guardHalfThickness, 0.016f}, dim(color, 0.55f), 0.4f);
    m_shapes.solidBox(scene, guard - dir * 0.10f, rotation, {0.017f, 0.017f, 0.09f}, {0.24f, 0.17f, 0.11f, 1.0f});
    m_shapes.solidBox(scene, guard - dir * (shape.hiltLength - 0.028f), rotation, {0.028f, 0.028f, 0.028f}, dim(color, 0.7f), 0.4f);
    }
    if (game.sword() == Sword::Absorber) {
        // Five pips along the blade: the charge, a fifth each.
        for (u32 i = 0; i < 5u; ++i) {
            const bool lit = charge >= static_cast<f32>(i + 1u) * 0.2f - 1.0e-3f;
            m_shapes.solidBox(scene, guard + dir * (0.14f + 0.13f * static_cast<f32>(i)) + rotation.rotate({0.0f, 0.016f, 0.0f}),
                              rotation, {0.02f, 0.008f, 0.04f}, lit ? Vec4{1.0f, 0.85f, 0.3f, 1.0f} : Vec4{0.12f, 0.03f, 0.03f, 1.0f});
        }
    }
    if (view.bladeDebug) {
        drawBladeDebug(scene, game, pose);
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

// F3: what the solid sword is doing. Orange: the pose the clock asks for.
// The cages: the solid volumes (blade and hilt) at the pose drawn, green when
// that is the pose asked for, yellow when the sword gave way, red when a cut
// ended there or there is nowhere for it to be. The ball and the arrow: the
// first contact of the last tick and its normal. The two trails: the tip
// through the attack, where it was kept (white) and where it was asked to be.
void ArcanaVisuals::drawBladeDebug(Scene& scene, const ArcanaGame& game, const combat::BladePose& drawn) {
    const combat::SwordFighter& fighter = game.fighter();
    if (!fighter.hasSolidPose()) {
        return;
    }
    const combat::BladeResolver& solid = fighter.solid();
    const combat::BladeShape& shape    = solid.shape();
    const combat::BladePose& asked     = solid.wantedPose();
    constexpr Vec4 kAsked{1.00f, 0.55f, 0.10f, 1.0f};
    Vec4 state{0.30f, 1.00f, 0.45f, 1.0f};
    switch (solid.status()) {
        case combat::BladeStatus::Free:       break;
        case combat::BladeStatus::Yielded:    state = {1.00f, 0.90f, 0.20f, 1.0f}; break;
        case combat::BladeStatus::Stowed:     state = {1.00f, 0.40f, 0.90f, 1.0f}; break;
        case combat::BladeStatus::Withdrawn:  state = {0.35f, 0.75f, 1.00f, 1.0f}; break; // against the body: clear, not a weapon
        case combat::BladeStatus::Stopped:
        case combat::BladeStatus::Obstructed: state = {1.00f, 0.22f, 0.18f, 1.0f}; break;
    }
    m_shapes.line(scene, asked.guard(), asked.tip(shape), kAsked, 0.010f);
    m_shapes.line(scene, asked.pommel(shape), asked.guard(), dim(kAsked, 0.6f), 0.010f);

    const Quat rotation = rotationFromZ(drawn.direction);
    const Vec3 side     = rotation.rotate(Vec3::unitX());
    const Vec3 flat     = rotation.rotate(Vec3::unitY());
    const auto cage = [&](const Vec3& a, const Vec3& b, f32 radius, const Vec4& color) {
        for (const f32 t : {0.0f, 0.5f, 1.0f}) {
            m_shapes.circle(scene, a + (b - a) * t, side, flat, radius, color, 0.005f, 12);
        }
        for (const Vec3& out : {side, flat, -side, -flat}) {
            m_shapes.line(scene, a + out * radius, b + out * radius, color, 0.005f);
        }
    };
    cage(drawn.guard(), drawn.tip(shape), shape.bladeRadius(), state);
    cage(drawn.pommel(shape), drawn.guard(), shape.hiltRadius(), dim(state, 0.7f));

    const combat::BladeContact& contact = solid.contact();
    if (contact.touching) {
        m_shapes.sphere(scene, contact.point, 0.035f, kWhite, 0.008f, 10);
        m_shapes.arrow(scene, contact.point, contact.point + contact.normal * 0.30f, kWhite, 0.014f);
    }

    // The path of the tip. A new attack starts a new trail; it stays until the next.
    const bool attacking = fighter.phase() == combat::SwordPhase::Windup || fighter.phase() == combat::SwordPhase::Active ||
                           fighter.phase() == combat::SwordPhase::Recovery;
    if (attacking && fighter.attackSerial() != m_tipSerial) {
        m_tipSerial = fighter.attackSerial();
        m_tipCount  = 0;
    }
    if (attacking && m_tipCount < m_tipTrail.size()) {
        m_tipTrail[m_tipCount++] = {drawn.tip(shape), asked.tip(shape)};
    }
    for (u32 i = 1; i < m_tipCount; ++i) {
        m_shapes.line(scene, m_tipTrail[i - 1u].asked, m_tipTrail[i].asked, dim(kAsked, 0.8f), 0.006f);
        m_shapes.line(scene, m_tipTrail[i - 1u].kept, m_tipTrail[i].kept, kWhite, 0.008f);
    }
}

void ArcanaVisuals::mote(Scene& scene, const Vec3& at, f32 size, const Vec4& color, u32 index) {
    const Vec3 axis = Vec3{scatter(index) - 0.5f, scatter(index + 101u) - 0.5f, scatter(index + 211u) - 0.5f};
    const Quat turn = Quat::fromAxisAngle(axis.lengthSquared() > 1.0e-4f ? axis.normalized() : Vec3::unitY(), m_time * 2.0f + static_cast<f32>(index));
    m_shapes.solidBox(scene, at, turn, {size, size, size}, color);
}

void ArcanaVisuals::motesAround(Scene& scene, const Vec3& centre, f32 radius, u32 count, f32 speed, f32 size, const Vec4& color, u32 seed) {
    // Each on its own tilted circle, at its own pace; they wink in and out.
    for (u32 k = 0; k < count; ++k) {
        const u32 id     = seed * 31u + k;
        const f32 tilt   = (scatter(id) - 0.5f) * 2.4f;
        const f32 yaw    = scatter(id + 7u) * math::kTwoPi;
        const f32 a      = m_time * speed * (0.7f + 0.6f * scatter(id + 13u)) + scatter(id + 17u) * math::kTwoPi;
        const Vec3 local = Vec3{std::cos(a), std::sin(a) * std::sin(tilt), std::sin(a) * std::cos(tilt)} * radius;
        const Vec3 p     = centre + Vec3{local.x * std::cos(yaw) - local.z * std::sin(yaw), local.y, local.x * std::sin(yaw) + local.z * std::cos(yaw)};
        mote(scene, p, size * (0.55f + 0.45f * flicker(m_time, id)), color, id);
    }
}

void ArcanaVisuals::drawTelekinesis(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view) {
    const ArcanaWorld& arcana = game.arcana();
    const std::span<const Manifestation> all = arcana.manifestations();
    if (!view.bench && !view.bladeDebug) {
        // The village look: what is held is ringed by motes of light, and a thin
        // stream of them runs from the hand to it; what would be taken, by a few.
        for (usize i = 0; i < all.size(); ++i) {
            const Manifestation& m = all[i];
            if (m.kind != ManifestationKind::Telekinesis) continue;
            const RigidBody* body = world.getBody(m.target);
            if (body == nullptr) continue;
            const bool mine   = m.owner == game.playerCaster();
            const Vec4 color  = mine ? (m.load > 1.0f ? kMoteLimit : kMote) : kMoteForeign;
            const f32 extent  = body->collider.type == ColliderType::Sphere ? body->collider.radius : body->collider.halfExtents.length();
            motesAround(scene, body->position, std::clamp(extent * 1.1f, 0.25f, 2.5f), 22u, 2.2f, 0.012f, color, static_cast<u32>(i) + 1u);
            const Vec3 from = mine ? view.swordOrigin + view.forward * 0.55f : m.anchor;
            for (u32 k = 0; k < 7u; ++k) {
                const f32 t = std::fmod(m_time * 1.4f + static_cast<f32>(k) / 7.0f, 1.0f);
                mote(scene, from + (body->position - from) * t, 0.006f + 0.005f * std::sin(math::kPi * t), dim(color, 0.8f), 900u + k);
            }
        }
        if (const RigidBody* aimed = world.getBody(game.aimedBody())) {
            const f32 extent = aimed->collider.type == ColliderType::Sphere ? aimed->collider.radius : aimed->collider.halfExtents.length();
            motesAround(scene, aimed->position, std::clamp(extent * 1.05f, 0.2f, 2.5f), 8u, 1.1f, 0.010f, dim(kMote, 0.9f), 77u);
        }
        return;
    }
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
    const auto near = [&](const Vec3& p) { return view.bench || (p - view.feet).lengthSquared() < kFixtureSight * kFixtureSight; };
    for (const Emitter& e : game.emitters()) {
        if (!near(e.muzzle)) continue;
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
        if (body == nullptr || !near(body->position)) {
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
    // v0.6.3: the stations of the progression bench. A marker in the colour of
    // its kind (lessons blue, training green, capacity violet, the unique one
    // gold): turning while it has something to give this character, dim while
    // what it has asks for something first, grey once it has nothing more.
    const std::span<const StationInfo> infos = progressionStations();
    for (const Station& s : game.stations()) {
        if (!near(s.top)) continue;
        const StationInfo& info = infos[s.info];
        bool available = false;
        bool blocked   = false;
        for (const progression::DefId id : info.sources) {
            const progression::AcquireStatus status = game.progression().preview(kPlayerCharacter, id).status;
            available = available || status == progression::AcquireStatus::Granted;
            blocked   = blocked || status == progression::AcquireStatus::RequirementNotMet;
        }
        Vec4 color = info.kind == progression::SourceKind::Knowledge ? Vec4{0.5f, 0.75f, 1.0f, 1.0f}
                   : info.kind == progression::SourceKind::Training ? Vec4{0.45f, 0.9f, 0.5f, 1.0f}
                   : info.kind == progression::SourceKind::Capacity ? Vec4{0.75f, 0.5f, 1.0f, 1.0f} : Vec4{1.0f, 0.82f, 0.3f, 1.0f};
        if (!available) {
            color = blocked ? dim(color, 0.45f) : Vec4{0.25f, 0.25f, 0.27f, 1.0f};
        }
        const f32 flash = std::clamp(1.0f - s.sinceUse / 0.7f, 0.0f, 1.0f);
        color           = mix(color, s.lastGranted ? Vec4{1.0f, 1.0f, 1.0f, 1.0f} : Vec4{0.9f, 0.15f, 0.1f, 1.0f}, flash);
        const f32 bob   = available ? 0.06f * std::sin(m_time * 3.0f) : 0.0f;
        m_shapes.solidBox(scene, s.top + Vec3{0.0f, bob, 0.0f},
                          Quat::fromAxisAngle(Vec3::unitY(), available ? m_time : 0.0f) * Quat::fromAxisAngle(Vec3::unitX(), 0.7854f),
                          Vec3{0.11f, 0.11f, 0.11f}, color);
        if (available) {
            m_shapes.circle(scene, s.top - Vec3{0.0f, 0.22f, 0.0f}, Vec3::unitX(), Vec3::unitZ(), 0.26f, dim(color, 0.7f), 0.02f, 18);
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

// What matter is doing (v0.6.2): everything here is read from the ElementWorld
// and from Arcana's elemental manifestations, and nothing is written back.
void ArcanaVisuals::drawElements(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view) {
    const elements::ElementWorld& matter = game.elements();
    const f32 ambient                    = matter.config().ambientTemperature;

    // Water and ice on the ground: two thin squares turned 45 degrees, an octagon.
    for (const elements::SurfacePatch& patch : matter.patches()) {
        const f32 area      = std::max(patch.area(), 1.0e-3f);
        const Quat flat     = rotationFromZ(patch.normal);
        const Quat turned   = (flat * Quat::fromAxisAngle(Vec3::unitZ(), 0.25f * math::kPi)).normalized();
        const f32 half      = 0.72f * patch.radius;
        const bool frozen   = patch.frozen();
        const f32 film      = std::clamp((patch.water / area) / 2.0f, 0.25f, 1.0f);
        if (frozen || patch.ice / area > 0.05f) {
            const Vec3 at = patch.center + patch.normal * 0.021f;
            m_shapes.solidBox(scene, at, flat, {half, half, 0.0025f}, kIceColor, 0.9f);
            m_shapes.solidBox(scene, at, turned, {half, half, 0.0025f}, dim(kIceColor, 0.92f), 0.9f);
            m_shapes.circle(scene, patch.center + patch.normal * 0.03f, flat.rotate(Vec3::unitX()), flat.rotate(Vec3::unitY()), patch.radius,
                            kWhite, 0.012f, 32);
        }
        if (patch.water / area > 0.05f) {
            const f32 lift  = frozen ? 0.026f : 0.008f;
            const f32 size  = frozen ? 0.6f * half : half;
            const Vec4 blue = dim(kWaterColor, 0.55f + 0.45f * film);
            m_shapes.solidBox(scene, patch.center + patch.normal * lift, flat, {size, size, 0.002f}, blue, 0.8f);
            m_shapes.solidBox(scene, patch.center + patch.normal * lift, turned, {size, size, 0.002f}, dim(blue, 0.9f), 0.8f);
        }
        if (patch.temperature > 60.0f && patch.water > 0.0f) {
            // Steam: a few pale wisps rising.
            for (u32 i = 0; i < 4u; ++i) {
                const f32 a    = 6.2832f * scatter(i + 3u);
                const f32 rise = std::fmod(m_time * 0.9f + scatter(i), 1.0f);
                const Vec3 p   = patch.center + Vec3{std::cos(a), 0.0f, std::sin(a)} * (0.5f * patch.radius) + patch.normal * (0.1f + 0.9f * rise);
                m_shapes.line(scene, p, p + patch.normal * 0.25f, dim(kWhite, 1.2f * (1.0f - rise)), 0.02f);
            }
        }
    }

    // Bodies out of equilibrium.
    const std::span<const elements::ElementObject> objects = matter.objects();
    for (usize index = 0; index < objects.size(); ++index) {
        const elements::ElementObject& o = objects[index];
        if (o.has(elements::kObjectConsumed) || o.has(elements::kObjectActor)) {
            continue;
        }
        const RigidBody* body = world.getBody(o.body);
        if (body == nullptr) {
            continue;
        }
        const AABB bounds   = body->collider.computeWorldAABB(body->position, body->rotation);
        const Vec3 top{body->position.x, bounds.max.y, body->position.z};
        const f32 spread    = 0.5f * std::min(bounds.max.x - bounds.min.x, bounds.max.z - bounds.min.z);
        const auto outline  = [&](const Vec4& color, f32 margin, f32 thickness) {
            if (body->collider.type == ColliderType::Sphere) {
                m_shapes.sphere(scene, body->position, body->collider.radius + margin, color, thickness, 14);
            } else {
                m_shapes.wireBox(scene, body->position, body->rotation, body->collider.halfExtents + Vec3{margin, margin, margin}, color, thickness);
            }
        };
        if (o.burning()) {
            // Flames: tongues over the top and up the sides, taller as the fire establishes itself.
            const u32 tongues = 7u;
            for (u32 i = 0; i < tongues; ++i) {
                const f32 a      = 2.39996f * static_cast<f32>(i) + 0.7f * static_cast<f32>(index);
                const f32 r      = spread * (0.2f + 0.75f * scatter(i + 11u * static_cast<u32>(index)));
                const f32 f      = flicker(m_time, i + 5u * static_cast<u32>(index));
                const f32 height = (0.18f + 0.55f * f) * (0.35f + 0.9f * std::min(o.extent, 1.6f)) * (0.35f + 0.65f * o.flame);
                const f32 base   = (i % 3u == 2u) ? bounds.min.y + 0.4f * (bounds.max.y - bounds.min.y) : bounds.max.y;
                const Vec3 foot  = Vec3{body->position.x + std::cos(a) * r, base, body->position.z + std::sin(a) * r};
                const f32 width  = 0.035f + 0.05f * std::min(o.extent, 1.5f);
                m_shapes.solidBox(scene, foot + Vec3{0.0f, 0.5f * height, 0.0f}, Quat::fromAxisAngle(Vec3::unitY(), a + m_time),
                                  {width, 0.5f * height, width}, mix(kFlameEdge, kFlameCore, f));
            }
            outline(dim(kFlameEdge, 0.7f), 0.01f, 0.012f);
            continue;
        }
        if (o.has(elements::kObjectCharred)) {
            outline(kCharred, 0.012f, 0.03f);
        }
        if (o.temperature > 60.0f) {
            outline(glowColor(o.temperature), 0.02f, 0.016f);
        } else if (o.temperature < 2.0f && !matter.props(o.substance).melts) {
            outline(dim(kFrostColor, std::clamp((2.0f - o.temperature) / 40.0f, 0.35f, 1.0f)), 0.02f, 0.014f);
        }
        if (o.wetness() > 0.08f) {
            // Drops on top, more of them the wetter it is.
            const u32 drops = 2u + static_cast<u32>(4.0f * o.wetness());
            for (u32 i = 0; i < drops; ++i) {
                const f32 a = 2.39996f * static_cast<f32>(i) + static_cast<f32>(index);
                const f32 r = spread * (0.25f + 0.6f * scatter(i + 7u));
                m_shapes.solidBox(scene, top + Vec3{std::cos(a) * r, 0.02f, std::sin(a) * r}, Quat::identity(), {0.03f, 0.012f, 0.03f},
                                  kWaterColor, 0.9f);
            }
        }
    }

    // The player's own matter, at the feet: hot, cold or wet.
    if (const elements::ElementObject* self = matter.get(game.playerMatter())) {
        const Vec3 base = view.feet + view.up * 0.05f;
        if (self->temperature > matter.config().burnThreshold) {
            m_shapes.circle(scene, base, Vec3::unitX(), Vec3::unitZ(), 0.5f + 0.04f * std::sin(m_time * 11.0f), glowColor(self->temperature + 200.0f), 0.03f, 24);
        } else if (self->temperature < matter.config().chillThreshold) {
            m_shapes.circle(scene, base, Vec3::unitX(), Vec3::unitZ(), 0.5f, kFrostColor, 0.03f, 24);
        }
        if (self->wetness() > 0.08f) {
            m_shapes.circle(scene, base + view.up * 0.02f, Vec3::unitX(), Vec3::unitZ(), 0.42f, kWaterColor, 0.02f, 24);
        }
        (void)ambient;
    }
}

void ArcanaVisuals::drawElementalManifestations(Scene& scene, const ArcanaGame& game) {
    u32 index = 0;
    for (const Manifestation& m : game.arcana().manifestations()) {
        ++index;
        switch (m.kind) {
            case ManifestationKind::GravityShift: {
                // v0.6.7C: where its bearer's gravity goes. A mark lying on the
                // surface that was chosen, breathing while the shift lives.
                const Vec3 normal = m.direction * -1.0f;
                const Vec3 axis   = Vec3::cross(Vec3::unitY(), normal);
                const f32 sine    = axis.length();
                const Quat lie    = sine > 1.0e-4f ? Quat::fromAxisAngle(axis / sine, std::atan2(sine, normal.y))
                                                   : (normal.y < 0.0f ? Quat::fromAxisAngle(Vec3::unitX(), math::kPi) : Quat::identity());
                const f32 half    = 0.42f + 0.06f * std::sin(3.0f * m_time);
                m_shapes.solidBox(scene, m.origin + normal * 0.015f, lie, {half, 0.01f, half}, Vec4{0.40f, 1.00f, 0.60f, 1.0f}, 0.6f);
                m_shapes.solidBox(scene, m.origin + normal * 0.03f, lie, {0.07f, 0.02f, 0.07f}, Vec4{0.92f, 0.92f, 1.00f, 1.0f}, 0.9f);
                break;
            }
            case ManifestationKind::ElementBolt: {
                const Vec4 color = m.reflections > 0u ? mix(elementColor(m.element), kWhite, 0.6f) : elementColor(m.element);
                if (m.element == Element::Lightning) {
                    // A jagged line behind the head of the bolt.
                    Vec3 previous = m.position;
                    for (u32 k = 1; k <= 6u; ++k) {
                        const f32 back = 0.35f * static_cast<f32>(k);
                        const f32 j    = 0.14f * (flicker(m_time * 3.0f, k + index) - 0.5f) * 2.0f;
                        const Vec3 p   = m.position - m.direction * back + m.lateral * j + Vec3{0.0f, 0.12f * (flicker(m_time * 2.3f, k * 3u) - 0.5f), 0.0f};
                        m_shapes.line(scene, previous, p, color, 0.03f);
                        previous = p;
                    }
                    m_shapes.solidBox(scene, m.position, Quat::fromAxisAngle(m.direction, m_time * 20.0f), {0.07f, 0.07f, 0.07f}, kWhite);
                } else {
                    const f32 size = 0.10f * (0.8f + 0.25f * std::min(m.intensity, 3.0f));
                    m_shapes.solidBox(scene, m.position, Quat::fromAxisAngle(m.direction, m_time * 9.0f), {size, size, size},
                                      m.element == Element::Fire ? mix(kFlameEdge, kFlameCore, flicker(m_time, index)) : color, 0.6f);
                    m_shapes.line(scene, m.position - m.direction * 0.12f, m.position - m.direction * 1.1f, dim(color, 0.7f), 0.04f);
                    m_shapes.sphere(scene, m.position, m.slashRadius + 0.05f, dim(color, 0.6f), 0.012f, 10);
                }
                break;
            }
            case ManifestationKind::ElementZone: {
                f32 life = 1.0f;
                if (m.duration > 0.0f) {
                    const f32 left = std::max(m.duration - m.age, 0.0f);
                    life           = 0.4f + 0.6f * std::min(left / m.duration, 1.0f);
                    if (left < 0.8f && std::fmod(m_time, 0.2f) < 0.08f) {
                        life *= 0.5f;
                    }
                }
                const Vec4 color = dim(elementColor(m.element), life);
                m_shapes.sphere(scene, m.center, m.radius, color, 0.022f, 28);
                m_shapes.sphere(scene, m.center, m.coreRadius, mix(color, kWhite, 0.4f), 0.016f, 14);
                for (u32 i = 0; i < 8u; ++i) {
                    const f32 a = 2.39996f * static_cast<f32>(i) + static_cast<f32>(index);
                    const f32 r = m.radius * (0.15f + 0.6f * scatter(i + index));
                    const f32 f = flicker(m_time, i + 3u * index);
                    const Vec3 p = m.center + Vec3{std::cos(a) * r, -0.5f * m.radius * scatter(i + 2u), std::sin(a) * r};
                    if (m.element == Element::Fire) {
                        const f32 h = (0.25f + 0.7f * f) * m.radius * 0.6f * life;
                        m_shapes.solidBox(scene, p + Vec3{0.0f, 0.5f * h, 0.0f}, Quat::fromAxisAngle(Vec3::unitY(), a + m_time), {0.06f, 0.5f * h, 0.06f},
                                          mix(kFlameEdge, kFlameCore, f));
                    } else {
                        // Crystals: thin shards, slowly turning.
                        const Quat turn = Quat::fromAxisAngle(Vec3{std::cos(a), 0.6f, std::sin(a)}.normalized(), 0.8f * m_time + a);
                        m_shapes.solidBox(scene, p + Vec3{0.0f, 0.5f * m.radius * f, 0.0f}, turn, {0.015f, 0.16f * life, 0.05f}, kFrostColor, 0.9f);
                    }
                }
                break;
            }
            case ManifestationKind::WindGust: {
                // Streaks running down the column.
                Vec3 side = Vec3::cross(m.direction, Vec3::unitY());
                side      = side.lengthSquared() > 1.0e-4f ? side.normalized() : Vec3::unitX();
                const Vec3 over = Vec3::cross(side, m.direction);
                for (u32 i = 0; i < 26u; ++i) {
                    const f32 phase = std::fmod(m_time * 2.4f + scatter(i), 1.0f);
                    const f32 a     = 2.39996f * static_cast<f32>(i);
                    const f32 r     = m.radius * (0.15f + 0.75f * scatter(i + 9u));
                    const Vec3 from = m.origin + m.direction * (phase * m.range) + (side * std::cos(a) + over * std::sin(a)) * r;
                    m_shapes.line(scene, from, from + m.direction * 1.6f, dim(kWindColor, 0.35f + 0.65f * (1.0f - phase)), 0.035f);
                }
                m_shapes.circle(scene, m.origin + m.direction * 0.5f, side, over, m.radius, dim(kWindColor, 0.6f), 0.014f, 24);
                break;
            }
            default:
                break;
        }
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
        const f32 charge = std::clamp(game.charge() / std::max(game.absorberCapacity(), 1.0f), 0.0f, 1.0f);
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

void ArcanaVisuals::drawBursts(Scene& scene, f32 frameDt, bool bench) {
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
        if (!bench) {
            // The village look of what is not a spell: a struck thing throws a few
            // sparks that fall; a wound, a refusal or a defeat is the HUD's to tell
            // (the bench's red shards and crossed rings do not belong in the village);
            // something learnt or given rises as motes. Spells keep their shapes.
            bool drawn = true;
            switch (burst.feedback.kind) {
                case Feedback::Kind::MeleeHit:
                case Feedback::Kind::SlashImpact:
                case Feedback::Kind::Thrown:
                case Feedback::Kind::Blocked:
                case Feedback::Kind::GuardBreak: {
                    const f32 hard  = std::clamp(burst.feedback.magnitude / 300.0f, 0.3f, 1.2f);
                    const u32 count = burst.feedback.kind == Feedback::Kind::Thrown ? 4u : 9u;
                    for (u32 k = 0; k < count; ++k) {
                        const u32 id   = static_cast<u32>(i) * 13u + k;
                        const Vec3 out = Vec3{scatter(id) - 0.5f, 0.35f + 0.65f * scatter(id + 3u), scatter(id + 5u) - 0.5f}.normalized();
                        const f32 v    = (1.6f + 1.8f * scatter(id + 9u)) * hard;
                        const f32 age  = burst.age;
                        const Vec3 at  = p + out * (v * age) - Vec3{0.0f, 4.9f * age * age, 0.0f};
                        const Vec3 vel = out * v - Vec3{0.0f, 9.8f * age, 0.0f};
                        m_shapes.line(scene, at - vel * 0.018f, at, dim(kSpark, 0.25f + 0.75f * fade), 0.0045f);
                    }
                    break;
                }
                case Feedback::Kind::PlayerHit:
                case Feedback::Kind::Damage:
                case Feedback::Kind::Defeated:
                case Feedback::Kind::Refused:
                    break;
                case Feedback::Kind::Progress:
                case Feedback::Kind::Acquired: {
                    const Vec4 color = burst.feedback.kind == Feedback::Kind::Progress ? Vec4{1.9f, 1.5f, 0.6f, 1.0f} : kMote;
                    for (u32 k = 0; k < 10u; ++k) {
                        const u32 id = static_cast<u32>(i) * 19u + k;
                        const f32 a  = scatter(id) * math::kTwoPi + t * 3.0f;
                        const f32 r  = 0.25f + 0.2f * scatter(id + 4u);
                        mote(scene, p + Vec3{std::cos(a) * r, 0.1f + (0.6f + 0.8f * scatter(id + 8u)) * t, std::sin(a) * r}, 0.012f * fade + 0.004f,
                             dim(color, 0.3f + 0.7f * fade), id);
                    }
                    break;
                }
                default:
                    drawn = false;
                    break;
            }
            if (drawn) {
                ++i;
                continue;
            }
        }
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
            case Feedback::Kind::Flame: {
                // Sparks thrown upwards and a ring that opens.
                const Vec4 color = dim(mix(kFlameCore, kFlameEdge, t), 0.4f + 0.6f * fade);
                for (const Vec3& spoke : kSpokes) {
                    const Vec3 out = Vec3{spoke.x, std::fabs(spoke.y) + 0.5f, spoke.z};
                    m_shapes.line(scene, p + out * (0.7f * t), p + out * (0.7f * t + 0.3f * fade), color, 0.035f);
                }
                m_shapes.circle(scene, p, Vec3::unitX(), Vec3::unitZ(), 0.2f + 0.8f * t, color, 0.025f, 18);
                break;
            }
            case Feedback::Kind::Smoke: {
                const Vec4 color = dim({0.45f, 0.45f, 0.48f, 1.0f}, 0.3f + 0.7f * fade);
                m_shapes.circle(scene, p + Vec3{0.0f, 0.3f + 1.0f * t, 0.0f}, Vec3::unitX(), Vec3::unitZ(), 0.25f + 0.5f * t, color, 0.04f, 16);
                m_shapes.circle(scene, p + Vec3{0.0f, 0.1f + 0.7f * t, 0.0f}, Vec3::unitX(), Vec3::unitZ(), 0.18f + 0.35f * t, color, 0.03f, 16);
                break;
            }
            case Feedback::Kind::Frost: {
                // A six-pointed star that grows, and a ring on the ground.
                const Vec4 color = dim(kFrostColor, 0.4f + 0.6f * fade);
                const f32 reach  = 0.25f + 0.9f * t;
                for (u32 k = 0; k < 3u; ++k) {
                    const f32 a    = math::kPi * static_cast<f32>(k) / 3.0f;
                    const Vec3 arm = Vec3{std::cos(a), 0.0f, std::sin(a)} * reach;
                    m_shapes.line(scene, p - arm, p + arm, color, 0.03f);
                }
                m_shapes.line(scene, p - Vec3{0.0f, 0.5f * reach, 0.0f}, p + Vec3{0.0f, 0.5f * reach, 0.0f}, color, 0.03f);
                m_shapes.circle(scene, p, Vec3::unitX(), Vec3::unitZ(), reach, color, 0.02f, 20);
                break;
            }
            case Feedback::Kind::Splash: {
                const Vec4 color = dim(kWaterColor, 0.4f + 0.6f * fade);
                m_shapes.circle(scene, p, Vec3::unitX(), Vec3::unitZ(), 0.2f + 1.1f * t, color, 0.03f, 22);
                for (u32 k = 0; k < 6u; ++k) {
                    const f32 a    = 1.0472f * static_cast<f32>(k);
                    const Vec3 out = Vec3{std::cos(a) * 0.5f, 1.0f, std::sin(a) * 0.5f};
                    m_shapes.line(scene, p + out * (0.6f * t), p + out * (0.6f * t + 0.2f * fade) - Vec3{0.0f, 0.9f * t * t, 0.0f}, color, 0.03f);
                }
                break;
            }
            case Feedback::Kind::Progress: {
                // A skill reached a new level: gold rings that rise and widen.
                const Vec4 color = dim({1.0f, 0.82f, 0.3f, 1.0f}, 0.4f + 0.6f * fade);
                for (u32 k = 0; k < 3u; ++k) {
                    const f32 lift = 0.25f * static_cast<f32>(k) + 0.9f * t - 0.4f;
                    m_shapes.circle(scene, p + Vec3{0.0f, lift, 0.0f}, Vec3::unitX(), Vec3::unitZ(), 0.25f + 0.5f * t + 0.08f * static_cast<f32>(k), color,
                                    0.025f, 20);
                }
                break;
            }
            case Feedback::Kind::Acquired: {
                // A source gave something: a column of light over its stone.
                const Vec4 color = dim({0.75f, 0.9f, 1.0f, 1.0f}, 0.4f + 0.6f * fade);
                m_shapes.line(scene, p, p + Vec3{0.0f, 1.0f + 1.6f * t, 0.0f}, color, 0.04f);
                m_shapes.circle(scene, p + Vec3{0.0f, 0.15f, 0.0f}, Vec3::unitX(), Vec3::unitZ(), 0.3f + 0.7f * t, color, 0.025f, 20);
                break;
            }
            case Feedback::Kind::Arc: {
                // Charge that jumped from p along dir (its whole length): a
                // jagged line that flickers and fades. Thicker for more charge.
                const f32 length = dir.length();
                if (length > 1.0e-3f) {
                    const Vec3 along = dir / length;
                    Vec3 side        = Vec3::cross(along, Vec3::unitY());
                    side             = side.lengthSquared() > 1.0e-4f ? side.normalized() : Vec3::unitX();
                    const Vec3 over  = Vec3::cross(side, along);
                    const Vec4 color = dim(kSparkColor, 0.35f + 0.65f * fade);
                    const f32 width  = 0.02f + 0.03f * std::clamp(burst.feedback.magnitude / 100.0f, 0.0f, 1.0f);
                    const u32 seed   = static_cast<u32>(i) * 17u + static_cast<u32>(burst.age * 40.0f);
                    Vec3 previous    = p;
                    constexpr u32 kSegments = 6u;
                    for (u32 k = 1; k <= kSegments; ++k) {
                        const f32 s = static_cast<f32>(k) / static_cast<f32>(kSegments);
                        Vec3 point  = p + dir * s;
                        if (k < kSegments) {
                            const f32 wobble = 0.12f * std::min(length, 2.0f);
                            point += side * (wobble * (scatter(seed + k) - 0.5f) * 2.0f) + over * (wobble * (scatter(seed + 7u * k) - 0.5f) * 2.0f);
                        }
                        m_shapes.line(scene, previous, point, color, width);
                        previous = point;
                    }
                }
                m_shapes.sphere(scene, p + dir, 0.12f + 0.2f * fade, dim(kSparkColor, fade), 0.02f, 10);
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
    for (const EntityHandle h : m_swordParts) {
        if (Entity* e = scene.get(h)) e->visible = false; // drawSword shows them when the sword is drawn
    }
    drawSword(scene, game, view);
    drawTelekinesis(scene, game, world, view);
    drawFields(scene, game, world);
    drawSlashes(scene, game);
    drawFixtures(scene, game, world, view);
    drawElements(scene, game, world, view);
    drawElementalManifestations(scene, game);
    drawPlayerEffects(scene, game, view);
    if (!view.screenHud) drawVitals(scene, game, view);
    drawBursts(scene, std::max(frameDt, 0.0f), view.bench);
    m_shapes.end(scene);
}

} // namespace agi::sandbox
