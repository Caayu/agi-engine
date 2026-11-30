#include "agi/arcana/Arcana.hpp"

#include "agi/motion/CharacterController.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace agi::arcana {

namespace {

using math::Quat;
using math::Vec3;

constexpr f32 kInfinity = std::numeric_limits<f32>::infinity();
// Braking a held body is assumed to have at least this much (m/s^2), so one
// too heavy to lift is still dragged towards the hold point (at about 0.3 m/s)
// instead of freezing.
constexpr f32 kMinCarryAcceleration = 2.5f;
// Change of field gravity (m/s^2) a sleeping body is not woken for. A body
// falls asleep below 0.045 m/s, so it moves under 0.4 mm (0.8 mm at a 60 Hz
// tick) between the gravity it was last given and the pose it froze at; the
// steepest field allowed (maxRadialAcceleration over a 1 m core) changes by
// under 0.05 m/s^2 over that distance.
constexpr f32 kSleeperGravityTolerance = 0.1f;

[[nodiscard]] bool isFinite(f32 v) noexcept { return std::isfinite(v); }
[[nodiscard]] bool isFinite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
[[nodiscard]] bool isFinite(const Quat& q) noexcept {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}
[[nodiscard]] bool sameVec(const Vec3& a, const Vec3& b) noexcept { return a.x == b.x && a.y == b.y && a.z == b.z; }

[[nodiscard]] Vec3 clampLength(const Vec3& v, f32 maxLength) noexcept {
    const f32 lengthSq = v.lengthSquared();
    if (lengthSq <= maxLength * maxLength) {
        return v;
    }
    return v * (maxLength / std::sqrt(lengthSq));
}

// Unit vector across `direction`, as level as `up` allows: the span of a cut.
[[nodiscard]] Vec3 lateralFor(const Vec3& direction, const Vec3& up) noexcept {
    Vec3 lateral = Vec3::cross(up, direction);
    if (lateral.lengthSquared() < 1.0e-6f) {
        lateral = Vec3::cross(Vec3::unitX(), direction);
    }
    if (lateral.lengthSquared() < 1.0e-6f) {
        lateral = Vec3::cross(Vec3::unitZ(), direction);
    }
    return lateral.normalized();
}

[[nodiscard]] f32 pointSegmentDistanceSq(const Vec3& p, const Vec3& a, const Vec3& b) noexcept {
    const Vec3 ab    = b - a;
    const f32 lenSq  = ab.lengthSquared();
    const f32 t      = lenSq > 1.0e-12f ? std::clamp(Vec3::dot(p - a, ab) / lenSq, 0.0f, 1.0f) : 0.0f;
    return (p - (a + ab * t)).lengthSquared();
}

// Squared distance between segments [p1, q1] and [p2, q2] (either may be a point).
[[nodiscard]] f32 segmentSegmentDistanceSq(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2) noexcept {
    const Vec3 d1 = q1 - p1;
    const Vec3 d2 = q2 - p2;
    const Vec3 r  = p1 - p2;
    const f32 a   = d1.lengthSquared();
    const f32 e   = d2.lengthSquared();
    const f32 f   = Vec3::dot(d2, r);
    constexpr f32 kTiny = 1.0e-10f;
    f32 s = 0.0f;
    f32 t = 0.0f;
    if (a <= kTiny && e <= kTiny) {
        return r.lengthSquared();
    }
    if (a <= kTiny) {
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const f32 c = Vec3::dot(d1, r);
        if (e <= kTiny) {
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const f32 b     = Vec3::dot(d1, d2);
            const f32 denom = a * e - b * b;
            s = denom > kTiny ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    return ((p1 + d1 * s) - (p2 + d2 * t)).lengthSquared();
}

// I * v for a body, from the inverse inertia it stores (diagonal in body space).
[[nodiscard]] Vec3 applyInertia(const RigidBody& body, const Vec3& v) noexcept {
    const Vec3 local = body.rotation.conjugate().rotate(v);
    const Vec3& inv  = body.localInvInertia;
    const Vec3 scaled{inv.x > 0.0f ? local.x / inv.x : 0.0f,
                      inv.y > 0.0f ? local.y / inv.y : 0.0f,
                      inv.z > 0.0f ? local.z / inv.z : 0.0f};
    return body.rotation.rotate(scaled);
}

} // namespace

std::string_view manifestationKindName(ManifestationKind kind) noexcept {
    switch (kind) {
        case ManifestationKind::Telekinesis:  return "telecinese";
        case ManifestationKind::GravityField: return "campo gravitacional";
        case ManifestationKind::EnergySlash:  return "corte de energia";
        case ManifestationKind::Enhancement:  return "aprimoramento";
        case ManifestationKind::ElementBolt:  return "projétil elemental";
        case ManifestationKind::ElementZone:  return "zona elemental";
        case ManifestationKind::WindGust:     return "rajada de vento";
        case ManifestationKind::GravityShift: return "reorientação gravitacional";
    }
    return "?";
}

std::string_view elementName(Element element) noexcept {
    switch (element) {
        case Element::Fire:      return "fogo";
        case Element::Frost:     return "gelo";
        case Element::Lightning: return "raio";
        case Element::Water:     return "água";
    }
    return "?";
}

u8 defaultBoltEligibility(Element element) noexcept {
    return element == Element::Water ? static_cast<u8>(kNullifiable | kReflectable) : kEligibleAll;
}

std::string_view endReasonName(EndReason reason) noexcept {
    switch (reason) {
        case EndReason::Released:   return "solta";
        case EndReason::Thrown:     return "arremessada";
        case EndReason::Expired:    return "expirada";
        case EndReason::Nullified:  return "anulada";
        case EndReason::Absorbed:   return "absorvida";
        case EndReason::TargetLost: return "alvo perdido";
        case EndReason::OutOfRange: return "fora de alcance";
        case EndReason::Impact:     return "impacto";
        case EndReason::Blocked:    return "bloqueada";
        case EndReason::Replaced:   return "substituída";
        case EndReason::Exhausted:  return "esgotada";
        case EndReason::Reset:      return "reinício";
    }
    return "?";
}

ArcanaWorld::ArcanaWorld(PhysicsWorld& world, const ArcanaConfig& config)
    : m_world(&world), m_config(config) {
    m_events.reserve(kMaxEvents);
    m_slashContacts.reserve(kMaxManifestations);
    m_elementContacts.reserve(kMaxManifestations);
    m_pendingZones.reserve(kMaxManifestations);
    m_items.reserve(32);
}

// ---------------------------------------------------------------------------
// Store
// ---------------------------------------------------------------------------
Vec3 ArcanaWorld::positionOf(const Manifestation& m) const noexcept {
    switch (m.kind) {
        case ManifestationKind::Telekinesis: {
            const RigidBody* body = m_world->getBody(m.target);
            return body != nullptr ? body->position : m.holdPoint;
        }
        case ManifestationKind::GravityField: return m.center;
        case ManifestationKind::EnergySlash:  return m.position;
        case ManifestationKind::Enhancement:  return m.origin;
        case ManifestationKind::ElementBolt:  return m.position;
        case ManifestationKind::ElementZone:  return m.center;
        case ManifestationKind::WindGust:     return m.origin;
        case ManifestationKind::GravityShift: return m.origin;
    }
    return m.origin;
}

namespace {
[[nodiscard]] bool travels(ManifestationKind kind) noexcept {
    return kind == ManifestationKind::EnergySlash || kind == ManifestationKind::ElementBolt || kind == ManifestationKind::WindGust;
}
} // namespace

void ArcanaWorld::pushEvent(EventType type, const Manifestation& m, ManifestationHandle handle, CasterId actor,
                            const Vec3& position, const Vec3& direction, f32 magnitude, BodyHandle body, EndReason reason) {
    if (m_events.size() >= kMaxEvents) {
        ++m_stats.eventsDropped; // nobody is reading: keep the list bounded
        return;
    }
    ArcanaEvent event{};
    event.type          = type;
    event.kind          = m.kind;
    event.element       = m.element;
    event.reason        = reason;
    event.manifestation = handle;
    event.serial        = m.serial;
    event.source        = m.source;
    event.owner         = m.owner;
    event.actor         = actor;
    event.body          = body;
    event.position      = position;
    event.direction     = direction;
    event.magnitude     = magnitude;
    m_events.push_back(event); // capacity reserved in the constructor
}

// A slash ends at its contact and update() steps each slash once, so the list
// holds at most one entry per manifestation: the reserved capacity is never
// exceeded and nothing here can be lost.
void ArcanaWorld::pushContact(SlashContactKind kind, const Manifestation& m, CasterId character, BodyHandle body,
                              const Vec3& point, f32 impulse) noexcept {
    if (m_slashContacts.size() >= m_slashContacts.capacity()) {
        return; // unreachable by the argument above; kept so that noexcept holds whatever happens
    }
    SlashContact contact{};
    contact.kind        = kind;
    contact.reflections = m.reflections;
    contact.serial      = m.serial;
    contact.source      = m.source;
    contact.owner       = m.owner;
    contact.character   = character;
    contact.body        = body;
    contact.point       = point;
    contact.direction   = m.direction;
    contact.intensity   = m.intensity;
    contact.impulse     = impulse;
    m_slashContacts.push_back(contact);
}

ManifestationHandle ArcanaWorld::add(const Manifestation& m) {
    if (m_items.size() >= kMaxManifestations) {
        return {};
    }
    Manifestation item = m;
    item.serial        = m_nextSerial++;
    const ManifestationHandle handle = m_items.insert(item);
    ++m_stats.castTotal;
    ++m_stats.active[static_cast<usize>(item.kind)];
    rebuildFieldOrder();
    pushEvent(EventType::Cast, item, handle, item.source, positionOf(item),
              travels(item.kind) ? item.direction : Vec3::zero(), item.intensity, item.target);
    return handle;
}

// What an elemental manifestation keeps in the ElementWorld goes with it, at
// once: an ended zone heats nothing in the next update, an ended gust pushes
// nothing in the next step. What they already did is not theirs to take back.
void ArcanaWorld::releaseElemental(const Manifestation& m) noexcept {
    if (m_elements == nullptr) {
        return;
    }
    if (!m.heat.isNull()) {
        m_elements->removeHeatSource(m.heat);
    }
    if (!m.wind.isNull()) {
        m_elements->removeWind(m.wind);
    }
}

bool ArcanaWorld::end(ManifestationHandle handle, EndReason reason, CasterId actor) {
    const Manifestation* m = m_items.get(handle);
    if (m == nullptr) {
        return false;
    }
    const ManifestationKind kind = m->kind;
    pushEvent(EventType::Ended, *m, handle, actor, positionOf(*m),
              travels(kind) ? m->direction : Vec3::zero(), m->energy, m->target, reason);
    releaseElemental(*m);
    m_items.erase(handle);
    ++m_stats.endedTotal;
    --m_stats.active[static_cast<usize>(kind)];
    rebuildFieldOrder(); // dense indices moved
    if (kind == ManifestationKind::GravityField) {
        if (m_inUpdate) {
            m_fieldsDirty = true;
        } else {
            applyFieldsToBodies(); // what was only inside it gets the world's gravity back now
        }
    }
    return true;
}

u32 ArcanaWorld::endAll(CasterId owner, ManifestationKind kind, EndReason reason) {
    u32 ended = 0;
    for (usize i = 0; i < m_items.size();) {
        const Manifestation& m = m_items.atDense(i);
        if (m.owner == owner && m.kind == kind) {
            end(m_items.handleAt(i), reason, owner);
            ++ended;
        } else {
            ++i;
        }
    }
    return ended;
}

void ArcanaWorld::clear() {
    m_stats.endedTotal += static_cast<u32>(m_items.size());
    for (const Manifestation& m : m_items.dense()) {
        releaseElemental(m);
    }
    m_items.clear();
    m_events.clear();
    m_slashContacts.clear();
    m_elementContacts.clear();
    m_pendingZones.clear();
    m_guardOutcome = {};
    m_fieldOrder.clear();
    m_stats.active = {};
    // Bodies of a world that was itself cleared are gone: their handles are
    // stale and getBodyMut() returns nothing.
    for (const u64 bits : m_affected) {
        if (RigidBody* body = m_world->getBodyMut(BodyHandle::fromBits(bits))) {
            body->hasGravityOverride = false;
            body->gravityOverride    = Vec3::zero();
        }
    }
    m_affected.clear();
    m_stats.bodiesUnderFields = 0;
    m_fieldsDirty             = false;
}

void ArcanaWorld::enforceLimit(CasterId owner, ManifestationKind kind, u32 limit) {
    for (;;) {
        u32 count                 = 0;
        u32 oldestSerial          = 0;
        ManifestationHandle oldest{};
        for (usize i = 0; i < m_items.size(); ++i) {
            const Manifestation& m = m_items.atDense(i);
            if (m.owner != owner || m.kind != kind) {
                continue;
            }
            ++count;
            if (oldest.isNull() || m.serial < oldestSerial) {
                oldest       = m_items.handleAt(i);
                oldestSerial = m.serial;
            }
        }
        if (count < std::max(limit, 1u)) {
            return;
        }
        end(oldest, EndReason::Replaced, owner);
    }
}

ManifestationHandle ArcanaWorld::find(CasterId owner, ManifestationKind kind) const noexcept {
    ManifestationHandle newest{};
    u32 newestSerial = 0;
    for (usize i = 0; i < m_items.size(); ++i) {
        const Manifestation& m = m_items.atDense(i);
        if (m.owner == owner && m.kind == kind && (newest.isNull() || m.serial > newestSerial)) {
            newest       = m_items.handleAt(i);
            newestSerial = m.serial;
        }
    }
    return newest;
}

// ---------------------------------------------------------------------------
// Casting
// ---------------------------------------------------------------------------
ManifestationHandle ArcanaWorld::castTelekinesis(CasterId caster, const TelekinesisDesc& desc) {
    const RigidBody* body = m_world->getBody(desc.target);
    if (body == nullptr || !body->hasFiniteMass() || !isFinite(desc.anchor) || !isFinite(desc.holdPoint) ||
        !isFinite(desc.intensity) || desc.intensity <= 0.0f) {
        return {};
    }
    const f32 range = m_config.telekinesisRange;
    if ((body->position - desc.anchor).lengthSquared() > range * range) {
        return {};
    }
    // One body answers to one hold: a new one takes it over.
    for (usize i = 0; i < m_items.size();) {
        const Manifestation& m = m_items.atDense(i);
        if (m.kind == ManifestationKind::Telekinesis && m.target == desc.target) {
            end(m_items.handleAt(i), EndReason::Replaced, caster);
        } else {
            ++i;
        }
    }
    enforceLimit(caster, ManifestationKind::Telekinesis, 1u);

    if (m_config.sweepHeldBodies && !m_world->getBody(desc.target)->sweptCcd) {
        m_world->getBodyMut(desc.target)->sweptCcd = true;
    }
    body = m_world->getBody(desc.target);
    Manifestation m{};
    m.kind          = ManifestationKind::Telekinesis;
    m.eligibility   = desc.eligibility;
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.telekinesisEnergy * desc.intensity;
    m.origin        = body->position;
    m.target        = desc.target;
    m.anchor        = desc.anchor;
    m.holdPoint     = desc.holdPoint;
    m.holdRotation  = body->rotation;
    return add(m);
}

ManifestationHandle ArcanaWorld::castGravityField(CasterId caster, const GravityFieldDesc& desc) {
    if (!isFinite(desc.center) || !isFinite(desc.radius) || desc.radius <= 0.0f || !isFinite(desc.scale) ||
        !isFinite(desc.direction) || !isFinite(desc.strength) || desc.strength < 0.0f || !isFinite(desc.duration) ||
        !isFinite(desc.intensity) || desc.intensity <= 0.0f) {
        return {};
    }
    enforceLimit(caster, ManifestationKind::GravityField, m_config.maxFieldsPerCaster);

    Manifestation m{};
    m.kind          = ManifestationKind::GravityField;
    m.eligibility   = desc.eligibility;
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.fieldEnergy * desc.intensity;
    m.duration      = desc.duration;
    m.origin        = desc.center;
    m.mode          = desc.mode;
    m.center        = desc.center;
    m.radius        = desc.radius;
    m.scale         = desc.scale;
    m.direction     = desc.direction.normalized(); // zero stays zero
    m.strength      = desc.strength;
    m.coreRadius    = std::min(std::max(m_config.fieldCoreMin, m_config.fieldCoreFraction * desc.radius), desc.radius);
    m.edgeWidth     = fieldEdgeWidth(desc.radius);
    return add(m);
}

ManifestationHandle ArcanaWorld::castEnergySlash(CasterId caster, const EnergySlashDesc& desc) {
    const Vec3 direction = desc.direction.normalized();
    if (!isFinite(desc.origin) || !isFinite(desc.direction) || direction.lengthSquared() < 0.5f || !isFinite(desc.up) ||
        !isFinite(desc.speed) || desc.speed <= 0.0f || !isFinite(desc.range) || desc.range <= 0.0f ||
        !isFinite(desc.halfSpan) || desc.halfSpan < 0.0f || !isFinite(desc.radius) || desc.radius <= 0.0f ||
        !isFinite(desc.intensity) || desc.intensity <= 0.0f) {
        return {};
    }
    enforceLimit(caster, ManifestationKind::EnergySlash, m_config.maxSlashesPerCaster);

    Manifestation m{};
    m.kind          = ManifestationKind::EnergySlash;
    m.eligibility   = desc.eligibility;
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.slashEnergy * desc.intensity;
    m.origin        = desc.origin;
    m.position      = desc.origin;
    m.direction     = direction;
    m.lateral       = lateralFor(direction, desc.up);
    m.speed         = desc.speed;
    m.range         = desc.range;
    m.halfSpan      = desc.halfSpan;
    m.slashRadius   = desc.radius;
    return add(m);
}

ManifestationHandle ArcanaWorld::castEnhancement(CasterId caster, const EnhancementDesc& desc) {
    if (caster == kNoCaster || !isFinite(desc.duration) || !isFinite(desc.speedScale) || desc.speedScale < 0.0f ||
        !isFinite(desc.jumpScale) || desc.jumpScale < 0.0f || !isFinite(desc.strengthScale) || desc.strengthScale < 0.0f ||
        !isFinite(desc.intensity) || desc.intensity <= 0.0f) {
        return {};
    }
    // Casting again replaces the running one: the scales never stack.
    enforceLimit(caster, ManifestationKind::Enhancement, 1u);

    Manifestation m{};
    m.kind          = ManifestationKind::Enhancement;
    m.eligibility   = desc.eligibility;
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.enhancementEnergy * desc.intensity;
    m.duration      = desc.duration;
    m.speedScale    = desc.speedScale;
    m.jumpScale     = desc.jumpScale;
    m.strengthScale = desc.strengthScale;
    return add(m);
}

ManifestationHandle ArcanaWorld::castGravityShift(CasterId caster, const GravityShiftDesc& desc) {
    const Vec3 down = desc.direction.normalized();
    if (caster == kNoCaster || !isFinite(desc.direction) || !isFinite(down) || down.lengthSquared() < 0.5f || !isFinite(desc.scale) ||
        desc.scale < 0.0f || desc.scale > m_config.maxShiftScale || !isFinite(desc.duration) || !isFinite(desc.intensity) ||
        desc.intensity <= 0.0f) {
        return {};
    }
    // Casting again replaces the running one: a character has one "down" of its own.
    enforceLimit(caster, ManifestationKind::GravityShift, 1u);

    Manifestation m{};
    m.kind          = ManifestationKind::GravityShift;
    m.eligibility   = desc.eligibility;
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.shiftEnergy * desc.intensity;
    m.duration      = desc.duration;
    m.origin        = isFinite(desc.anchor) ? desc.anchor : Vec3::zero();
    m.direction     = down;
    m.scale         = desc.scale;
    return add(m);
}

// ---------------------------------------------------------------------------
// Elemental casts (v0.6.2)
// ---------------------------------------------------------------------------
// How hot a blaze or how cold a magical cold of this intensity is: the
// intensity scales its distance from the world's temperature.
f32 ArcanaWorld::elementTemperature(Element element, f32 intensity) const noexcept {
    const f32 ambient = m_elements != nullptr ? m_elements->config().ambientTemperature : 15.0f;
    const f32 base    = element == Element::Frost ? m_config.frostTemperature : m_config.fireTemperature;
    return std::clamp(ambient + (base - ambient) * intensity, -270.0f, 2500.0f);
}

ManifestationHandle ArcanaWorld::castElementBolt(CasterId caster, const ElementBoltDesc& desc) {
    const Vec3 direction = desc.direction.normalized();
    if (m_elements == nullptr || static_cast<usize>(desc.element) >= kElementCount || !isFinite(desc.origin) ||
        !isFinite(desc.direction) || direction.lengthSquared() < 0.5f || !isFinite(desc.intensity) || desc.intensity <= 0.0f) {
        return {};
    }
    enforceLimit(caster, ManifestationKind::ElementBolt, m_config.maxBoltsPerCaster);

    Manifestation m{};
    m.kind          = ManifestationKind::ElementBolt;
    m.element       = desc.element;
    m.eligibility   = desc.eligibility == kElementDefaultEligibility ? defaultBoltEligibility(desc.element)
                                                                     : static_cast<u8>(desc.eligibility & kEligibleAll);
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.boltEnergy * desc.intensity;
    m.origin        = desc.origin;
    m.position      = desc.origin;
    m.direction     = direction;
    m.lateral       = lateralFor(direction, Vec3::up());
    m.speed         = std::max(desc.element == Element::Lightning ? m_config.lightningSpeed : m_config.boltSpeed, 0.1f);
    m.range         = std::max(m_config.boltRange, 0.1f);
    m.halfSpan      = 0.0f;
    m.slashRadius   = std::max(m_config.boltRadius, 0.01f);
    return add(m);
}

ManifestationHandle ArcanaWorld::makeZone(Element element, const Vec3& center, f32 intensity, f32 duration, u8 eligibility,
                                          CasterId source, CasterId owner) {
    if (m_elements == nullptr || (element != Element::Fire && element != Element::Frost)) {
        return {};
    }
    enforceLimit(owner, ManifestationKind::ElementZone, m_config.maxZonesPerCaster);
    if (m_items.size() >= kMaxManifestations) {
        return {};
    }
    elements::HeatSourceDesc heat{};
    heat.position    = center;
    heat.radius      = std::max(m_config.zoneRadius, 0.05f);
    heat.temperature = elementTemperature(element, intensity);
    heat.conductance = std::max(m_config.zoneConductance, 0.0f);
    heat.duration    = 0.0f; // it lasts exactly as long as the manifestation does
    heat.by          = {owner, source};
    const elements::HeatSourceHandle held = m_elements->addHeatSource(heat);
    if (held.isNull()) {
        return {}; // no room for another source: the zone is not cast
    }
    Manifestation m{};
    m.kind          = ManifestationKind::ElementZone;
    m.element       = element;
    m.eligibility   = static_cast<u8>(eligibility & (kNullifiable | kAbsorbable)); // a place is not sent back
    m.source        = source;
    m.owner         = owner;
    m.intensity     = intensity;
    m.castIntensity = intensity;
    m.energy        = m_config.zoneEnergy * intensity;
    m.duration      = duration > 0.0f ? duration : std::max(m_config.zoneDuration, 0.05f);
    m.origin        = center;
    m.center        = center;
    m.radius        = heat.radius;
    m.coreRadius    = std::clamp(m_config.zoneCoreFraction, 0.05f, 1.0f) * heat.radius;
    m.heat          = held;
    return add(m);
}

ManifestationHandle ArcanaWorld::castElementZone(CasterId caster, const ElementZoneDesc& desc) {
    if (!isFinite(desc.center) || !isFinite(desc.intensity) || desc.intensity <= 0.0f || !isFinite(desc.duration)) {
        return {};
    }
    return makeZone(desc.element, desc.center, desc.intensity, desc.duration, desc.eligibility, caster, caster);
}

ManifestationHandle ArcanaWorld::castWindGust(CasterId caster, const WindGustDesc& desc) {
    const Vec3 direction = desc.direction.normalized();
    if (m_elements == nullptr || !isFinite(desc.origin) || !isFinite(desc.direction) || direction.lengthSquared() < 0.5f ||
        !isFinite(desc.intensity) || desc.intensity <= 0.0f) {
        return {};
    }
    enforceLimit(caster, ManifestationKind::WindGust, m_config.maxGustsPerCaster);
    if (m_items.size() >= kMaxManifestations) {
        return {};
    }
    elements::WindDesc wind{};
    wind.origin    = desc.origin;
    wind.direction = direction;
    wind.length    = std::max(m_config.gustLength, 0.1f);
    wind.radius    = std::max(m_config.gustRadius, 0.05f);
    wind.speed     = std::max(m_config.gustSpeed, 0.0f) * std::sqrt(desc.intensity); // the force goes with the square of it
    wind.duration  = 0.0f;
    wind.by        = {caster, caster};
    const elements::WindHandle held = m_elements->addWind(wind);
    if (held.isNull()) {
        return {};
    }
    Manifestation m{};
    m.kind          = ManifestationKind::WindGust;
    m.eligibility   = static_cast<u8>(desc.eligibility & (kNullifiable | kAbsorbable)); // moving air is not sent back
    m.source        = caster;
    m.owner         = caster;
    m.intensity     = desc.intensity;
    m.castIntensity = desc.intensity;
    m.energy        = m_config.gustEnergy * desc.intensity;
    m.duration      = std::max(m_config.gustDuration, 0.02f);
    m.origin        = desc.origin;
    m.position      = desc.origin;
    m.direction     = direction;
    m.range         = wind.length;
    m.radius        = wind.radius;
    m.speed         = wind.speed;
    m.wind          = held;
    return add(m);
}

// ---------------------------------------------------------------------------
// Telekinesis
// ---------------------------------------------------------------------------
bool ArcanaWorld::setTelekinesisHold(ManifestationHandle handle, const Vec3& anchor, const Vec3& holdPoint,
                                     const Quat& holdRotation, const Vec3& holdVelocity) noexcept {
    Manifestation* m = m_items.get(handle);
    if (m == nullptr || m->kind != ManifestationKind::Telekinesis || !isFinite(anchor) || !isFinite(holdPoint) ||
        !isFinite(holdRotation) || !isFinite(holdVelocity)) {
        return false;
    }
    m->anchor       = anchor;
    m->holdPoint    = holdPoint;
    m->holdRotation = holdRotation.normalized();
    m->holdVelocity = holdVelocity;
    return true;
}

bool ArcanaWorld::throwTelekinesis(ManifestationHandle handle, const Vec3& direction) {
    const Manifestation* m = m_items.get(handle);
    const Vec3 dir         = direction.normalized();
    if (m == nullptr || m->kind != ManifestationKind::Telekinesis || !isFinite(direction) || dir.lengthSquared() < 0.5f) {
        return false;
    }
    RigidBody* body = m_world->getBodyMut(m->target);
    if (body == nullptr || !body->hasFiniteMass()) {
        end(handle, EndReason::TargetLost);
        return false;
    }
    // The same push for every body: a light one reaches the throw speed, a
    // heavy one leaves as fast as the impulse can make it.
    const f32 impulse = std::min(body->mass * m_config.telekinesisThrowSpeed, m_config.telekinesisThrowImpulse) * m->intensity;
    body->applyImpulse(dir * impulse);
    return end(handle, EndReason::Thrown, m->owner);
}

void ArcanaWorld::stepTelekinesis(ManifestationHandle handle, f32 dt) {
    Manifestation& m = *m_items.get(handle);
    const RigidBody* seen = m_world->getBody(m.target);
    if (seen == nullptr || !seen->hasFiniteMass()) {
        end(handle, EndReason::TargetLost);
        return;
    }
    const f32 reach = m_config.telekinesisRange * 1.25f;
    if ((seen->position - m.anchor).lengthSquared() > reach * reach) {
        end(handle, EndReason::OutOfRange);
        return;
    }
    RigidBody* body = m_world->getBodyMut(m.target);

    // Linear hold: a critically damped spring to the hold point. The gains are
    // those of the implicit Euler step of that spring, which is what the
    // physics integrator then performs with a constant force: stable for any
    // frequency and tick length, so no energy is created at the contacts.
    const f32 damping = std::max(m_config.telekinesisDamping, 0.0f);
    const f32 w       = math::kTwoPi * std::max(m_config.telekinesisFrequency, 0.01f);
    const f32 kp      = w * w;
    const f32 kd      = 2.0f * damping * w + kp * dt;
    const f32 denom   = 1.0f + 2.0f * damping * w * dt + kp * dt * dt;
    // Holding is also carrying the weight, inside the same force budget: what
    // is too heavy for it stays on the ground.
    const Vec3 gravity  = body->effectiveGravity(m_world->config().gravity);
    const f32 maxForce  = std::max(m_config.telekinesisMaxForce * m.intensity, 0.0f);
    // The spring approaches along v = (kp / kd) * error, braking at
    // (kp / kd) * v. The body is carried no faster than the force left after
    // its weight can brake that way: a light body is quick, a heavy one moves
    // slowly and neither swings past the hold point into what is behind it.
    // A far hold point pulls as one at the matching distance would.
    const f32 braking    = std::max(maxForce * body->invMass - gravity.length(), kMinCarryAcceleration);
    const f32 carrySpeed = std::min(m_config.telekinesisMaxCarrySpeed, braking * kd / kp);
    const Vec3 error     = clampLength(m.holdPoint - body->position, carrySpeed * kd / kp);
    const Vec3 target    = clampLength(m.holdVelocity, m_config.telekinesisMaxCarrySpeed);
    const Vec3 accel     = (error * kp + (target - body->linearVelocity) * kd) / denom;
    Vec3 force           = (accel - gravity) * body->mass;
    const f32 wanted    = force.length();
    m.load              = maxForce > 0.0f ? wanted / maxForce : kInfinity;
    if (wanted > maxForce) {
        force = force * (maxForce / wanted);
    }
    body->applyForce(force);

    if (!body->lockRotation) {
        Quat qe = m.holdRotation * body->rotation.conjugate();
        if (qe.w < 0.0f) {
            qe = {-qe.x, -qe.y, -qe.z, -qe.w}; // the short way round
        }
        const Vec3 axis{qe.x, qe.y, qe.z};
        const f32 sine    = axis.length();
        const Vec3 turn   = sine > 1.0e-6f ? axis * (2.0f * std::atan2(sine, qe.w) / sine) : Vec3::zero();
        const f32 wa      = math::kTwoPi * std::max(m_config.telekinesisAngularFrequency, 0.01f);
        const f32 kpa     = wa * wa;
        const f32 kda     = 2.0f * damping * wa + kpa * dt;
        const f32 denomA  = 1.0f + 2.0f * damping * wa * dt + kpa * dt * dt;
        const Vec3 alpha  = (turn * kpa - body->angularVelocity * kda) / denomA;
        const Vec3 torque = clampLength(applyInertia(*body, alpha), std::max(m_config.telekinesisMaxTorque * m.intensity, 0.0f));
        body->applyTorque(torque);
    }
}

// ---------------------------------------------------------------------------
// Gravity fields
// ---------------------------------------------------------------------------
void ArcanaWorld::rebuildFieldOrder() {
    m_fieldOrder.clear();
    for (usize i = 0; i < m_items.size(); ++i) {
        const Manifestation& m = m_items.atDense(i);
        if (m.kind == ManifestationKind::GravityField) {
            m_fieldOrder.push_back({m.serial, static_cast<u32>(i)});
        }
    }
    std::sort(m_fieldOrder.begin(), m_fieldOrder.end(),
              [](const FieldRef& a, const FieldRef& b) noexcept { return a.serial < b.serial; });
}

f32 ArcanaWorld::fieldEdgeWidth(f32 radius) const noexcept {
    if (!(radius > 0.0f)) {
        return 0.0f;
    }
    const f32 edge = std::max(m_config.fieldEdgeMin, m_config.fieldEdgeFraction * radius);
    return std::isfinite(edge) ? std::clamp(edge, 0.0f, radius) : 0.0f;
}

bool ArcanaWorld::fieldGravityAt(const Vec3& point, const Vec3& worldGravity, Vec3& out) const noexcept {
    FieldSample sample{};
    const bool inside = sampleFields(point, worldGravity, sample);
    out               = sample.gravity;
    return inside;
}

ArcanaWorld::FieldInfluence ArcanaWorld::fieldInfluenceAt(const Vec3& point) const noexcept {
    FieldInfluence out{};
    bool directional = false;
    for (const FieldRef& ref : m_fieldOrder) {
        const Manifestation& f = m_items.atDense(ref.dense);
        const f32 distance     = (point - f.center).length();
        if (!(distance <= f.radius)) {
            continue;
        }
        ++out.fields;
        const bool isDirectional = f.mode == GravityFieldMode::Directional;
        if (directional && !isDirectional) {
            continue; // a Directional one already has the say
        }
        directional = directional || isDirectional;
        out.inside  = true;
        out.serial  = f.serial;
        out.depth   = f.radius - distance;
        out.edge    = f.edgeWidth;
        out.weight  = f.edgeWidth > 0.0f ? std::clamp((f.radius - distance) / f.edgeWidth, 0.0f, 1.0f) : 1.0f;
    }
    return out;
}

bool ArcanaWorld::sampleFields(const Vec3& point, const Vec3& worldGravity, FieldSample& out) const noexcept {
    // A field the point is in the edge of, and what the point's gravity would
    // gain if that field counted whole there (its "pull"). A later
    // Directional field covers the earlier ones by its own weight.
    struct Fading {
        Vec3 pull{};
        f32  weight{0.0f};
        f32  edge{0.0f};
        bool directional{false};
    };
    constexpr usize kMaxFading = 4; // more edges than this at one point: the rest fade without braking
    Fading fading[kMaxFading];
    usize fadingCount = 0;

    bool inside = false;
    Vec3 base   = worldGravity;
    Vec3 radial{};
    for (const FieldRef& ref : m_fieldOrder) { // casting order: the last Directional one wins
        const Manifestation& f = m_items.atDense(ref.dense);
        const Vec3 offset      = point - f.center;
        const f32 distanceSq   = offset.lengthSquared();
        if (!(distanceSq <= f.radius * f.radius)) {
            continue;
        }
        inside = true;
        const f32 distance = std::sqrt(distanceSq);
        // 1 up to the edge, falling to 0 at the radius. Without an edge the
        // expressions below are the ones of v0.6.0, bit for bit.
        const f32 weight = f.edgeWidth > 0.0f ? std::clamp((f.radius - distance) / f.edgeWidth, 0.0f, 1.0f) : 1.0f;
        Vec3 pull{};
        switch (f.mode) {
            case GravityFieldMode::Directional: {
                const Vec3 target = f.direction.lengthSquared() > 0.0f ? f.direction * (worldGravity.length() * f.scale)
                                                                       : worldGravity * f.scale;
                pull = target - base;
                if (weight >= 1.0f) {
                    base = target;
                } else {
                    base += pull * weight;
                }
                for (usize i = 0; i < fadingCount; ++i) {
                    if (fading[i].directional) {
                        fading[i].pull = fading[i].pull * (1.0f - weight); // covered by this one
                    }
                }
                break;
            }
            case GravityFieldMode::Attract: {
                if (distance > 1.0e-5f) {
                    // Fades to nothing at the centre: no singularity, and what
                    // gathers there comes to rest instead of jittering.
                    const f32 strength = f.strength * std::min(distance / std::max(m_config.attractCoreRadius, 1.0e-3f), 1.0f);
                    pull = offset * (-strength / distance);
                    radial += weight >= 1.0f ? pull : pull * weight;
                }
                break;
            }
            case GravityFieldMode::Repel: {
                pull = (distance > 1.0e-4f ? offset / distance : Vec3::up()) * f.strength;
                radial += weight >= 1.0f ? pull : pull * weight;
                break;
            }
        }
        if (weight < 1.0f && fadingCount < kMaxFading) {
            fading[fadingCount++] = Fading{pull, weight, f.edgeWidth, f.mode == GravityFieldMode::Directional};
        }
    }
    out = FieldSample{};
    if (!inside) {
        out.gravity = worldGravity;
        return false;
    }
    out.gravity = base + clampLength(radial, std::max(m_config.maxRadialAcceleration, 0.0f));

    // Braking: for each edge, the gravity with that field whole and without
    // it. Where the two point against each other they cancel somewhere in
    // the edge and a body would swing across that place for ever; the edge
    // brakes motion along the difference with the critical damping of the
    // spring |pull| / edge that the fading makes there, in proportion to the
    // opposition. The strongest one is kept.
    const f32 ratio = m_config.fieldEdgeDamping;
    if (!(ratio > 0.0f)) {
        return true;
    }
    for (usize i = 0; i < fadingCount; ++i) {
        const Fading& e   = fading[i];
        const f32 pullLen = e.pull.length();
        if (!(pullLen > 1.0e-4f) || !(e.edge > 1.0e-4f)) {
            continue;
        }
        const Vec3 with    = out.gravity + e.pull * (1.0f - e.weight);
        const Vec3 without = out.gravity - e.pull * e.weight;
        const f32 withLen    = with.length();
        const f32 withoutLen = without.length();
        // Weightlessness on either side opposes nothing. The threshold is far
        // above rounding: "whole" is a sum that cancels to about 1e-6, and
        // the direction of such a remainder is noise.
        constexpr f32 kWeightless = 0.01f; // m/s^2
        if (!(withLen > kWeightless) || !(withoutLen > kWeightless)) {
            continue;
        }
        const f32 opposition = std::clamp(-Vec3::dot(with, without) / (withLen * withoutLen), 0.0f, 1.0f);
        const f32 rate       = 2.0f * ratio * std::sqrt(pullLen / e.edge) * opposition;
        if (rate > out.brakeRate) {
            out.brakeRate = rate;
            out.brakeAxis = e.pull / pullLen;
        }
    }
    return true;
}

// Gives every dynamic body the gravity of the fields its centre is in, and
// the world's gravity back to the bodies that were under a field and no longer
// are. Bodies are found through the broadphase, per field; a body is written
// only when its gravity changes, so one resting inside a field stays asleep
// and one whose field appears, changes or ends is woken by the edit.
void ArcanaWorld::applyFieldsToBodies() {
    m_fieldsDirty = false;
    m_touched.clear();
    QueryFilter filter{};
    filter.bodyTypes = kQueryDynamic;
    for (const FieldRef& ref : m_fieldOrder) {
        const Manifestation& f = m_items.atDense(ref.dense);
        m_world->overlapSphere(f.center, f.radius, m_queryScratch, filter);
        for (const BodyHandle body : m_queryScratch) {
            m_touched.push_back(body.bits());
        }
    }
    std::sort(m_touched.begin(), m_touched.end());
    m_touched.erase(std::unique(m_touched.begin(), m_touched.end()), m_touched.end());

    const Vec3 worldGravity = m_world->config().gravity;
    m_affectedNext.clear();
    for (const u64 bits : m_touched) {
        const BodyHandle handle = BodyHandle::fromBits(bits);
        const RigidBody* body   = m_world->getBody(handle);
        FieldSample sample{};
        if (body == nullptr || !body->hasFiniteMass() || !sampleFields(body->position, worldGravity, sample)) {
            continue; // touched a field with a corner only: its centre is outside
        }
        const Vec3 gravity = sample.gravity;
        m_affectedNext.push_back(bits);
        // v0.6.6: the edge brakes what moves along the opposition of the two
        // gravities (implicit, so any rate is stable). Written as velocity,
        // not as a force: a force would restart the body's sleep timer every
        // tick, and what the edge brings to rest should be able to sleep
        // there. A sleeping body is not touched.
        if (sample.brakeRate > 0.0f && m_fieldDt > 0.0f && !body->isSleeping) {
            const f32 along = Vec3::dot(body->linearVelocity, sample.brakeAxis);
            if (along != 0.0f) {
                const f32 k = sample.brakeRate * m_fieldDt;
                m_world->getBodyMut(handle)->linearVelocity -= sample.brakeAxis * (along * (k / (1.0f + k)));
            }
        }
        // A body asleep is rewritten (and so woken) only for a change it could
        // feel. The gravity it was given came from where it was a tick before
        // it froze; in a field that varies with position the two differ by a
        // hair, and answering that hair would wake it every time it fell asleep.
        const bool changed = !body->hasGravityOverride ||
            (body->isSleeping ? (body->gravityOverride - gravity).lengthSquared() > kSleeperGravityTolerance * kSleeperGravityTolerance
                              : !sameVec(body->gravityOverride, gravity));
        if (changed) {
            RigidBody* edit          = m_world->getBodyMut(handle);
            edit->hasGravityOverride = true;
            edit->gravityOverride    = gravity;
        }
    }
    // Both lists are sorted: what was affected and is not any more.
    usize next = 0;
    for (const u64 bits : m_affected) {
        while (next < m_affectedNext.size() && m_affectedNext[next] < bits) {
            ++next;
        }
        if (next < m_affectedNext.size() && m_affectedNext[next] == bits) {
            continue;
        }
        if (RigidBody* body = m_world->getBodyMut(BodyHandle::fromBits(bits))) {
            body->hasGravityOverride = false;
            body->gravityOverride    = Vec3::zero();
        }
    }
    m_affected.swap(m_affectedNext);
    m_stats.bodiesUnderFields = static_cast<u32>(m_affected.size());
}

void ArcanaWorld::applyFieldsToCharacter(const CharacterLink& character) {
    if (character.controller == nullptr) {
        return;
    }
    FieldSample sample{};
    if (sampleFields(character.controller->center(), m_world->config().gravity, sample)) {
        character.controller->setGravityOverride(sample.gravity);
        m_characterGravity = true;
        if (sample.brakeRate > 0.0f && m_fieldDt > 0.0f) {
            // The same edge for the character: its velocity is its own, so
            // the braking is handed over as a change of velocity.
            const f32 along = Vec3::dot(character.controller->velocity(), sample.brakeAxis);
            const f32 k     = sample.brakeRate * m_fieldDt;
            character.controller->addVelocity(sample.brakeAxis * (-along * (k / (1.0f + k))));
        }
    } else if (m_characterGravity) {
        character.controller->clearGravityOverride();
        m_characterGravity = false;
    }
}

// ---------------------------------------------------------------------------
// Enhancement and guard
// ---------------------------------------------------------------------------
// The character's modifiers are derived from the active enhancement on every
// tick, never accumulated: without one they are the identity.
void ArcanaWorld::applyEnhancement(const CharacterLink& character) {
    if (character.controller == nullptr || !m_config.driveCharacterModifiers) {
        return; // nobody to write to, or somebody else owns the modifiers
    }
    CharacterModifiers modifiers{};
    if (const Manifestation* m = m_items.get(find(character.caster, ManifestationKind::Enhancement))) {
        modifiers.speedScale      = m->speedScale;
        modifiers.jumpHeightScale = m->jumpScale;
    }
    character.controller->setModifiers(modifiers);
}

// The gravity shift of the character's caster, derived every tick like the
// rest: while one lives the character's personal gravity is its direction at
// its share of the world's gravity; when none does, what this wrote is taken
// back and nothing else is touched. Position and velocity are whatever they
// are: the controller turns and falls by its own rules.
void ArcanaWorld::applyShift(const CharacterLink& character) {
    if (character.controller == nullptr) {
        return;
    }
    if (const Manifestation* m = m_items.get(find(character.caster, ManifestationKind::GravityShift))) {
        const f32 world = m_world->config().gravity.length();
        const Vec3 own  = m->direction * ((world > 0.1f ? world : m_config.shiftReferenceGravity) * m->scale);
        character.controller->setPersonalGravity(own);
        m_shiftWritten   = own;
        m_characterShift = true;
    } else if (m_characterShift) {
        // Only what is ours: somebody who has written another gravity since keeps it.
        if (character.controller->hasPersonalGravity() && sameVec(character.controller->personalGravity(), m_shiftWritten)) {
            character.controller->clearPersonalGravity();
        }
        m_characterShift = false;
    }
}

// One artifact on one manifestation. True when it ended or redirected it;
// false when the manifestation goes on as it was (not eligible, or no room).
bool ArcanaWorld::applyArtifact(ManifestationHandle handle, ArtifactKind artifact, CasterId wielder, const Vec3& redirect,
                                f32& absorbRoom, ArtifactOutcome& outcome) {
    Manifestation* m = m_items.get(handle);
    if (m == nullptr) {
        return false;
    }
    const u32 foreign = m->owner != wielder ? 1u : 0u; // read now: ending or reflecting it changes the record
    switch (artifact) {
        case ArtifactKind::None:
            return false;
        case ArtifactKind::Nullifier:
            if ((m->eligibility & kNullifiable) == 0u) {
                return false;
            }
            if (m->kind == ManifestationKind::ElementBolt && m->element == Element::Water) {
                spillWater(*m); // the magic that held it ends; the water is water, and falls where it was
            }
            end(handle, EndReason::Nullified, wielder);
            ++outcome.nullified;
            outcome.foreign += foreign;
            return true;
        case ArtifactKind::Reflector:
            // What travels can be sent back. A zone, a gust, a field, a hold, an
            // enhancement and a gravity shift cannot, whatever their eligibility says.
            if ((m->kind != ManifestationKind::EnergySlash && m->kind != ManifestationKind::ElementBolt) ||
                (m->eligibility & kReflectable) == 0u) {
                return false;
            }
            reflect(handle, wielder, redirect);
            ++outcome.reflected;
            outcome.foreign += foreign;
            return true;
        case ArtifactKind::Absorber: {
            if ((m->eligibility & kAbsorbable) == 0u) {
                return false;
            }
            if (m->energy > absorbRoom) {
                // No room: the manifestation is left exactly as it was.
                ++outcome.refused;
                if (m->age - m->lastRefusal > 0.5f) {
                    m->lastRefusal = m->age;
                    pushEvent(EventType::AbsorbRefused, *m, handle, wielder, positionOf(*m), Vec3::zero(), m->energy);
                }
                return false;
            }
            absorbRoom             -= m->energy;
            outcome.energyAbsorbed += m->energy;
            ++outcome.absorbed;
            outcome.foreign += foreign;
            end(handle, EndReason::Absorbed, wielder);
            return true;
        }
    }
    return false;
}

void ArcanaWorld::applyGuardToWielder(const CharacterLink& character, f32& absorbRoom) {
    const Guard& guard = character.guard;
    if (!guard.active || character.caster == kNoCaster ||
        (guard.artifact != ArtifactKind::Nullifier && guard.artifact != ArtifactKind::Absorber)) {
        return;
    }
    // Raising an antimagic blade in guard strips what is cast on its wielder.
    applyArtifact(find(character.caster, ManifestationKind::Enhancement), guard.artifact, character.caster, guard.direction,
                  absorbRoom, m_guardOutcome);
    // v0.6.7C: and its gravity shift, by the same rule.
    applyArtifact(find(character.caster, ManifestationKind::GravityShift), guard.artifact, character.caster, guard.direction,
                  absorbRoom, m_guardOutcome);
}

// ---------------------------------------------------------------------------
// Energy slash
// ---------------------------------------------------------------------------
void ArcanaWorld::reflect(ManifestationHandle handle, CasterId reflector, const Vec3& direction) {
    Manifestation& m = *m_items.get(handle);
    Vec3 dir         = direction.normalized();
    if (!isFinite(direction) || dir.lengthSquared() < 0.5f) {
        dir = -m.direction; // no usable aim: straight back
    }
    // The same manifestation goes on, under whoever turned it: nothing is
    // duplicated, and its new owner is the one body it can no longer reach.
    m.direction = dir;
    m.lateral   = lateralFor(dir, Vec3::up());
    m.owner     = reflector;
    m.travelled = 0.0f;
    m.intensity = std::min(m.intensity * std::clamp(m_config.reflectRetention, 0.0f, 1.0f), m.castIntensity);
    m.energy    = (m.kind == ManifestationKind::ElementBolt ? m_config.boltEnergy : m_config.slashEnergy) * m.intensity;
    if (m.reflections < 255u) {
        ++m.reflections;
    }
    if (m.reflections >= m_config.maxReflections) {
        m.eligibility = static_cast<u8>(m.eligibility & ~kReflectable); // two mirrors cannot keep it alive for ever
    }
    pushEvent(EventType::Reflected, m, handle, reflector, m.position, dir, m.intensity);
}

void ArcanaWorld::stepSlash(ManifestationHandle handle, f32 dt, const CharacterLink& character, f32& absorbRoom) {
    Manifestation& m    = *m_items.get(handle);
    const f32 remaining = std::min(m.speed * dt, m.range - m.travelled);
    if (!(remaining > 0.0f)) {
        end(handle, EndReason::Expired);
        return;
    }
    const Vec3 halfSpan = m.lateral * m.halfSpan;

    // What it reaches first along this tick's travel: a body (exact shape
    // cast) or the character (the capsule sampled at steps shorter than the
    // cut is thick). Neither depends on how long the tick is.
    QueryFilter filter{};
    filter.maskBits = ~kCharacterCollisionCategory; // character proxies are the character, handled below
    const Capsule shape{m.position - halfSpan, m.position + halfSpan, m.slashRadius};
    const ShapeCastHit bodyHit = m_world->capsuleCast(shape, m.direction, remaining, filter);
    const f32 bodyTravel       = bodyHit.hit ? bodyHit.distance : kInfinity;

    f32 characterTravel = kInfinity;
    if (character.controller != nullptr && m.owner != character.caster) {
        const Capsule body = character.controller->capsule();
        const f32 reach    = m.slashRadius + body.radius;
        const f32 step     = std::max(std::min(m.slashRadius, 0.5f * reach), 0.02f);
        const u32 samples  = static_cast<u32>(std::min(std::ceil(remaining / step), 64.0f));
        for (u32 k = 0; k <= samples; ++k) {
            const f32 travel  = samples == 0u ? 0.0f : remaining * static_cast<f32>(k) / static_cast<f32>(samples);
            const Vec3 centre = m.position + m.direction * travel;
            if (segmentSegmentDistanceSq(centre - halfSpan, centre + halfSpan, body.pointA, body.pointB) <= reach * reach) {
                characterTravel = travel;
                break;
            }
        }
    }

    if (characterTravel <= bodyTravel && characterTravel <= remaining) {
        m.position  += m.direction * characterTravel;
        m.travelled += characterTravel;
        const Guard& guard  = character.guard;
        const Vec3 guardDir = guard.direction.normalized();
        const bool guarded  = guard.active &&
                              Vec3::dot(-m.direction, guardDir) >= std::cos(std::clamp(m_config.guardArc, 0.0f, math::kPi));
        const f32 impulse   = m_config.slashCharacterImpulse * m.intensity;
        if (guarded) {
            if (applyArtifact(handle, guard.artifact, character.caster, guardDir, absorbRoom, m_guardOutcome)) {
                return; // nullified, absorbed, or sent back along the aim
            }
            // A plain blade, an artifact this slash is not eligible for, or an
            // absorber that is full: steel still parries, at a price.
            const f32 through = impulse * std::clamp(m_config.parryKnockback, 0.0f, 1.0f);
            character.controller->addImpulse(m.direction * through);
            pushContact(SlashContactKind::Parried, m, character.caster, {}, m.position, through);
            pushEvent(EventType::SlashBlocked, m, handle, character.caster, m.position, m.direction, through);
            end(handle, EndReason::Blocked, character.caster);
            return;
        }
        character.controller->addImpulse((m.direction + character.controller->up() * 0.2f).normalized() * impulse);
        pushContact(SlashContactKind::Character, m, character.caster, {}, m.position, impulse);
        pushEvent(EventType::SlashHitCharacter, m, handle, character.caster, m.position, m.direction, impulse);
        end(handle, EndReason::Impact);
        return;
    }

    if (bodyHit.hit) {
        m.position  += m.direction * bodyHit.distance;
        m.travelled += bodyHit.distance;
        f32 impulse  = 0.0f;
        if (RigidBody* body = m_world->getBodyMut(bodyHit.body); body != nullptr && body->hasFiniteMass()) {
            impulse = std::min(m_config.slashBodyImpulse * m.intensity, body->mass * m_config.slashMaxBodySpeed);
            body->applyImpulseAtPoint(m.direction * impulse, bodyHit.point);
        }
        // Static geometry is a barrier: the cut ends against it.
        pushContact(SlashContactKind::Body, m, kNoCaster, bodyHit.body, bodyHit.point, impulse);
        pushEvent(EventType::SlashHitBody, m, handle, kNoCaster, bodyHit.point, m.direction, impulse, bodyHit.body);
        end(handle, EndReason::Impact);
        return;
    }

    m.position  += m.direction * remaining;
    m.travelled += remaining;
    if (m.travelled >= m.range - 1.0e-4f) {
        end(handle, EndReason::Expired);
    }
}

// ---------------------------------------------------------------------------
// Elemental bolts (v0.6.2)
// ---------------------------------------------------------------------------
// Conjured water whose binding ended before it struck anything: it falls
// where it is, as ordinary water.
void ArcanaWorld::spillWater(const Manifestation& m) {
    if (m_elements != nullptr) {
        m_elements->addWater(m.position, 0.6f * std::max(m_config.waterSplashRadius, 0.1f), std::max(m_config.waterMass, 0.0f) * m.intensity,
                             m_config.waterConductivity, {m.owner, m.source});
    }
}

// The end of a bolt's flight: what it carries goes into matter, under the
// name of whoever answers for it now and of whoever cast it. Fire and frost
// give what they struck an instant of their heat and ask for a zone there;
// lightning releases its pulse; water bursts.
void ArcanaWorld::landBolt(ManifestationHandle handle, const Vec3& point, BodyHandle body, const CharacterLink* character) {
    const Manifestation m = *m_items.get(handle); // a copy: what follows may move the store
    const elements::Attribution by{m.owner, m.source};
    const elements::ObjectHandle matter = character != nullptr ? character->matter : elements::ObjectHandle{};
    switch (m.element) {
        case Element::Fire:
        case Element::Frost:
            m_elements->exposeTo(body, matter, elementTemperature(m.element, m.intensity), m_config.zoneConductance,
                                 std::max(m_config.impactSeconds, 0.0f), by);
            if (m_pendingZones.size() < m_pendingZones.capacity()) {
                // A little off the surface it struck, so the zone is not half inside it.
                m_pendingZones.push_back({m.element, point - m.direction * 0.15f, m.intensity, m.source, m.owner});
            }
            break;
        case Element::Lightning: {
            elements::DischargeDesc pulse{};
            pulse.point  = point;
            pulse.body   = body;
            pulse.object = matter;
            pulse.charge = std::max(m_config.lightningCharge, 0.0f) * m.intensity;
            pulse.by     = by;
            m_elements->discharge(pulse); // refused only with the queue full: counted there
            break;
        }
        case Element::Water:
            m_elements->addWater(point - m.direction * 0.15f, std::max(m_config.waterSplashRadius, 0.1f),
                                 std::max(m_config.waterMass, 0.0f) * m.intensity, m_config.waterConductivity, by);
            if (RigidBody* struck = m_world->getBodyMut(body); struck != nullptr && struck->hasFiniteMass()) {
                struck->applyImpulseAtPoint(m.direction * std::min(m_config.waterImpulse * m.intensity, struck->mass * 4.0f), point);
            }
            break;
    }
    if (m_elementContacts.size() < m_elementContacts.capacity()) { // one per bolt: the capacity is never exceeded
        ElementContact contact{};
        contact.element     = m.element;
        contact.kind        = character != nullptr ? SlashContactKind::Character : SlashContactKind::Body;
        contact.reflections = m.reflections;
        contact.serial      = m.serial;
        contact.source      = m.source;
        contact.owner       = m.owner;
        contact.character   = character != nullptr ? character->caster : kNoCaster;
        contact.body        = body;
        contact.point       = point;
        contact.direction   = m.direction;
        contact.intensity   = m.intensity;
        m_elementContacts.push_back(contact);
    }
    pushEvent(EventType::ElementImpact, m, handle, character != nullptr ? character->caster : kNoCaster, point, m.direction, m.intensity, body);
    end(handle, EndReason::Impact);
}

void ArcanaWorld::stepBolt(ManifestationHandle handle, f32 dt, const CharacterLink& character, f32& absorbRoom) {
    Manifestation& m    = *m_items.get(handle);
    const f32 remaining = std::min(m.speed * dt, m.range - m.travelled);
    if (!(remaining > 0.0f) || m_elements == nullptr) {
        if (m.element == Element::Water) {
            spillWater(m);
        }
        end(handle, EndReason::Expired);
        return;
    }
    // What it reaches first along this tick's travel, as a slash does: a body
    // by an exact shape cast, the character by its capsule sampled at steps
    // shorter than the bolt is wide.
    QueryFilter filter{};
    filter.maskBits = ~kCharacterCollisionCategory;
    const ShapeCastHit bodyHit = m_world->sphereCast(m.position, m.slashRadius, m.direction, remaining, filter);
    const f32 bodyTravel       = bodyHit.hit ? bodyHit.distance : kInfinity;

    f32 characterTravel = kInfinity;
    if (character.controller != nullptr && m.owner != character.caster) {
        const Capsule body = character.controller->capsule();
        const f32 reach    = m.slashRadius + body.radius;
        const f32 step     = std::max(std::min(m.slashRadius, 0.5f * reach), 0.02f);
        const u32 samples  = static_cast<u32>(std::min(std::ceil(remaining / step), 64.0f));
        for (u32 k = 0; k <= samples; ++k) {
            const f32 travel  = samples == 0u ? 0.0f : remaining * static_cast<f32>(k) / static_cast<f32>(samples);
            const Vec3 centre = m.position + m.direction * travel;
            if (segmentSegmentDistanceSq(centre, centre, body.pointA, body.pointB) <= reach * reach) {
                characterTravel = travel;
                break;
            }
        }
    }

    if (characterTravel <= bodyTravel && characterTravel <= remaining) {
        m.position  += m.direction * characterTravel;
        m.travelled += characterTravel;
        const Guard& guard  = character.guard;
        const Vec3 guardDir = guard.direction.normalized();
        const bool guarded  = guard.active &&
                              Vec3::dot(-m.direction, guardDir) >= std::cos(std::clamp(m_config.guardArc, 0.0f, math::kPi));
        if (guarded && applyArtifact(handle, guard.artifact, character.caster, guardDir, absorbRoom, m_guardOutcome)) {
            return; // nullified, absorbed, or sent back along the aim
        }
        // Steel parries a cut; it stops no heat, cold, current or water. A
        // plain blade, an artifact this bolt is not eligible for and an
        // absorber that is full all let it land.
        const Vec3 point = m.position;
        landBolt(handle, point, {}, &character);
        return;
    }
    if (bodyHit.hit) {
        m.position  += m.direction * bodyHit.distance;
        m.travelled += bodyHit.distance;
        landBolt(handle, bodyHit.point, bodyHit.body, nullptr);
        return;
    }
    m.position  += m.direction * remaining;
    m.travelled += remaining;
    if (m.travelled >= m.range - 1.0e-4f) {
        if (m.element == Element::Water) {
            spillWater(m);
        }
        end(handle, EndReason::Expired);
    }
}

// ---------------------------------------------------------------------------
// Artifacts
// ---------------------------------------------------------------------------
ArtifactOutcome ArcanaWorld::sweepArtifact(const ArtifactSweep& sweep) {
    ArtifactOutcome outcome{};
    const Capsule& blade = sweep.blade;
    if (sweep.artifact == ArtifactKind::None || !isFinite(blade.pointA) || !isFinite(blade.pointB) ||
        !isFinite(blade.radius) || blade.radius < 0.0f) {
        return outcome;
    }
    f32 absorbRoom = std::max(sweep.absorbRoom, 0.0f);
    for (usize i = 0; i < m_items.size();) {
        const ManifestationHandle handle = m_items.handleAt(i);
        const Manifestation& m           = m_items.atDense(i);
        bool touched                     = false;
        switch (m.kind) {
            case ManifestationKind::EnergySlash:
                if (m.owner != sweep.wielder) {
                    const Vec3 halfSpan = m.lateral * m.halfSpan;
                    const f32 reach     = blade.radius + m.slashRadius;
                    touched = segmentSegmentDistanceSq(m.position - halfSpan, m.position + halfSpan, blade.pointA,
                                                       blade.pointB) <= reach * reach;
                }
                break;
            case ManifestationKind::GravityField: {
                const f32 reach = blade.radius + m.coreRadius;
                touched         = pointSegmentDistanceSq(m.center, blade.pointA, blade.pointB) <= reach * reach;
                break;
            }
            case ManifestationKind::Telekinesis:
                if (const RigidBody* body = m_world->getBody(m.target)) {
                    touched = SpatialQuery::closestSegmentBody(*body, blade.pointA, blade.pointB).distance <= blade.radius;
                }
                break;
            case ManifestationKind::Enhancement:
            case ManifestationKind::GravityShift:
                break; // carried by a character, not somewhere a blade can reach
            case ManifestationKind::ElementBolt:
                if (m.owner != sweep.wielder) {
                    const f32 reach = blade.radius + m.slashRadius;
                    touched         = pointSegmentDistanceSq(m.position, blade.pointA, blade.pointB) <= reach * reach;
                }
                break;
            case ManifestationKind::ElementZone: {
                const f32 reach = blade.radius + m.coreRadius;
                touched         = pointSegmentDistanceSq(m.center, blade.pointA, blade.pointB) <= reach * reach;
                break;
            }
            case ManifestationKind::WindGust:
                if (m.owner != sweep.wielder) {
                    const f32 reach = blade.radius + m.radius;
                    touched = segmentSegmentDistanceSq(m.origin, m.origin + m.direction * m.range, blade.pointA, blade.pointB) <=
                              reach * reach;
                }
                break;
        }
        if (touched) {
            applyArtifact(handle, sweep.artifact, sweep.wielder, sweep.redirect, absorbRoom, outcome);
        }
        if (m_items.contains(handle)) {
            ++i; // otherwise the last one was moved into this place
        }
    }
    return outcome;
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------
void ArcanaWorld::update(f32 dt, const CharacterLink& character) {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    m_inUpdate = true;
    m_slashContacts.clear(); // the results are those of this update
    m_elementContacts.clear();
    m_pendingZones.clear();
    m_guardOutcome = {};

    // 1. Time. What expires here applies nothing in this tick.
    for (usize i = 0; i < m_items.size();) {
        Manifestation& m = m_items.atDense(i);
        m.age += dt;
        if (m.duration > 0.0f && m.age >= m.duration) {
            end(m_items.handleAt(i), EndReason::Expired);
        } else {
            ++i;
        }
    }

    // 2. Gravity of the fields that are left, before anything reads it. The
    // edges brake over this tick only (m_fieldDt); a field ending outside an
    // update gives gravity back and brakes nothing.
    m_fieldDt = dt;
    applyFieldsToBodies();
    applyFieldsToCharacter(character);
    m_fieldDt = 0.0f;

    // 3. What the character carries.
    f32 absorbRoom = (character.guard.active && character.guard.artifact == ArtifactKind::Absorber)
        ? std::max(character.guard.absorbRoom, 0.0f) : 0.0f;
    applyGuardToWielder(character, absorbRoom);
    applyEnhancement(character);
    applyShift(character); // after the guard: a shift stripped in this tick is not felt in it

    // 4. Forces of the holds, then the travelling cuts. A manifestation that
    // ends itself is replaced in its place by the last one, not yet stepped.
    for (usize i = 0; i < m_items.size();) {
        const ManifestationHandle handle = m_items.handleAt(i);
        if (m_items.atDense(i).kind == ManifestationKind::Telekinesis) {
            stepTelekinesis(handle, dt);
        }
        if (m_items.contains(handle)) {
            ++i;
        }
    }
    for (usize i = 0; i < m_items.size();) {
        const ManifestationHandle handle = m_items.handleAt(i);
        if (m_items.atDense(i).kind == ManifestationKind::EnergySlash) {
            stepSlash(handle, dt, character, absorbRoom);
        }
        if (m_items.contains(handle)) {
            ++i;
        }
    }
    // 5. Elemental bolts (v0.6.2), then the zones those that landed asked
    // for: made here, with every bolt already stepped, so that nothing is
    // added to or removed from the store under the loop above. Zones and
    // gusts need no step of their own: what they keep in the ElementWorld
    // acts there for as long as they live.
    for (usize i = 0; i < m_items.size();) {
        const ManifestationHandle handle = m_items.handleAt(i);
        if (m_items.atDense(i).kind == ManifestationKind::ElementBolt) {
            stepBolt(handle, dt, character, absorbRoom);
        }
        if (m_items.contains(handle)) {
            ++i;
        }
    }
    for (usize i = 0; i < m_pendingZones.size(); ++i) {
        const PendingZone zone = m_pendingZones[i];
        makeZone(zone.element, zone.center, zone.intensity, 0.0f, kNullifiable | kAbsorbable, zone.source, zone.owner);
    }
    m_pendingZones.clear();

    m_inUpdate = false;
    if (m_fieldsDirty) {
        applyFieldsToBodies(); // a field ended inside this update
        applyFieldsToCharacter(character);
    }
}

} // namespace agi::arcana
