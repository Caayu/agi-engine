#include "agi/elements/Elements.hpp"

#include "agi/math/Math.hpp"
#include "agi/math/Quat.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace agi::elements {

namespace {

using math::Quat;
using math::Vec3;

constexpr f32 kMinCapacity     = 50.0f;    // J/K: no object is lighter than this to heat
constexpr f32 kMinTemperature  = -273.0f;
constexpr f32 kMaxTemperature  = 3000.0f;
constexpr f32 kBoilingPoint    = 100.0f;
constexpr f32 kMinScale        = 0.30f;    // a body of ice smaller than this (linear) is gone
constexpr f32 kScaleStep       = 0.05f;    // the collider follows the melting in steps of this
constexpr f32 kPatchContact    = 0.15f;    // m above a puddle's plane within which a body stands in it
constexpr f32 kDryPatch        = 0.02f;    // kg: a puddle with less than this is gone
constexpr f32 kConductingFilm  = 0.5f;     // kg/m^2 of water from which a puddle conducts all it can
constexpr f32 kGroundSearch    = 3.0f;     // m below a point where water looks for ground

[[nodiscard]] bool isFinite(f32 v) noexcept { return std::isfinite(v); }
[[nodiscard]] bool isFinite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
[[nodiscard]] f32 clamp01(f32 v) noexcept { return std::clamp(v, 0.0f, 1.0f); }

[[nodiscard]] AABB boundsOf(const RigidBody& body) noexcept {
    return body.collider.computeWorldAABB(body.position, body.rotation);
}

// Distance between two boxes (0 when they touch or overlap).
[[nodiscard]] f32 aabbGap(const AABB& a, const AABB& b) noexcept {
    const f32 dx = std::max({a.min.x - b.max.x, b.min.x - a.max.x, 0.0f});
    const f32 dy = std::max({a.min.y - b.max.y, b.min.y - a.max.y, 0.0f});
    const f32 dz = std::max({a.min.z - b.max.z, b.min.z - a.max.z, 0.0f});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

[[nodiscard]] f32 colliderExtent(const Collider& collider) noexcept {
    return collider.type == ColliderType::Sphere ? collider.radius : collider.halfExtents.length();
}

[[nodiscard]] f32 colliderArea(const Collider& collider) noexcept {
    if (collider.type == ColliderType::Sphere) {
        return 4.0f * math::kPi * collider.radius * collider.radius;
    }
    const Vec3& h = collider.halfExtents;
    return 8.0f * (h.x * h.y + h.y * h.z + h.x * h.z);
}

// Area a body shows to air moving along `direction` (unit).
[[nodiscard]] f32 projectedArea(const RigidBody& body, const Vec3& direction) noexcept {
    if (body.collider.type == ColliderType::Sphere) {
        return math::kPi * body.collider.radius * body.collider.radius;
    }
    const Vec3& h = body.collider.halfExtents;
    const f32 ax  = std::fabs(Vec3::dot(body.rotation.rotate(Vec3::unitX()), direction));
    const f32 ay  = std::fabs(Vec3::dot(body.rotation.rotate(Vec3::unitY()), direction));
    const f32 az  = std::fabs(Vec3::dot(body.rotation.rotate(Vec3::unitZ()), direction));
    return 4.0f * (ax * h.y * h.z + ay * h.x * h.z + az * h.x * h.y);
}

[[nodiscard]] f32 pointSegmentDistance(const Vec3& p, const Vec3& a, const Vec3& b) noexcept {
    const Vec3 ab   = b - a;
    const f32 lenSq = ab.lengthSquared();
    const f32 t     = lenSq > 1.0e-12f ? std::clamp(Vec3::dot(p - a, ab) / lenSq, 0.0f, 1.0f) : 0.0f;
    return (p - (a + ab * t)).length();
}

// Rotation that takes +Y to `normal` (unit).
[[nodiscard]] Quat rotationFromUp(const Vec3& normal) noexcept {
    const Vec3 up   = Vec3::unitY();
    const f32 d     = Vec3::dot(up, normal);
    if (d > 0.9999f) {
        return Quat::identity();
    }
    if (d < -0.9999f) {
        return Quat::fromAxisAngle(Vec3::unitX(), math::kPi);
    }
    const Vec3 axis = Vec3::cross(up, normal).normalized();
    return Quat::fromAxisAngle(axis, std::acos(std::clamp(d, -1.0f, 1.0f)));
}

// How strongly a wind blows at a point: 1 on its axis near the origin, 30% at
// the far end, fading to nothing at its radius. Zero outside.
[[nodiscard]] f32 windStrength(const WindDesc& wind, const Vec3& point, f32 slack) noexcept {
    const Vec3 to    = point - wind.origin;
    const f32 along  = Vec3::dot(to, wind.direction);
    if (along < -slack || along > wind.length + slack || !(wind.length > 0.0f)) {
        return 0.0f;
    }
    const f32 radial = (to - wind.direction * along).length();
    const f32 inner  = 0.6f * wind.radius;
    if (radial >= wind.radius + slack) {
        return 0.0f;
    }
    const f32 edge   = radial <= inner ? 1.0f : clamp01(1.0f - (radial - inner) / std::max(wind.radius + slack - inner, 1.0e-3f));
    return edge * (1.0f - 0.7f * clamp01(along / wind.length));
}

[[nodiscard]] bool hasAttribution(const Attribution& by) noexcept { return by.owner != 0u || by.origin != 0u; }

// Share of a pulse a puddle passes on: its water's own conductivity once the
// film is thick enough, a sliver of it for what is frozen.
[[nodiscard]] f32 patchConductivity(const SurfacePatch& patch, f32 iceFactor) noexcept {
    const f32 area   = std::max(patch.area(), 1.0e-3f);
    const f32 liquid = patch.conductivity * clamp01((patch.water / area) / kConductingFilm);
    const f32 frozen = patch.ice > 0.0f ? patch.conductivity * iceFactor : 0.0f;
    return clamp01(std::max(liquid, frozen));
}

} // namespace

// ---------------------------------------------------------------------------
// Substances
// ---------------------------------------------------------------------------
ElementConfig::ElementConfig() {
    const auto set = [this](Substance s, const SubstanceProps& props) { substances[static_cast<usize>(s)] = props; };
    SubstanceProps generic{};
    generic.name = "mineral";
    set(Substance::Generic, generic);

    SubstanceProps wood{};
    wood.name                   = "madeira";
    wood.specificHeat           = 1700.0f;
    wood.thermalDepth           = 0.003f;
    wood.contactConductance     = 25.0f;
    wood.electricalConductivity = 0.0f;
    wood.flammability           = 1.0f;
    wood.ignitionTemperature    = 300.0f;
    wood.flameTemperature       = 800.0f;
    wood.burnSecondsPerMeter    = 120.0f;
    wood.absorbency             = 1.5f;
    set(Substance::Wood, wood);

    SubstanceProps stone{};
    stone.name               = "pedra";
    stone.specificHeat       = 800.0f;
    stone.thermalDepth       = 0.006f;
    stone.contactConductance = 80.0f;
    stone.absorbency         = 0.3f;
    set(Substance::Stone, stone);

    SubstanceProps metal{};
    metal.name                   = "metal";
    metal.specificHeat           = 450.0f;
    metal.thermalDepth           = 0.05f;
    metal.contactConductance     = 600.0f;
    metal.electricalConductivity = 1.0f;
    metal.absorbency             = 0.15f;
    set(Substance::Metal, metal);

    SubstanceProps rubber{};
    rubber.name                = "borracha";
    rubber.specificHeat        = 2000.0f;
    rubber.thermalDepth        = 0.003f;
    rubber.contactConductance  = 20.0f;
    rubber.flammability        = 0.6f;
    rubber.ignitionTemperature = 350.0f;
    rubber.flameTemperature    = 700.0f;
    rubber.burnSecondsPerMeter = 200.0f;
    rubber.absorbency          = 0.1f;
    set(Substance::Rubber, rubber);

    SubstanceProps ice{};
    ice.name                   = "gelo";
    ice.specificHeat           = 2100.0f;
    ice.thermalDepth           = 0.02f;
    ice.contactConductance     = 150.0f;
    ice.electricalConductivity = 0.02f;
    ice.absorbency             = 0.1f;
    ice.melts                  = true;
    set(Substance::Ice, ice);

    SubstanceProps flesh{};
    flesh.name                   = "carne";
    flesh.specificHeat           = 3500.0f;
    flesh.thermalDepth           = 0.002f;
    flesh.contactConductance     = 40.0f;
    flesh.electricalConductivity = 0.45f;
    flesh.absorbency             = 0.5f;
    flesh.regulation             = 0.25f;
    flesh.restTemperature        = 36.0f;
    set(Substance::Flesh, flesh);
}

std::string_view substanceName(Substance substance) noexcept {
    switch (substance) {
        case Substance::Generic: return "mineral";
        case Substance::Wood:    return "madeira";
        case Substance::Stone:   return "pedra";
        case Substance::Metal:   return "metal";
        case Substance::Rubber:  return "borracha";
        case Substance::Ice:     return "gelo";
        case Substance::Flesh:   return "carne";
    }
    return "?";
}

ElementWorld::ElementWorld(PhysicsWorld& world, const ElementConfig& config) : m_world(&world), m_config(config) {
    m_objects.reserve(128);
    m_patches.reserve(kMaxPatches);
    m_sources.reserve(kMaxHeatSources);
    m_winds.reserve(kMaxWinds);
    m_links.reserve(256);
    m_active.reserve(128);
    m_actors.reserve(8);
    m_actorWind.reserve(8);
    m_fixtures.reserve(16);
    m_pulseQueue.reserve(kMaxPulses);
    m_pulseNodes.reserve(kMaxPulseNodes);
    m_exposures.reserve(128);
    m_hits.reserve(256);
    m_events.reserve(kMaxEvents);
    m_queryScratch.reserve(128);
    m_sourceHits.reserve(128);
}

usize ElementWorld::memoryBytes() const noexcept {
    return m_objects.capacityBytes() + m_patches.capacityBytes() + m_sources.capacityBytes() + m_winds.capacityBytes() +
           m_links.capacity() * sizeof(BodyLink) + m_active.capacity() * sizeof(ObjectHandle) +
           m_actors.capacity() * sizeof(ObjectHandle) + m_actorWind.capacity() * sizeof(ActorWind) +
           m_fixtures.capacity() * sizeof(FixtureDesc) + m_pulseQueue.capacity() * sizeof(DischargeDesc) +
           m_pulseNodes.capacity() * sizeof(PulseNode) + m_exposures.capacity() * sizeof(ThermalExposure) +
           m_hits.capacity() * sizeof(ElectricHit) + m_events.capacity() * sizeof(ElementEvent) +
           m_queryScratch.capacity() * sizeof(BodyHandle) + m_sourceHits.capacity() * sizeof(SourceHit);
}

void ElementWorld::pushEvent(ElementEvent::Type type, const Vec3& position, f32 magnitude, const Vec3& other) noexcept {
    if (m_events.size() >= kMaxEvents) {
        ++m_stats.eventsDropped; // nobody is reading: keep the list bounded
        return;
    }
    m_events.push_back(ElementEvent{type, position, other, magnitude}); // capacity reserved in the constructor
}

// ---------------------------------------------------------------------------
// Bodies, objects and their links
// ---------------------------------------------------------------------------
const ElementWorld::BodyLink* ElementWorld::findLink(BodyHandle body) const noexcept {
    if (body.isNull() || m_links.empty()) {
        return nullptr;
    }
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_links.begin(), m_links.end(), bits,
                                      [](const BodyLink& link, u64 key) noexcept { return link.body < key; });
    return (it != m_links.end() && it->body == bits) ? &*it : nullptr;
}

void ElementWorld::link(BodyHandle body, ObjectHandle object, PatchHandle patch) {
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_links.begin(), m_links.end(), bits,
                                      [](const BodyLink& link, u64 key) noexcept { return link.body < key; });
    if (it != m_links.end() && it->body == bits) {
        it->object = object;
        it->patch  = patch;
    } else {
        m_links.insert(it, BodyLink{bits, object, patch});
    }
}

void ElementWorld::unlink(BodyHandle body) noexcept {
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_links.begin(), m_links.end(), bits,
                                      [](const BodyLink& link, u64 key) noexcept { return link.body < key; });
    if (it != m_links.end() && it->body == bits) {
        m_links.erase(it);
    }
}

void ElementWorld::removeBody(BodyHandle body) noexcept {
    const BodyLink* found = findLink(body);
    if (found == nullptr || !found->patch.isNull()) {
        return;
    }
    const ObjectHandle handle = found->object;
    unlink(body);
    if (ElementObject* object = m_objects.get(handle); object != nullptr && object->body == body) {
        // Its first body: another one of the same thing takes its place, if there is one.
        object->body = {};
        for (const BodyLink& other : m_links) {
            if (other.object == handle) {
                object->body = BodyHandle::fromBits(other.body);
                break;
            }
        }
    }
}

ObjectHandle ElementWorld::objectOf(BodyHandle body) const noexcept {
    const BodyLink* found = findLink(body);
    return found != nullptr ? found->object : ObjectHandle{};
}

PatchHandle ElementWorld::patchOfSlab(BodyHandle body) const noexcept {
    const BodyLink* found = findLink(body);
    return found != nullptr ? found->patch : PatchHandle{};
}

// Geometry and capacities of an object from the body it is now (a body of ice
// that has melted to half is described again at that size).
void ElementWorld::describeBody(ElementObject& object, const RigidBody& body) const noexcept {
    const SubstanceProps& p = props(object.substance);
    const f32 volume        = std::max(body.collider.computeVolume(), 1.0e-6f);
    object.area             = std::max(colliderArea(body.collider), 1.0e-4f);
    object.size             = 6.0f * volume / object.area;
    object.extent           = colliderExtent(body.collider);
    const f32 density       = std::max(body.material.density, 1.0f);
    const f32 layerMass     = std::min(density * std::min(volume, object.area * std::max(p.thermalDepth, 0.0f)), m_config.maxEffectiveMass);
    object.heatCapacity     = std::max(p.specificHeat * layerMass, kMinCapacity);
    object.maxWater         = std::max(p.absorbency, 0.0f) * object.area;
    object.position         = body.position;
}

// Where an object sits when nothing acts on it: the world's temperature, its
// own warmth if it keeps one, and never above freezing for a body of ice.
f32 ElementWorld::restTemperature(const ElementObject& object) const noexcept {
    const SubstanceProps& p = props(object.substance);
    const f32 ambient       = p.melts ? std::min(m_config.ambientTemperature, 0.0f) : m_config.ambientTemperature;
    const f32 gAmbient      = std::max(m_config.ambientConductance, 0.0f) * object.area;
    const f32 gRegulation   = std::max(p.regulation, 0.0f) * object.heatCapacity;
    const f32 sum           = gAmbient + gRegulation;
    return sum > 0.0f ? (gAmbient * ambient + gRegulation * p.restTemperature) / sum : ambient;
}

ElementObject* ElementWorld::touch(BodyHandle body, ObjectHandle* outHandle) {
    if (const BodyLink* found = findLink(body)) {
        if (!found->patch.isNull()) {
            return nullptr; // a slab of ice is its puddle, not a thing of its own
        }
        if (outHandle != nullptr) {
            *outHandle = found->object;
        }
        return m_objects.get(found->object);
    }
    const RigidBody* rigid = m_world->getBody(body);
    // Kinematic bodies (platforms, a character's proxies) take part only when bound.
    if (rigid == nullptr || rigid->type == BodyType::Kinematic || colliderExtent(rigid->collider) > m_config.maxLumpedExtent) {
        return nullptr;
    }
    if (m_objects.size() >= kMaxObjects) {
        ++m_stats.recordsRefused;
        return nullptr;
    }
    ElementObject object{};
    object.body             = body;
    object.substance        = rigid->material.substance;
    object.baseCollider     = rigid->collider;
    object.baseFilter       = rigid->filter;
    object.baseGravityScale = rigid->gravityScale;
    describeBody(object, *rigid);
    object.temperature = restTemperature(object);
    if (props(object.substance).melts) {
        object.baseIce = std::max(rigid->material.density, 1.0f) * std::max(rigid->collider.computeVolume(), 1.0e-6f);
        object.ice     = object.baseIce;
    }
    const ObjectHandle handle = m_objects.insert(object);
    link(body, handle, {});
    if (outHandle != nullptr) {
        *outHandle = handle;
    }
    return m_objects.get(handle);
}

ObjectHandle ElementWorld::bind(BodyHandle body, const BindDesc& desc) {
    const RigidBody* rigid = m_world->getBody(body);
    if (rigid == nullptr) {
        return {};
    }
    ObjectHandle handle{};
    if (const BodyLink* found = findLink(body)) {
        if (!found->patch.isNull()) {
            return {};
        }
        handle = found->object;
    } else {
        if (m_objects.size() >= kMaxObjects) {
            ++m_stats.recordsRefused;
            return {};
        }
        ElementObject object{};
        object.body             = body;
        object.substance        = rigid->material.substance;
        object.baseCollider     = rigid->collider;
        object.baseFilter       = rigid->filter;
        object.baseGravityScale = rigid->gravityScale;
        handle                  = m_objects.insert(object);
        link(body, handle, {});
    }
    ElementObject& object = *m_objects.get(handle);
    object.flags = static_cast<u16>(object.flags | kObjectPinned | (desc.reportExposure ? kObjectReports : 0u));
    object.actor = desc.actor != 0u ? desc.actor : object.actor;
    if (desc.setSubstance) {
        object.substance = desc.substance;
        object.flags     = static_cast<u16>(object.flags | kObjectSubstanceSet);
    }
    describeBody(object, *rigid);
    if (!object.has(kObjectActive)) {
        object.temperature = restTemperature(object);
        const SubstanceProps& p = props(object.substance);
        object.baseIce = p.melts ? std::max(rigid->material.density, 1.0f) * std::max(rigid->collider.computeVolume(), 1.0e-6f) : 0.0f;
        object.ice     = object.baseIce;
    }
    return handle;
}

bool ElementWorld::addBody(ObjectHandle object, BodyHandle body) {
    if (!m_objects.contains(object) || !m_world->isAlive(body)) {
        return false;
    }
    if (const BodyLink* found = findLink(body)) {
        if (!found->patch.isNull()) {
            return false;
        }
        if (found->object != object && m_objects.contains(found->object)) {
            release(found->object); // it was found by a source on its own: it is part of this thing now
        }
        if (found->object == object) {
            return true; // already part of it
        }
    }
    link(body, object, {});
    // The thing is all of its bodies (v0.6.7C-R1): their surface, the mass
    // near it, the water they can hold. A standing stone bound by its plinth
    // alone had a third of the surface it has, and a strike heated it three
    // times as much. A character's description is its own (createActor).
    ElementObject* whole   = m_objects.get(object);
    const RigidBody* rigid = m_world->getBody(body);
    if (whole != nullptr && rigid != nullptr && !whole->has(kObjectActor) && whole->body != body) {
        const bool atRest = std::fabs(whole->temperature - restTemperature(*whole)) < 1.0e-3f;
        ElementObject part = *whole;
        describeBody(part, *rigid);
        const f32 volume    = whole->size * whole->area / 6.0f + part.size * part.area / 6.0f;
        whole->area        += part.area;
        whole->size         = 6.0f * volume / whole->area;
        whole->extent       = std::max(whole->extent, part.extent);
        whole->heatCapacity += part.heatCapacity;
        whole->maxWater    += part.maxWater;
        if (atRest) {
            whole->temperature = restTemperature(*whole);
        }
    }
    return true;
}

ObjectHandle ElementWorld::createActor(const ActorDesc& desc) {
    if (!isFinite(desc.mass) || !isFinite(desc.radius) || !isFinite(desc.height) || desc.radius <= 0.0f || desc.height <= 0.0f ||
        m_objects.size() >= kMaxObjects) {
        return {};
    }
    const SubstanceProps& p = props(desc.substance);
    ElementObject object{};
    object.substance       = desc.substance;
    object.flags           = static_cast<u16>(kObjectActor | kObjectPinned | (desc.reportExposure ? kObjectReports : 0u));
    object.actor           = desc.actor;
    object.baseCollider    = Collider::makeSphere(desc.radius); // the capsule's radius is kept here
    const f32 height       = std::max(desc.height, 2.0f * desc.radius);
    object.actorHalfHeight = 0.5f * height - desc.radius;
    object.actorMass       = std::max(desc.mass, 1.0f);
    object.area            = 2.0f * math::kPi * desc.radius * height;
    object.size            = 2.0f * desc.radius;
    object.extent          = 0.5f * height;
    const f32 layerMass    = std::min(1000.0f * object.area * std::max(p.thermalDepth, 0.0f), object.actorMass);
    object.heatCapacity    = std::max(p.specificHeat * layerMass, kMinCapacity);
    object.maxWater        = std::max(p.absorbency, 0.0f) * object.area;
    object.temperature     = restTemperature(object);
    const ObjectHandle handle = m_objects.insert(object);
    m_actors.push_back(handle);
    m_actorWind.push_back({handle, Vec3::zero()});
    return handle;
}

bool ElementWorld::setActorCapsule(ObjectHandle actor, const Capsule& capsule) noexcept {
    ElementObject* object = m_objects.get(actor);
    if (object == nullptr || !object->has(kObjectActor) || !isFinite(capsule.pointA) || !isFinite(capsule.pointB)) {
        return false;
    }
    const Vec3 axis         = capsule.pointB - capsule.pointA;
    const f32 length        = axis.length();
    object->position        = (capsule.pointA + capsule.pointB) * 0.5f;
    object->actorHalfHeight = 0.5f * length;
    object->actorAxis       = length > 1.0e-5f ? axis / length : Vec3::unitY();
    return true;
}

void ElementWorld::activate(ObjectHandle handle, ElementObject& object) {
    if (object.has(kObjectActive)) {
        return;
    }
    object.flags       = static_cast<u16>(object.flags | kObjectActive);
    object.activeIndex = static_cast<u32>(m_active.size());
    m_active.push_back(handle);
}

void ElementWorld::deactivate(ElementObject& object) noexcept {
    if (!object.has(kObjectActive)) {
        return;
    }
    const u32 index = object.activeIndex;
    if (index < m_active.size()) {
        m_active[index] = m_active.back();
        m_active.pop_back();
        if (index < m_active.size()) {
            if (ElementObject* moved = m_objects.get(m_active[index])) {
                moved->activeIndex = index;
            }
        }
    }
    object.flags          = static_cast<u16>(object.flags & ~kObjectActive);
    object.neighbourCount = 0;
}

// Puts a body back as it was before it melted or was parked.
void ElementWorld::restoreBody(ElementObject& object) noexcept {
    if (object.has(kObjectActor) || (object.appliedScale == 1.0f && !object.has(kObjectConsumed))) {
        return;
    }
    if (RigidBody* body = m_world->getBodyMut(object.body)) {
        body->collider     = object.baseCollider;
        body->filter       = object.baseFilter;
        body->gravityScale = object.baseGravityScale;
        body->recalculateMassProperties();
        body->updateWorldInertia();
        body->wakeUp();
    }
    object.appliedScale = 1.0f;
    object.flags        = static_cast<u16>(object.flags & ~kObjectConsumed);
}

void ElementWorld::release(ObjectHandle handle) {
    ElementObject* object = m_objects.get(handle);
    if (object == nullptr) {
        return;
    }
    if (object->burning() && m_burning > 0u) {
        --m_burning;
    }
    deactivate(*object);
    restoreBody(*object);
    if (object->has(kObjectActor)) {
        for (usize i = 0; i < m_actors.size(); ++i) {
            if (m_actors[i] == handle) {
                m_actors.erase(m_actors.begin() + static_cast<std::ptrdiff_t>(i));
                m_actorWind.erase(m_actorWind.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
    }
    m_links.erase(std::remove_if(m_links.begin(), m_links.end(),
                                 [handle](const BodyLink& entry) noexcept { return entry.object == handle; }),
                  m_links.end());
    m_objects.erase(handle);
}

bool ElementWorld::unbind(ObjectHandle object) {
    if (!m_objects.contains(object)) {
        return false;
    }
    release(object);
    return true;
}

f32 ElementWorld::conductivityOf(const ElementObject& object) const noexcept {
    const f32 dry = props(object.substance).electricalConductivity;
    const f32 wet = object.wetness() * object.waterConductivity;
    return clamp01(std::max(dry, wet));
}

f32 ElementWorld::massFraction(BodyHandle body) const noexcept {
    const BodyLink* found = findLink(body);
    if (found == nullptr) {
        return 1.0f;
    }
    const ElementObject* object = m_objects.get(found->object);
    if (object == nullptr) {
        return 1.0f;
    }
    return object->has(kObjectConsumed) ? 0.0f : object->massFraction;
}

Vec3 ElementWorld::actorWindForce(ObjectHandle actor) const noexcept {
    for (const ActorWind& entry : m_actorWind) {
        if (entry.actor == actor) {
            return entry.force;
        }
    }
    return Vec3::zero();
}

ObjectView ElementWorld::inspect(ObjectHandle handle) const noexcept {
    ObjectView view{};
    const ElementObject* object = m_objects.get(handle);
    if (object == nullptr) {
        return view;
    }
    view.known        = true;
    view.tracked      = true;
    view.substance    = object->substance;
    view.props        = &props(object->substance);
    view.temperature  = object->temperature;
    view.water        = object->water;
    view.ice          = object->ice;
    view.wetness      = object->wetness();
    view.conductivity = conductivityOf(*object);
    view.fuel         = object->fuel;
    view.flame        = object->flame;
    view.massFraction = object->has(kObjectConsumed) ? 0.0f : object->massFraction;
    view.burning      = object->burning();
    view.charred      = object->has(kObjectCharred);
    view.consumed     = object->has(kObjectConsumed);
    return view;
}

ObjectView ElementWorld::inspect(BodyHandle body) const noexcept {
    if (const BodyLink* found = findLink(body); found != nullptr && found->patch.isNull()) {
        return inspect(found->object);
    }
    ObjectView view{};
    const RigidBody* rigid = m_world->getBody(body);
    if (rigid == nullptr) {
        return view;
    }
    view.known     = true;
    view.substance = rigid->material.substance;
    view.props     = &props(view.substance);
    ElementObject probe{};
    probe.substance = view.substance;
    describeBody(probe, *rigid);
    view.temperature  = restTemperature(probe);
    view.conductivity = clamp01(view.props->electricalConductivity);
    if (view.props->melts) {
        view.ice = std::max(rigid->material.density, 1.0f) * std::max(rigid->collider.computeVolume(), 1.0e-6f);
    }
    return view;
}

// Half its surface faces a source, and no more of it than the source covers.
f32 ElementWorld::exchangeArea(const ElementObject& object, f32 sourceRadius) const noexcept {
    return std::min(0.5f * object.area, math::kPi * sourceRadius * sourceRadius);
}

f32 ElementWorld::surfaceDistance(const ElementObject& object, const Vec3& point) const noexcept {
    if (object.has(kObjectActor)) {
        const Vec3 half = object.actorAxis * object.actorHalfHeight;
        return std::max(pointSegmentDistance(point, object.position - half, object.position + half) - object.baseCollider.radius, 0.0f);
    }
    const RigidBody* body = m_world->getBody(object.body);
    if (body == nullptr) {
        return 1.0e9f;
    }
    return std::max(SpatialQuery::closestSegmentBody(*body, point, point).distance, 0.0f);
}

// One conductance towards one temperature, for this update.
void ElementWorld::feed(ObjectHandle handle, ElementObject& object, f32 conductance, f32 temperature, const Attribution& by) {
    if (!(conductance > 0.0f) || !isFinite(conductance) || !isFinite(temperature)) {
        return;
    }
    object.gSum  += conductance;
    object.gtSum += conductance * temperature;
    if (hasAttribution(by)) {
        (temperature > object.temperature ? object.heatBy : object.coldBy) = by;
    }
    activate(handle, object);
}

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------
HeatSourceHandle ElementWorld::addHeatSource(const HeatSourceDesc& desc) {
    if (!isFinite(desc.position) || !isFinite(desc.radius) || desc.radius <= 0.0f || !isFinite(desc.temperature) ||
        !isFinite(desc.conductance) || desc.conductance < 0.0f || !isFinite(desc.duration) || m_sources.size() >= kMaxHeatSources) {
        return {};
    }
    HeatSource source{};
    source.desc             = desc;
    source.desc.temperature = std::clamp(desc.temperature, kMinTemperature, kMaxTemperature);
    return m_sources.insert(source);
}

bool ElementWorld::moveHeatSource(HeatSourceHandle source, const Vec3& position) noexcept {
    HeatSource* s = m_sources.get(source);
    if (s == nullptr || !isFinite(position)) {
        return false;
    }
    s->desc.position = position;
    return true;
}

bool ElementWorld::removeHeatSource(HeatSourceHandle source) noexcept { return m_sources.erase(source); }

WindHandle ElementWorld::addWind(const WindDesc& desc) {
    const Vec3 direction = desc.direction.normalized();
    if (!isFinite(desc.origin) || !isFinite(desc.direction) || direction.lengthSquared() < 0.5f || !isFinite(desc.length) ||
        desc.length <= 0.0f || !isFinite(desc.radius) || desc.radius <= 0.0f || !isFinite(desc.speed) || desc.speed < 0.0f ||
        !isFinite(desc.duration) || m_winds.size() >= kMaxWinds) {
        return {};
    }
    Wind wind{};
    wind.desc           = desc;
    wind.desc.direction = direction;
    return m_winds.insert(wind);
}

bool ElementWorld::removeWind(WindHandle wind) noexcept { return m_winds.erase(wind); }

Vec3 ElementWorld::windAt(const Vec3& point) const noexcept {
    Vec3 sum{};
    for (const Wind& wind : m_winds.dense()) {
        sum += wind.desc.direction * (wind.desc.speed * windStrength(wind.desc, point, 0.0f));
    }
    return sum;
}

bool ElementWorld::exposeTo(BodyHandle body, ObjectHandle objectHandle, f32 temperature, f32 conductance, f32 seconds, const Attribution& by) {
    if (!isFinite(temperature) || !isFinite(conductance) || !isFinite(seconds) || conductance <= 0.0f || seconds <= 0.0f) {
        return false;
    }
    ObjectHandle handle = objectHandle;
    ElementObject* object = m_objects.get(handle);
    if (object == nullptr) {
        object = touch(body, &handle);
    }
    if (object == nullptr) {
        return false;
    }
    // What `seconds` of that contact would do, given at once. It goes in as
    // heat, so that water on the object still takes its share of it.
    const f32 capacity = object->heatCapacity + m_config.waterSpecificHeat * object->water;
    const f32 g        = conductance * 0.5f * object->area;
    const f32 share    = 1.0f - std::exp(-g * seconds / std::max(capacity, kMinCapacity));
    const f32 target   = std::clamp(temperature, kMinTemperature, kMaxTemperature);
    object->heatIn    += capacity * (target - object->temperature) * share;
    if (hasAttribution(by)) {
        (target > object->temperature ? object->heatBy : object->coldBy) = by;
    }
    activate(handle, *object);
    return true;
}

bool ElementWorld::discharge(const DischargeDesc& desc) {
    if (!isFinite(desc.point) || !isFinite(desc.charge) || desc.charge <= 0.0f || m_pulseQueue.size() >= kMaxPulses) {
        ++m_stats.pulsesRefused;
        return false;
    }
    m_pulseQueue.push_back(desc); // capacity reserved in the constructor
    return true;
}

// ---------------------------------------------------------------------------
// Water
// ---------------------------------------------------------------------------
// Puts water on an object, up to what it holds; the water brings its own
// temperature and conductivity. Returns what the object took.
f32 ElementWorld::wetObject(ElementObject& object, f32 kilograms, f32 conductivity) noexcept {
    const f32 room = std::max(object.maxWater - object.water, 0.0f);
    const f32 take = std::min(std::max(kilograms, 0.0f), room);
    if (!(take > 0.0f)) {
        return 0.0f;
    }
    const f32 before         = object.water;
    object.waterConductivity = (object.waterConductivity * before + clamp01(conductivity) * take) / (before + take);
    // Mixing: the water arrives at the world's temperature (or at freezing on something colder).
    const f32 waterT   = std::max(m_config.ambientTemperature, 0.0f);
    const f32 capacity = object.heatCapacity + m_config.waterSpecificHeat * before;
    const f32 added    = m_config.waterSpecificHeat * take;
    object.temperature = (capacity * object.temperature + added * waterT) / (capacity + added);
    object.water       = before + take;
    return take;
}

// Finds the puddle a quantity of water belongs to (or makes one) on the ground
// under `point`. Returns the kilograms that stayed.
f32 ElementWorld::depositOnGround(const Vec3& point, f32 kilograms, f32 conductivity, f32 temperature, const Attribution& by) {
    if (!(kilograms > 0.0f) || !isFinite(kilograms) || !isFinite(point)) {
        return 0.0f;
    }
    QueryFilter filter{};
    filter.bodyTypes = kQueryStatic;
    ++m_stats.spatialQueries;
    const RaycastHit hit = m_world->raycast(point + Vec3{0.0f, 0.35f, 0.0f}, Vec3{0.0f, -1.0f, 0.0f}, kGroundSearch + 0.35f, filter);
    if (!hit.hit || hit.normal.y < 0.7f) {
        m_stats.waterLost += kilograms; // nothing under it, or ground too steep to hold water
        return 0.0f;
    }
    PatchHandle handle = patchOfSlab(hit.body);
    Vec3 ground        = hit.point;
    if (!handle.isNull()) {
        ground = m_patches.get(handle)->center; // on the ice of a frozen puddle: it is that puddle's water
    } else {
        f32 best = 1.0e9f;
        for (usize i = 0; i < m_patches.size(); ++i) {
            const SurfacePatch& patch = m_patches.atDense(i);
            const Vec3 to             = ground - patch.center;
            const f32 horizontal      = std::hypot(to.x, to.z);
            if (std::fabs(to.y) < 0.3f && horizontal <= patch.radius + 0.25f && horizontal < best) {
                best   = horizontal;
                handle = m_patches.handleAt(i);
            }
        }
    }
    if (handle.isNull()) {
        if (m_patches.size() >= kMaxPatches) {
            // No room for another: the nearest one takes it, if one is near.
            f32 best = 2.5f;
            for (usize i = 0; i < m_patches.size(); ++i) {
                const f32 distance = (m_patches.atDense(i).center - ground).length();
                if (distance < best) {
                    best   = distance;
                    handle = m_patches.handleAt(i);
                }
            }
            if (handle.isNull()) {
                ++m_stats.patchesRefused;
                m_stats.waterLost += kilograms;
                return 0.0f;
            }
        } else {
            SurfacePatch patch{};
            patch.center       = ground;
            patch.normal       = hit.normal.normalized();
            patch.radius       = m_config.patchMinRadius;
            patch.temperature  = temperature;
            patch.conductivity = clamp01(conductivity);
            patch.pollTimer    = 0.03f * static_cast<f32>(m_patches.size() % 8u);
            handle             = m_patches.insert(patch);
        }
    }
    SurfacePatch& patch = *m_patches.get(handle);
    const f32 before    = patch.water + patch.ice;
    const f32 capacity  = m_config.groundCapacity * patch.area() + m_config.waterSpecificHeat * patch.water + m_config.iceSpecificHeat * patch.ice;
    const f32 added     = m_config.waterSpecificHeat * kilograms;
    patch.temperature   = (capacity * patch.temperature + added * temperature) / (capacity + added);
    patch.conductivity  = (patch.conductivity * before + clamp01(conductivity) * kilograms) / (before + kilograms);
    patch.water        += kilograms;
    patch.by            = hasAttribution(by) ? by : patch.by;
    // It spreads to the film it keeps, as far as a puddle may reach; beyond
    // that it only gets deeper, and past four films of depth it runs off.
    const f32 nominal   = std::max(m_config.patchNominalDepth, 0.1f);
    const f32 maxRadius = std::max(m_config.patchMaxRadius, m_config.patchMinRadius);
    const f32 wanted    = std::sqrt((patch.water + patch.ice) / (nominal * math::kPi));
    patch.radius        = std::max(patch.radius, std::clamp(wanted, m_config.patchMinRadius, maxRadius));
    const f32 holds     = 4.0f * nominal * patch.area();
    f32 kept            = kilograms;
    if (patch.water + patch.ice > holds) {
        const f32 over     = std::min(patch.water + patch.ice - holds, patch.water);
        patch.water       -= over;
        m_stats.waterLost += over;
        kept               = std::max(kilograms - over, 0.0f);
    }
    return kept;
}

f32 ElementWorld::addWater(const Vec3& point, f32 radius, f32 kilograms, f32 conductivity, const Attribution& by) {
    if (!isFinite(point) || !isFinite(radius) || radius <= 0.0f || !isFinite(kilograms) || kilograms <= 0.0f || !isFinite(conductivity)) {
        return 0.0f;
    }
    // What is within reach of the splash: each thing once.
    m_sourceHits.clear();
    ++m_stats.spatialQueries;
    m_world->overlapSphere(point, radius, m_queryScratch);
    for (const BodyHandle body : m_queryScratch) {
        ObjectHandle handle{};
        if (touch(body, &handle) != nullptr) {
            m_sourceHits.push_back({handle.bits(), 0.0f});
        }
    }
    for (const ObjectHandle actor : m_actors) {
        if (const ElementObject* object = m_objects.get(actor); object != nullptr && surfaceDistance(*object, point) <= radius) {
            m_sourceHits.push_back({actor.bits(), 0.0f});
        }
    }
    std::sort(m_sourceHits.begin(), m_sourceHits.end(), [](const SourceHit& a, const SourceHit& b) noexcept { return a.object < b.object; });
    m_sourceHits.erase(std::unique(m_sourceHits.begin(), m_sourceHits.end(),
                                   [](const SourceHit& a, const SourceHit& b) noexcept { return a.object == b.object; }),
                       m_sourceHits.end());

    f32 left = kilograms;
    if (!m_sourceHits.empty()) {
        // Half of it lands on things, shared equally; what they cannot hold goes on down.
        const f32 each = 0.5f * kilograms / static_cast<f32>(m_sourceHits.size());
        for (const SourceHit& hit : m_sourceHits) {
            const ObjectHandle handle = ObjectHandle::fromBits(hit.object);
            ElementObject* object     = m_objects.get(handle);
            if (object == nullptr || object->has(kObjectConsumed)) {
                continue;
            }
            const f32 taken = wetObject(*object, each, conductivity);
            if (taken > 0.0f) {
                left -= taken;
                activate(handle, *object);
            }
        }
    }
    const f32 onGround = depositOnGround(point, left, conductivity, std::max(m_config.ambientTemperature, 0.0f), by);
    pushEvent(ElementEvent::Type::Splash, point, kilograms);
    return (kilograms - left) + onGround;
}

void ElementWorld::placeFixture(const FixtureDesc& fixture) {
    if (m_patches.size() >= kMaxPatches) {
        ++m_stats.patchesRefused;
        return;
    }
    QueryFilter filter{};
    filter.bodyTypes = kQueryStatic;
    const RaycastHit hit = m_world->raycast(fixture.point + Vec3{0.0f, 0.5f, 0.0f}, Vec3{0.0f, -1.0f, 0.0f}, 2.0f, filter);
    SurfacePatch patch{};
    patch.center       = hit.hit ? hit.point : fixture.point;
    patch.normal       = (hit.hit && hit.normal.y > 0.7f) ? hit.normal.normalized() : Vec3::unitY();
    patch.radius       = fixture.radius;
    patch.conductivity = clamp01(fixture.conductivity);
    patch.temperature  = fixture.temperature;
    patch.flags        = kPatchFixture;
    (fixture.temperature < 0.0f ? patch.ice : patch.water) = fixture.kilograms;
    patch.pollTimer    = 0.03f * static_cast<f32>(m_patches.size() % 8u);
    m_patches.insert(patch);
}

PatchHandle ElementWorld::addPatch(const Vec3& groundPoint, f32 radius, f32 kilograms, f32 conductivity, f32 temperature, bool fixture) {
    if (!isFinite(groundPoint) || !isFinite(radius) || radius <= 0.0f || !isFinite(kilograms) || kilograms <= 0.0f ||
        !isFinite(conductivity) || !isFinite(temperature) || m_patches.size() >= kMaxPatches) {
        return {};
    }
    const FixtureDesc desc{groundPoint, radius, kilograms, conductivity, std::clamp(temperature, kMinTemperature, kBoilingPoint)};
    if (fixture) {
        m_fixtures.push_back(desc);
    }
    const usize before = m_patches.size();
    placeFixture(desc);
    if (m_patches.size() == before) {
        return {};
    }
    const PatchHandle handle = m_patches.handleAt(m_patches.size() - 1u);
    if (!fixture) {
        m_patches.get(handle)->flags = 0;
    }
    return handle;
}

PatchHandle ElementWorld::patchAt(const Vec3& point) const noexcept {
    PatchHandle found{};
    f32 best = 1.0e9f;
    for (usize i = 0; i < m_patches.size(); ++i) {
        const SurfacePatch& patch = m_patches.atDense(i);
        const Vec3 to             = point - patch.center;
        const f32 horizontal      = std::hypot(to.x, to.z);
        if (std::fabs(to.y) <= 0.35f && horizontal <= patch.radius && horizontal < best) {
            best  = horizontal;
            found = m_patches.handleAt(i);
        }
    }
    return found;
}

// The slab of ice of a frozen puddle: a thin static body, of the ice the
// solver already knows, inscribed in the disc. Made when enough of the puddle
// is frozen, remade when the puddle has grown, removed when it thaws.
void ElementWorld::updateSlab(PatchHandle handle, SurfacePatch& patch) {
    const f32 area      = std::max(patch.area(), 1.0e-3f);
    const f32 density   = patch.ice / area;
    const bool hasSlab  = m_world->isAlive(patch.slab);
    const f32 threshold = std::max(m_config.iceSlabThreshold, 1.0e-3f);
    const bool want     = hasSlab ? density >= 0.6f * threshold : density >= threshold;
    if (hasSlab && (!want || std::fabs(patch.radius - patch.slabRadius) > 0.15f * patch.slabRadius)) {
        unlink(patch.slab);
        m_world->removeBody(patch.slab);
        patch.slab = {};
    } else if (!hasSlab) {
        patch.slab = {}; // the world may have been cleared under us
    }
    if (want && patch.slab.isNull()) {
        const f32 half  = 0.72f * patch.radius;
        const f32 thick = std::max(m_config.slabThickness, 0.004f);
        patch.slab      = m_world->createBody(BodyType::Static, Collider::makeBox({half, 0.5f * thick, half}), PhysicsMaterial::ice(),
                                              patch.center + patch.normal * (0.5f * thick), rotationFromUp(patch.normal));
        patch.slabRadius = patch.radius;
        link(patch.slab, {}, handle);
    }
    const bool frozen = !patch.slab.isNull();
    if (frozen != patch.frozen()) {
        patch.flags = static_cast<u8>(frozen ? (patch.flags | kPatchFrozen) : (patch.flags & ~kPatchFrozen));
        pushEvent(frozen ? ElementEvent::Type::Froze : ElementEvent::Type::Thawed, patch.center, patch.radius);
    }
}

void ElementWorld::removePatch(PatchHandle handle) {
    SurfacePatch* patch = m_patches.get(handle);
    if (patch == nullptr) {
        return;
    }
    if (!patch->slab.isNull()) {
        unlink(patch->slab);
        m_world->removeBody(patch->slab); // false, harmlessly, if the world was cleared
    }
    m_patches.erase(handle);
}

// ---------------------------------------------------------------------------
// Heat
// ---------------------------------------------------------------------------
// One tick of a lumped temperature with water and ice on it. The exchange with
// everything it is coupled to is integrated exactly (T tends to the mean of
// the temperatures weighted by their conductances, at the rate sum / capacity),
// so no conductance, however large, can overshoot. Then the latent heats: at
// 0 deg C freezing gives heat back and melting takes it, each limited by the
// heat there is; above 100 deg C water boils off, taking its heat with it.
// On a body, the temperature is the body's surface: it may be far above 100
// deg C with water still on it, boiling at a rate that grows with the excess.
// Water on the ground (`bulkWater`) is itself what is hot: it stays at 100
// deg C while any is left, boiling at a bounded rate.
void ElementWorld::applyHeat(f32& temperature, f32& water, f32& ice, f32 capacity, f32 area, f32 gSum, f32 gtSum, f32 heatIn, f32 dt,
                             bool bulkWater, f32& evaporated) const noexcept {
    evaporated   = 0.0f;
    capacity     = std::max(capacity, kMinCapacity);
    f32 t        = temperature;
    if (gSum > 0.0f) {
        const f32 target = gtSum / gSum;
        t                = target + (t - target) * std::exp(-gSum * dt / capacity);
    }
    t += heatIn / capacity;
    const f32 fusion = std::max(m_config.latentFusion, 1.0f);
    if (t < 0.0f && water > 0.0f) {
        const f32 frozen = std::min(water, capacity * (0.0f - t) / fusion);
        water -= frozen;
        ice   += frozen;
        t     += frozen * fusion / capacity;
    } else if (t > 0.0f && ice > 0.0f) {
        const f32 melted = std::min(ice, capacity * t / fusion);
        ice   -= melted;
        water += melted;
        t     -= melted * fusion / capacity;
    }
    if (t > kBoilingPoint && water > 0.0f) {
        const f32 vaporization = std::max(m_config.latentVaporization, 1.0f);
        const f32 excess       = t - kBoilingPoint;
        const f32 rate         = bulkWater ? std::max(m_config.poolBoilRate, 0.0f) : std::max(m_config.boilCoefficient, 0.0f) * excess;
        const f32 boiled       = std::min({water, rate * area * dt, capacity * excess / vaporization});
        water      -= boiled;
        t          -= boiled * vaporization / capacity;
        evaporated  = boiled;
        if (bulkWater && water > 0.0f) {
            t = kBoilingPoint;
        }
    }
    temperature = isFinite(t) ? std::clamp(t, kMinTemperature, kMaxTemperature) : m_config.ambientTemperature;
    water       = (isFinite(water) && water > 0.0f) ? water : 0.0f;
    ice         = (isFinite(ice) && ice > 0.0f) ? ice : 0.0f;
}

void ElementWorld::stepSources(f32 dt) {
    for (usize i = 0; i < m_sources.size();) {
        HeatSource& source = m_sources.atDense(i);
        source.age += dt;
        if (source.desc.duration > 0.0f && source.age >= source.desc.duration) {
            m_sources.erase(m_sources.handleAt(i)); // the last one takes this place
        } else {
            ++i;
        }
    }
    for (usize i = 0; i < m_sources.size(); ++i) {
        const HeatSourceDesc desc = m_sources.atDense(i).desc;
        // Bodies, through the broadphase. A thing of several bodies is reached once, by its nearest.
        m_sourceHits.clear();
        ++m_stats.spatialQueries;
        m_world->overlapSphere(desc.position, desc.radius, m_queryScratch);
        for (const BodyHandle body : m_queryScratch) {
            const RigidBody* rigid = m_world->getBody(body);
            if (rigid == nullptr) {
                continue;
            }
            const f32 distance = std::max(SpatialQuery::closestSegmentBody(*rigid, desc.position, desc.position).distance, 0.0f);
            ObjectHandle handle{};
            if (distance < desc.radius) {
                const ElementObject* object = touch(body, &handle);
                // A character's proxies are the character: reached below, by its capsule.
                if (object != nullptr && !object->has(kObjectActor)) {
                    m_sourceHits.push_back({handle.bits(), distance});
                }
            }
        }
        std::sort(m_sourceHits.begin(), m_sourceHits.end(), [](const SourceHit& a, const SourceHit& b) noexcept {
            return a.object != b.object ? a.object < b.object : a.distance < b.distance;
        });
        u64 previous = 0;
        for (const SourceHit& hit : m_sourceHits) {
            if (hit.object == previous) {
                continue;
            }
            previous                  = hit.object;
            const ObjectHandle handle = ObjectHandle::fromBits(hit.object);
            ElementObject* object     = m_objects.get(handle);
            if (object == nullptr || object->has(kObjectConsumed)) {
                continue;
            }
            feed(handle, *object, desc.conductance * exchangeArea(*object, desc.radius) * (1.0f - hit.distance / desc.radius),
                 desc.temperature, desc.by);
        }
        for (const ObjectHandle actor : m_actors) {
            ElementObject* object = m_objects.get(actor);
            if (object == nullptr) {
                continue;
            }
            const f32 distance = surfaceDistance(*object, desc.position);
            if (distance < desc.radius) {
                feed(actor, *object, desc.conductance * exchangeArea(*object, desc.radius) * (1.0f - distance / desc.radius),
                     desc.temperature, desc.by);
            }
        }
        // Puddles: the part of the disc the source covers.
        for (SurfacePatch& patch : m_patches.dense()) {
            const Vec3 to    = desc.position - patch.center;
            const f32 height = Vec3::dot(to, patch.normal);
            if (std::fabs(height) >= desc.radius) {
                continue;
            }
            const f32 reach      = std::sqrt(desc.radius * desc.radius - height * height);
            const f32 horizontal = (to - patch.normal * height).length();
            if (horizontal >= reach + patch.radius) {
                continue;
            }
            const f32 smaller = std::min(reach, patch.radius);
            const f32 overlap = (horizontal + smaller <= std::max(reach, patch.radius))
                ? 1.0f : clamp01((reach + patch.radius - horizontal) / (2.0f * std::max(smaller, 1.0e-3f)));
            const f32 g       = desc.conductance * math::kPi * smaller * smaller * overlap * (1.0f - std::fabs(height) / desc.radius);
            patch.gSum  += g;
            patch.gtSum += g * desc.temperature;
            if (hasAttribution(desc.by)) {
                patch.by = desc.by;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Wind
// ---------------------------------------------------------------------------
// Drag of moving air on what is in it: F = 0.5 * rho * Cd * A * |v| * v with v
// the air's velocity relative to the body and A the area the body shows to it.
// Light and broad things answer more than heavy and compact ones because that
// is what the formula and the solver's friction say, not because of a table.
void ElementWorld::stepWinds(f32 dt) {
    for (ActorWind& entry : m_actorWind) {
        entry.force = Vec3::zero();
    }
    for (usize i = 0; i < m_winds.size();) {
        Wind& wind = m_winds.atDense(i);
        wind.age  += dt;
        if (wind.desc.duration > 0.0f && wind.age >= wind.desc.duration) {
            m_winds.erase(m_winds.handleAt(i));
        } else {
            ++i;
        }
    }
    const f32 pressure = 0.5f * std::max(m_config.airDensity, 0.0f) * std::max(m_config.dragCoefficient, 0.0f);
    QueryFilter filter{};
    filter.bodyTypes = kQueryDynamic;
    for (usize i = 0; i < m_winds.size(); ++i) {
        const WindDesc desc = m_winds.atDense(i).desc;
        const Capsule volume{desc.origin, desc.origin + desc.direction * desc.length, desc.radius};
        ++m_stats.spatialQueries;
        m_world->overlapCapsule(volume, m_queryScratch, filter);
        for (const BodyHandle handle : m_queryScratch) {
            const RigidBody* seen = m_world->getBody(handle);
            if (seen == nullptr || !seen->hasFiniteMass()) {
                continue;
            }
            if (desc.by.owner != 0u) {
                if (const BodyLink* found = findLink(handle)) {
                    const ElementObject* object = m_objects.get(found->object);
                    if (object != nullptr && object->actor == desc.by.owner) {
                        continue; // whoever raised the wind is not pushed by it
                    }
                }
            }
            const f32 strength = windStrength(desc, seen->position, colliderExtent(seen->collider));
            if (!(strength > 0.0f)) {
                continue;
            }
            const Vec3 relative = desc.direction * (desc.speed * strength) - seen->linearVelocity;
            const f32 speed     = relative.length();
            if (!(speed > 0.05f)) {
                continue;
            }
            const f32 force = std::min(pressure * projectedArea(*seen, relative / speed) * speed * speed,
                                       std::max(m_config.maxWindAcceleration, 0.0f) * seen->mass);
            if (!(force > 0.0f) || !isFinite(force)) {
                continue;
            }
            m_world->getBodyMut(handle)->applyForce(relative * (force / speed));
            ++m_stats.windPushed;
        }
        for (usize a = 0; a < m_actors.size(); ++a) {
            const ElementObject* object = m_objects.get(m_actors[a]);
            if (object == nullptr || (desc.by.owner != 0u && object->actor == desc.by.owner)) {
                continue;
            }
            const f32 strength = windStrength(desc, object->position, object->baseCollider.radius);
            if (!(strength > 0.0f)) {
                continue;
            }
            const f32 speed  = desc.speed * strength;
            const f32 area   = 2.0f * object->baseCollider.radius * 2.0f * (object->actorHalfHeight + object->baseCollider.radius);
            const f32 force  = std::min(pressure * area * speed * speed, std::max(m_config.maxActorWindAcceleration, 0.0f) * object->actorMass);
            m_actorWind[a].force += desc.direction * force;
        }
    }
}

// ---------------------------------------------------------------------------
// Neighbours: flames and contact
// ---------------------------------------------------------------------------
// A burning body heats what is within reach of its flames; a hot or cold one
// exchanges heat with what it touches. Neighbours are found through the
// broadphase every neighbourInterval and remembered in between.
void ElementWorld::stepNeighbours(ObjectHandle handle, f32 dt) {
    ElementObject* self = m_objects.get(handle);
    if (self == nullptr || self->has(kObjectActor) || self->has(kObjectConsumed)) {
        return;
    }
    const bool burning = self->burning();
    if (!burning && std::fabs(self->temperature - m_config.ambientTemperature) < m_config.emitterDelta) {
        self->neighbourCount = 0;
        return;
    }
    const RigidBody* rigid = m_world->getBody(self->body);
    if (rigid == nullptr) {
        return; // stepObject() drops the record
    }
    const AABB bounds = boundsOf(*rigid);
    const f32 reach   = burning ? std::max(m_config.flameReach, m_config.contactGap) : m_config.contactGap;
    self->neighbourTimer -= dt;
    if (self->neighbourTimer <= 0.0f) {
        self->neighbourTimer = std::max(m_config.neighbourInterval, dt);
        self->neighbourCount = 0;
        ++m_stats.spatialQueries;
        m_world->overlapAabb(bounds.expanded(reach), m_queryScratch);
        for (const BodyHandle other : m_queryScratch) {
            const BodyLink* found = findLink(other);
            if (found != nullptr && (!found->patch.isNull() || found->object == handle)) {
                continue; // a slab of ice, or another body of this same thing
            }
            if (found != nullptr) {
                const ElementObject* linked = m_objects.get(found->object);
                if (linked != nullptr && linked->has(kObjectActor)) {
                    continue; // a character's proxy: characters are reached by their capsule
                }
            }
            const RigidBody* body = m_world->getBody(other);
            if (body == nullptr || (found == nullptr && (body->type == BodyType::Kinematic ||
                                                         colliderExtent(body->collider) > m_config.maxLumpedExtent))) {
                continue;
            }
            const f32 gap = aabbGap(bounds, boundsOf(*body));
            if (gap > reach) {
                continue;
            }
            // Keep the nearest kMaxNeighbours, in order.
            usize place = self->neighbourCount;
            while (place > 0u && self->neighbourGap[place - 1u] > gap) {
                --place;
            }
            if (place >= ElementObject::kMaxNeighbours) {
                continue;
            }
            const usize last = std::min<usize>(self->neighbourCount, ElementObject::kMaxNeighbours - 1u);
            for (usize k = last; k > place; --k) {
                self->neighbours[k]   = self->neighbours[k - 1u];
                self->neighbourGap[k] = self->neighbourGap[k - 1u];
            }
            self->neighbours[place]   = other;
            self->neighbourGap[place] = gap;
            self->neighbourCount      = static_cast<u8>(std::min<usize>(self->neighbourCount + 1u, ElementObject::kMaxNeighbours));
        }
    }

    // What this body is to its neighbours, copied: touching a neighbour may
    // create its record and move every record in the store.
    const SubstanceProps& p   = props(self->substance);
    const f32 temperature     = self->temperature;
    const f32 area            = self->area;
    const f32 extent          = self->extent;
    const Vec3 position       = self->position;
    const f32 oxygen          = 1.0f + m_config.windFeedGain * clamp01(self->wind / std::max(m_config.windFeedSpeed, 0.1f));
    const f32 flameG          = burning ? m_config.flameConductance * self->flame * oxygen : 0.0f;
    const Attribution fire    = self->ignitedBy;
    const Attribution warmBy  = burning ? self->ignitedBy : self->heatBy;
    const Attribution coolBy  = self->coldBy;
    const u8 count            = self->neighbourCount;
    const std::array<BodyHandle, ElementObject::kMaxNeighbours> bodies = self->neighbours;
    const std::array<f32, ElementObject::kMaxNeighbours> gaps          = self->neighbourGap;
    m_stats.neighbourLinks += count;

    f32 selfG  = 0.0f;
    f32 selfGT = 0.0f;
    for (u8 k = 0; k < count; ++k) {
        ObjectHandle otherHandle{};
        ElementObject* other = touch(bodies[k], &otherHandle);
        if (other == nullptr || otherHandle == handle || other->has(kObjectConsumed)) {
            continue;
        }
        if (flameG > 0.0f && gaps[k] < reach) {
            feed(otherHandle, *other, flameG * exchangeArea(*other, reach + extent) * (1.0f - gaps[k] / reach), p.flameTemperature, fire);
        }
        if (gaps[k] <= m_config.contactGap) {
            // Contact, both ways. A pair of two emitters is settled by one of them.
            const bool otherEmits = other->burning() || std::fabs(other->temperature - m_config.ambientTemperature) >= m_config.emitterDelta;
            if (!otherEmits || handle.bits() < otherHandle.bits()) {
                const f32 g = std::min(p.contactConductance, props(other->substance).contactConductance) * std::min(area, other->area) / 6.0f;
                selfG      += g;
                selfGT     += g * other->temperature;
                feed(otherHandle, *other, g, temperature, temperature > other->temperature ? warmBy : coolBy);
            }
        }
    }
    if (flameG > 0.0f) {
        for (const ObjectHandle actorHandle : m_actors) {
            ElementObject* actor = m_objects.get(actorHandle);
            if (actor == nullptr) {
                continue;
            }
            const Vec3 half = actor->actorAxis * actor->actorHalfHeight;
            const f32 gap   = std::max(SpatialQuery::closestSegmentBody(*m_world->getBody(self->body), actor->position - half,
                                                                        actor->position + half).distance - actor->baseCollider.radius, 0.0f);
            if (gap < reach) {
                feed(actorHandle, *actor, flameG * exchangeArea(*actor, reach + extent) * (1.0f - gap / reach), p.flameTemperature, fire);
            }
        }
        // What burns over a puddle or a sheet of ice heats it.
        for (SurfacePatch& patch : m_patches.dense()) {
            const f32 above      = std::max(bounds.min.y - patch.center.y, 0.0f);
            const f32 horizontal = std::hypot(position.x - patch.center.x, position.z - patch.center.z);
            if (above >= reach || horizontal >= patch.radius + extent || bounds.max.y < patch.center.y) {
                continue;
            }
            const f32 footprint = std::min(patch.area(), math::kPi * (extent + reach) * (extent + reach));
            const f32 g         = flameG * footprint * clamp01((patch.radius + extent - horizontal) / std::max(extent, 1.0e-3f)) * (1.0f - above / reach);
            patch.gSum  += g;
            patch.gtSum += g * p.flameTemperature;
            if (hasAttribution(fire)) {
                patch.by = fire;
            }
        }
    }
    if (selfG > 0.0f) {
        self = m_objects.get(handle); // the store may have moved
        self->gSum  += selfG;
        self->gtSum += selfGT;
    }
}

// ---------------------------------------------------------------------------
// Combustion and melting
// ---------------------------------------------------------------------------
void ElementWorld::ignite(ElementObject& object, const Attribution& by) {
    object.flags     = static_cast<u16>(object.flags | kObjectBurning);
    object.flame     = clamp01(m_config.flameYoung);
    object.ignitedBy = by;
    ++m_burning;
    pushEvent(ElementEvent::Type::Ignited, object.position, object.extent);
}

void ElementWorld::extinguish(ElementObject& object, bool burntOut) {
    object.flags = static_cast<u16>(object.flags & ~kObjectBurning);
    object.flame = 0.0f;
    if (m_burning > 0u) {
        --m_burning;
    }
    if (burntOut) {
        object.fuel  = 0.0f;
        object.flags = static_cast<u16>(object.flags | kObjectCharred);
    }
    pushEvent(burntOut ? ElementEvent::Type::BurntOut : ElementEvent::Type::Extinguished, object.position, object.extent);
}

// A body of ice follows what is left of it: its collider and mass shrink in
// steps, the water it can no longer hold falls to the ground under it, and
// when too little is left it is gone (parked, so that reset() can bring it back).
void ElementWorld::meltBody(ElementObject& object) {
    object.ice          = std::min(object.ice, object.baseIce);
    object.massFraction = clamp01(object.ice / object.baseIce);
    const f32 scale     = std::cbrt(object.massFraction);
    const bool gone     = scale < kMinScale;
    f32 runoff          = std::max(object.water - object.maxWater, 0.0f);
    if (gone) {
        runoff      += object.ice + std::min(object.water, object.maxWater);
        object.ice   = 0.0f;
        object.water = 0.0f;
    } else {
        object.water = std::min(object.water, object.maxWater);
    }
    if (runoff > 0.0f) {
        depositOnGround(object.position, runoff, m_config.conductivityMeltwater, 0.5f, object.heatBy);
    }
    if (!gone && object.appliedScale - scale < kScaleStep) {
        return;
    }
    RigidBody* body = m_world->getBodyMut(object.body);
    if (body == nullptr) {
        return;
    }
    if (gone) {
        // Parked: it collides with nothing, no query sees it, and it does not fall.
        body->filter          = CollisionFilter{0u, 0u};
        body->gravityScale    = 0.0f;
        body->linearVelocity  = Vec3::zero();
        body->angularVelocity = Vec3::zero();
        object.massFraction   = 0.0f;
        object.flags          = static_cast<u16>(object.flags | kObjectConsumed);
        pushEvent(ElementEvent::Type::Melted, object.position, object.extent);
        return;
    }
    Collider collider = object.baseCollider;
    collider.halfExtents = collider.halfExtents * scale;
    collider.radius     *= scale;
    body->collider       = collider;
    body->recalculateMassProperties();
    body->updateWorldInertia();
    body->wakeUp(); // it rests on what is under it again
    object.appliedScale = scale;
    describeBody(object, *body);
}

void ElementWorld::stepObject(ObjectHandle handle, f32 dt) {
    ElementObject* found = m_objects.get(handle);
    if (found == nullptr) {
        return;
    }
    ElementObject& o        = *found;
    const SubstanceProps& p = props(o.substance);
    if (!o.has(kObjectActor)) {
        const RigidBody* body = m_world->getBody(o.body);
        if (body == nullptr) {
            release(handle); // its body was removed: nothing to be the state of
            return;
        }
        o.position = body->position;
    }
    if (o.has(kObjectConsumed)) {
        o.gSum = o.gtSum = o.heatIn = 0.0f;
        deactivate(o);
        return;
    }

    o.wind              = m_winds.empty() ? 0.0f : windAt(o.position).length();
    const f32 ambient   = p.melts ? std::min(m_config.ambientTemperature, 0.0f) : m_config.ambientTemperature;
    const bool fed      = o.gSum > 0.0f || o.heatIn != 0.0f; // something acted on it in this tick
    const f32 gAmbient  = std::max(m_config.ambientConductance, 0.0f) * (1.0f + std::max(m_config.windCoolingPerSpeed, 0.0f) * o.wind) * o.area;
    f32 gSum            = o.gSum + gAmbient;
    f32 gtSum           = o.gtSum + gAmbient * ambient;
    if (p.regulation > 0.0f) {
        const f32 g = p.regulation * o.heatCapacity;
        gSum       += g;
        gtSum      += g * p.restTemperature;
    }
    f32 oxygen = 1.0f;
    if (o.burning()) {
        oxygen      = 1.0f + m_config.windFeedGain * clamp01(o.wind / std::max(m_config.windFeedSpeed, 0.1f));
        const f32 g = std::max(m_config.flameSelfConductance, 0.0f) * o.flame * oxygen * o.area;
        gSum       += g;
        gtSum      += g * p.flameTemperature;
    }
    // A body of ice is its own ice: only its outer layer follows the exchange.
    const f32 capacity = o.heatCapacity + m_config.waterSpecificHeat * o.water + (p.melts ? 0.0f : m_config.iceSpecificHeat * o.ice);
    f32 evaporated     = 0.0f;
    applyHeat(o.temperature, o.water, o.ice, capacity, o.area, gSum, gtSum, o.heatIn, dt, false, evaporated);
    o.gSum = o.gtSum = o.heatIn = 0.0f;
    if (evaporated > 0.0f && (m_tick & 31u) == (handle.index & 31u)) {
        pushEvent(ElementEvent::Type::Steam, o.position, evaporated);
    }

    // Drying in the air: a rate of the game, faster when warm and in a draught.
    if (o.water > 0.0f && o.temperature > 0.0f) {
        const f32 warm = std::clamp(o.temperature - m_config.ambientTemperature, 0.0f, 85.0f);
        const f32 rate = std::max(m_config.ambientDrying, 0.0f) * o.area * (1.0f + std::max(m_config.dryingPerDegree, 0.0f) * warm) *
                         (1.0f + std::max(m_config.dryingPerWindSpeed, 0.0f) * o.wind);
        o.water = std::max(o.water - rate * dt, 0.0f);
    }
    if (p.melts && o.baseIce > 0.0f) {
        meltBody(o);
        if (o.has(kObjectConsumed)) {
            deactivate(o);
            return;
        }
    } else if (o.water > o.maxWater) {
        depositOnGround(o.position, o.water - o.maxWater, o.waterConductivity, std::clamp(o.temperature, 0.5f, 99.0f), o.heatBy);
        o.water = o.maxWater;
    }
    if (!(o.water > 0.0f)) {
        o.waterConductivity = 0.0f;
    }

    // Combustion: it catches when hot enough, lives on its own heat, and ends
    // when its fuel does or when something has cooled it below what a fire needs.
    if (o.burning()) {
        // The flame grows to an established fire, unless moving air tears it
        // off first; it dwindles with the last of the fuel.
        const f32 growth = 1.0f / std::max(m_config.flameGrowthSeconds, 0.1f);
        const f32 strip  = std::max(m_config.windStripPerSpeed, 0.0f) * o.wind * (1.0f - o.flame);
        o.flame = std::clamp(o.flame + (growth - strip) * dt, 0.0f, 0.3f + 0.7f * clamp01(o.fuel / 0.2f));
        o.fuel -= dt * p.flammability * oxygen * o.flame / std::max(p.burnSecondsPerMeter * o.size, 1.0f);
        const f32 sustain = m_config.ambientTemperature + (p.ignitionTemperature - m_config.ambientTemperature) * clamp01(m_config.sustainFraction);
        if (!(o.fuel > 0.0f)) {
            extinguish(o, true);
        } else if (o.temperature < sustain || o.flame < 0.4f * clamp01(m_config.flameYoung)) {
            extinguish(o, false); // cooled, doused or blown out: what fuel is left can catch again
        }
    } else if (p.flammability > 0.0f && o.fuel > 0.0f && o.temperature >= p.ignitionTemperature) {
        const RigidBody* body = o.has(kObjectActor) ? nullptr : m_world->getBody(o.body);
        const bool allowed    = body == nullptr || body->type != BodyType::Static || m_config.staticCombustion;
        if (allowed) {
            if (m_burning < m_config.maxBurning) {
                o.flags = static_cast<u16>(o.flags & ~kObjectStifled);
                ignite(o, o.heatBy);
            } else if (!o.has(kObjectStifled)) {
                o.flags = static_cast<u16>(o.flags | kObjectStifled); // counted once, until it cools or catches
                ++m_stats.ignitionsRefused;
            }
        }
    } else if (o.has(kObjectStifled)) {
        o.flags = static_cast<u16>(o.flags & ~kObjectStifled);
    }

    // Exposure, for those who asked: how far past each threshold, over time.
    if (o.has(kObjectReports)) {
        o.heatDose  += std::max(o.temperature - m_config.burnThreshold, 0.0f) * dt;
        o.coldDose  += std::max(m_config.chillThreshold - o.temperature, 0.0f) * dt;
        o.doseClock += dt;
    }

    // At rest: nothing acting on it, as warm as it would be anyway, dry. A
    // state that would not be recovered from the body alone (burnt, melted)
    // keeps its record; anything else is forgotten.
    const bool atRest = !fed && !o.burning() && o.water < m_config.restWater && (p.melts || o.ice < m_config.restWater) &&
                        std::fabs(o.temperature - restTemperature(o)) < m_config.restDelta;
    if (o.has(kObjectReports) && (o.doseClock >= std::max(m_config.exposureInterval, dt) || atRest)) {
        const auto report = [&](ExposureKind kind, f32& dose, const Attribution& by) {
            if (dose > 0.0f) {
                m_exposures.push_back(ThermalExposure{handle, kind, ++o.dosePulse, dose, o.doseClock, o.temperature, o.burning(), by});
            }
            dose = 0.0f;
        };
        report(ExposureKind::Heat, o.heatDose, o.burning() ? o.ignitedBy : o.heatBy);
        report(ExposureKind::Cold, o.coldDose, o.coldBy);
        o.doseClock = 0.0f;
    }
    if (atRest) {
        if (!p.melts) {
            o.ice = 0.0f;
        }
        o.water       = 0.0f;
        o.temperature = restTemperature(o);
        deactivate(o);
        const bool remembered = o.has(kObjectPinned) || o.has(kObjectCharred) || o.fuel < 1.0f || o.appliedScale != 1.0f ||
                                (p.melts && o.massFraction < 1.0f);
        if (!remembered) {
            release(handle);
        }
    }
}

// ---------------------------------------------------------------------------
// Puddles and ice on the ground
// ---------------------------------------------------------------------------
void ElementWorld::stepPatches(f32 dt) {
    QueryFilter movable{};
    movable.bodyTypes = kQueryDynamic | kQueryKinematic;
    for (usize i = 0; i < m_patches.size();) {
        const PatchHandle handle = m_patches.handleAt(i);
        SurfacePatch& patch      = m_patches.atDense(i);
        const f32 area           = std::max(patch.area(), 1.0e-3f);
        const f32 gGround        = std::max(m_config.groundConductance, 0.0f) * area;
        const f32 capacity       = m_config.groundCapacity * area + m_config.waterSpecificHeat * patch.water + m_config.iceSpecificHeat * patch.ice;
        f32 evaporated           = 0.0f;
        applyHeat(patch.temperature, patch.water, patch.ice, capacity, area, patch.gSum + gGround,
                  patch.gtSum + gGround * m_config.ambientTemperature, patch.heatIn, dt, true, evaporated);
        patch.gSum = patch.gtSum = patch.heatIn = 0.0f;
        if (patch.water > 0.0f && patch.temperature > 0.0f) {
            const f32 warm = std::clamp(patch.temperature - m_config.ambientTemperature, 0.0f, 85.0f);
            const f32 rate = (std::max(m_config.poolAmbientEvaporation, 0.0f) +
                              std::max(m_config.ambientDrying, 0.0f) * std::max(m_config.dryingPerDegree, 0.0f) * warm) * area;
            patch.water    = std::max(patch.water - rate * dt, 0.0f);
        }
        if (evaporated > 0.0f && (m_tick & 31u) == (handle.index & 31u)) {
            pushEvent(ElementEvent::Type::Steam, patch.center, evaporated);
        }
        if (patch.water + patch.ice < kDryPatch) {
            removePatch(handle); // dried up: the last one takes this place
            continue;
        }
        updateSlab(handle, patch); // may create or remove a body; the patch reference stays valid

        // What stands in its water gets wet. Looked at a few times a second.
        patch.pollTimer -= dt;
        if (patch.pollTimer <= 0.0f && patch.water / area > 0.2f) {
            patch.pollTimer        = std::max(m_config.patchPollInterval, dt);
            const Vec3 center      = patch.center;
            const f32 radius       = patch.radius;
            const f32 conductivity = patch.conductivity;
            const f32 share        = clamp01(m_config.wettingFraction);
            f32 available          = 0.1f * patch.water;
            f32 given              = 0.0f;
            m_sourceHits.clear();
            ++m_stats.spatialQueries;
            m_world->overlapSphere(center + patch.normal * 0.1f, radius, m_queryScratch, movable);
            for (const BodyHandle body : m_queryScratch) {
                const RigidBody* rigid = m_world->getBody(body);
                if (rigid == nullptr) {
                    continue;
                }
                const AABB bounds = boundsOf(*rigid);
                if (bounds.min.y > center.y + kPatchContact || std::hypot(rigid->position.x - center.x, rigid->position.z - center.z) > radius) {
                    continue;
                }
                ObjectHandle object{};
                if (touch(body, &object) != nullptr) {
                    m_sourceHits.push_back({object.bits(), 0.0f});
                }
            }
            for (const ObjectHandle actor : m_actors) {
                if (const ElementObject* object = m_objects.get(actor)) {
                    const Vec3 feet = object->position - object->actorAxis * (object->actorHalfHeight + object->baseCollider.radius);
                    if (std::fabs(feet.y - center.y) <= 0.25f && std::hypot(feet.x - center.x, feet.z - center.z) <= radius) {
                        m_sourceHits.push_back({actor.bits(), 0.0f});
                    }
                }
            }
            u64 previous = 0;
            std::sort(m_sourceHits.begin(), m_sourceHits.end(), [](const SourceHit& a, const SourceHit& b) noexcept { return a.object < b.object; });
            for (const SourceHit& hit : m_sourceHits) {
                if (hit.object == previous) {
                    continue;
                }
                previous                  = hit.object;
                const ObjectHandle object = ObjectHandle::fromBits(hit.object);
                ElementObject* wet        = m_objects.get(object);
                if (wet == nullptr || wet->has(kObjectConsumed)) {
                    continue;
                }
                const f32 want  = std::max(share * wet->maxWater - wet->water, 0.0f);
                const f32 taken = wetObject(*wet, std::min(want, available - given), conductivity);
                if (taken > 0.0f) {
                    given += taken;
                    activate(object, *wet);
                }
            }
            if (SurfacePatch* again = m_patches.get(handle)) {
                again->water = std::max(again->water - given, 0.0f);
            }
        }
        ++i;
    }
}

// ---------------------------------------------------------------------------
// Electricity
// ---------------------------------------------------------------------------
bool ElementWorld::addPulseNode(const PulseNode& node) {
    const usize limit = std::min<usize>(std::max<u32>(m_config.pulseMaxNodes, 1u), kMaxPulseNodes);
    for (const PulseNode& existing : m_pulseNodes) {
        const bool same = !node.patch.isNull() ? existing.patch == node.patch
                        : !node.object.isNull() ? existing.object == node.object
                                                : (existing.object.isNull() && existing.patch.isNull() && existing.body == node.body);
        if (same) {
            return false; // a pulse reaches each thing once, by the strongest way there
        }
    }
    if (m_pulseNodes.size() >= limit) {
        return false;
    }
    m_pulseNodes.push_back(node); // capacity reserved in the constructor
    return true;
}

f32 ElementWorld::nodeConductivity(const PulseNode& node) const noexcept {
    if (const SurfacePatch* patch = m_patches.get(node.patch)) {
        return patchConductivity(*patch, m_config.iceConductivityFactor);
    }
    if (const ElementObject* object = m_objects.get(node.object)) {
        return conductivityOf(*object);
    }
    if (const RigidBody* body = m_world->getBody(node.body)) {
        return clamp01(props(body->material.substance).electricalConductivity);
    }
    return 0.0f;
}

// One pulse, from what it struck outwards. Charge goes from a thing to what
// touches it, losing a share at each step and passing no more than the worse
// conductor of the two lets through. The strongest branch is always extended
// first, so each thing is reached by its best path, once; the path ends where
// the charge is too weak, after pulseMaxHops, or after pulseMaxNodes things.
void ElementWorld::resolvePulse(const DischargeDesc& desc, u32 serial) {
    m_pulseNodes.clear();
    PulseNode first{};
    first.level = desc.charge;
    first.point = desc.point;
    first.from  = desc.point;
    if (const ElementObject* struck = m_objects.get(desc.object)) {
        first.object = desc.object;
        first.body   = struck->has(kObjectActor) ? BodyHandle{} : struck->body;
        first.point  = struck->position;
    } else if (const BodyLink* found = findLink(desc.body)) {
        first.object = found->object;
        first.patch  = found->patch;
        first.body   = found->patch.isNull() ? desc.body : BodyHandle{};
    } else {
        // Nobody's body, or none. If it is ground (too large to be a thing of
        // its own) or nothing at all, what was struck is the water on the
        // ground there, if there is any; otherwise the body itself.
        const RigidBody* rigid = m_world->getBody(desc.body);
        const bool ground      = rigid == nullptr || colliderExtent(rigid->collider) > m_config.maxLumpedExtent;
        if (ground) {
            first.patch = patchAt(desc.point);
        }
        if (first.patch.isNull()) {
            if (rigid == nullptr) {
                return; // it struck nothing that holds charge: gone
            }
            first.body = desc.body;
        }
    }
    if (!first.patch.isNull()) {
        first.object = {};
        first.body   = {};
    }
    m_pulseNodes.push_back(first);

    const f32 retention = clamp01(m_config.pulseHopRetention);
    const f32 gap       = std::max(m_config.contactGap, 0.0f);
    for (;;) {
        // The strongest branch not yet followed (the first of equals).
        usize best = m_pulseNodes.size();
        for (usize i = 0; i < m_pulseNodes.size(); ++i) {
            if (!m_pulseNodes[i].expanded && (best == m_pulseNodes.size() || m_pulseNodes[i].level > m_pulseNodes[best].level)) {
                best = i;
            }
        }
        if (best == m_pulseNodes.size()) {
            break;
        }
        m_pulseNodes[best].expanded = true;
        const PulseNode node        = m_pulseNodes[best];
        const f32 through           = node.level * retention * nodeConductivity(node);
        if (node.hop >= m_config.pulseMaxHops || through < m_config.pulseMinimum) {
            continue;
        }
        const auto offer = [&](PulseNode next) {
            const f32 level = node.level * retention * std::min(nodeConductivity(node), nodeConductivity(next));
            if (level >= m_config.pulseMinimum) {
                next.level = level;
                next.hop   = node.hop + 1u;
                next.from  = node.point;
                addPulseNode(next);
            }
        };
        const auto offerBody = [&](BodyHandle body) {
            const BodyLink* found = findLink(body);
            const RigidBody* rigid = m_world->getBody(body);
            if (rigid == nullptr) {
                return;
            }
            PulseNode next{};
            next.point = rigid->position;
            if (found != nullptr) {
                next.object = found->object;
                next.patch  = found->patch;
                next.body   = found->patch.isNull() ? body : BodyHandle{};
                if (const SurfacePatch* patch = m_patches.get(found->patch)) {
                    next.point = patch->center;
                }
            } else if (rigid->type == BodyType::Kinematic) {
                return; // an unbound platform or proxy is nobody's
            } else {
                next.body = body;
            }
            offer(next);
        };
        const auto offerActorsIn = [&](const SurfacePatch& patch) {
            for (const ObjectHandle actor : m_actors) {
                const ElementObject* object = m_objects.get(actor);
                if (object == nullptr) {
                    continue;
                }
                const Vec3 feet = object->position - object->actorAxis * (object->actorHalfHeight + object->baseCollider.radius);
                if (std::fabs(feet.y - patch.center.y) <= 0.25f && std::hypot(feet.x - patch.center.x, feet.z - patch.center.z) <= patch.radius) {
                    PulseNode next{};
                    next.object = actor;
                    next.point  = object->position;
                    offer(next);
                }
            }
        };

        if (const SurfacePatch* patch = m_patches.get(node.patch)) {
            // A puddle passes charge to what stands in it.
            const SurfacePatch water = *patch;
            ++m_stats.spatialQueries;
            m_world->overlapSphere(water.center + water.normal * 0.05f, water.radius, m_queryScratch);
            for (const BodyHandle body : m_queryScratch) {
                const RigidBody* rigid = m_world->getBody(body);
                if (rigid == nullptr || body == water.slab || boundsOf(*rigid).min.y > water.center.y + kPatchContact) {
                    continue;
                }
                offerBody(body);
            }
            offerActorsIn(water);
            continue;
        }
        const ElementObject* object = m_objects.get(node.object);
        if (object != nullptr && object->has(kObjectActor)) {
            // A character: what touches the capsule, and the puddle under the feet.
            const Vec3 half = object->actorAxis * object->actorHalfHeight;
            const Capsule capsule{object->position - half, object->position + half, object->baseCollider.radius + gap};
            const Vec3 feet = object->position - object->actorAxis * (object->actorHalfHeight + object->baseCollider.radius);
            ++m_stats.spatialQueries;
            m_world->overlapCapsule(capsule, m_queryScratch);
            for (const BodyHandle body : m_queryScratch) {
                const BodyLink* found = findLink(body);
                if (found == nullptr || found->object != node.object) {
                    offerBody(body);
                }
            }
            for (usize i = 0; i < m_patches.size(); ++i) {
                const SurfacePatch& water = m_patches.atDense(i);
                if (std::fabs(feet.y - water.center.y) <= 0.25f && std::hypot(feet.x - water.center.x, feet.z - water.center.z) <= water.radius) {
                    PulseNode next{};
                    next.patch = m_patches.handleAt(i);
                    next.point = water.center;
                    offer(next);
                }
            }
            continue;
        }
        // A body: what it touches, the characters against it, the puddles it stands in.
        const RigidBody* rigid = m_world->getBody(node.body);
        if (rigid == nullptr) {
            continue;
        }
        // A thing made of several bodies conducts as one (v0.6.7C-R1: a
        // standing stone is a plinth, a slab and a pointed top; struck on the
        // slab, it is the plinth that stands in the puddle): what each of its
        // bodies touches is reached, not only the body that was struck.
        const auto spread = [&](const RigidBody& part, BodyHandle self) {
            const AABB bounds = boundsOf(part);
            ++m_stats.spatialQueries;
            m_world->overlapAabb(bounds.expanded(gap), m_queryScratch);
            for (const BodyHandle body : m_queryScratch) {
                if (body == self) {
                    continue;
                }
                const BodyLink* found = findLink(body);
                if (found != nullptr && !node.object.isNull() && found->object == node.object) {
                    continue; // another body of the same thing
                }
                const RigidBody* other = m_world->getBody(body);
                if (other != nullptr && aabbGap(bounds, boundsOf(*other)) <= gap) {
                    offerBody(body);
                }
            }
            for (const ObjectHandle actor : m_actors) {
                const ElementObject* character = m_objects.get(actor);
                if (character == nullptr) {
                    continue;
                }
                const Vec3 half = character->actorAxis * character->actorHalfHeight;
                if (SpatialQuery::closestSegmentBody(part, character->position - half, character->position + half).distance -
                        character->baseCollider.radius <= gap) {
                    PulseNode next{};
                    next.object = actor;
                    next.point  = character->position;
                    offer(next);
                }
            }
            for (usize i = 0; i < m_patches.size(); ++i) {
                const SurfacePatch& water = m_patches.atDense(i);
                const f32 nearestX        = std::clamp(water.center.x, bounds.min.x, bounds.max.x);
                const f32 nearestZ        = std::clamp(water.center.z, bounds.min.z, bounds.max.z);
                if (bounds.min.y <= water.center.y + kPatchContact && bounds.max.y >= water.center.y &&
                    std::hypot(nearestX - water.center.x, nearestZ - water.center.z) <= water.radius) {
                    PulseNode next{};
                    next.patch = m_patches.handleAt(i);
                    next.point = water.center;
                    offer(next);
                }
            }
        };
        spread(*rigid, node.body);
        if (!node.object.isNull()) {
            const BodyHandle struck = node.body;
            const ObjectHandle whole = node.object;
            for (usize i = 0; i < m_links.size(); ++i) {
                const BodyLink link = m_links[i];
                const BodyHandle other = BodyHandle::fromBits(link.body);
                if (link.object != whole || !link.patch.isNull() || other == struck) {
                    continue;
                }
                if (const RigidBody* part = m_world->getBody(other)) {
                    spread(*part, other);
                }
            }
        }
    }

    // What it reached. The strike leaves heat in what it struck.
    ++m_stats.pulses;
    m_stats.pulseNodes += static_cast<u32>(m_pulseNodes.size());
    for (const PulseNode& node : m_pulseNodes) {
        m_hits.push_back(ElectricHit{serial, node.hop, node.object, node.body, node.patch, node.level, node.point, node.from, desc.by});
        pushEvent(ElementEvent::Type::Arc, node.from, node.level, node.point);
        if (node.hop != 0u) {
            continue;
        }
        const f32 heat = std::max(m_config.strikeHeat, 0.0f) * node.level;
        if (SurfacePatch* patch = m_patches.get(node.patch)) {
            patch->heatIn += heat;
            continue;
        }
        ObjectHandle handle   = node.object;
        ElementObject* object = m_objects.get(handle);
        if (object == nullptr) {
            object = touch(node.body, &handle);
        }
        if (object != nullptr && !object->has(kObjectConsumed)) {
            object->heatIn += heat;
            if (hasAttribution(desc.by)) {
                object->heatBy = desc.by;
            }
            activate(handle, *object);
        }
    }
}

void ElementWorld::stepPulses() {
    for (usize i = 0; i < m_pulseQueue.size(); ++i) {
        const DischargeDesc desc = m_pulseQueue[i];
        resolvePulse(desc, m_nextPulse++);
    }
    m_pulseQueue.clear();
}

// ---------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------
void ElementWorld::update(f32 dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    const auto started = std::chrono::steady_clock::now();
    ++m_tick;
    m_exposures.clear(); // the results are those of this update
    m_hits.clear();
    m_stats.spatialQueries = 0;
    m_stats.neighbourLinks = 0;
    m_stats.pulses         = 0;
    m_stats.pulseNodes     = 0;
    m_stats.windPushed     = 0;

    stepSources(dt);
    stepWinds(dt);
    stepPulses();
    // Flames and contact, from every state as the previous update left it;
    // an object reached for the first time here is stepped below, in this tick.
    const usize emitters = m_active.size();
    for (usize i = 0; i < emitters && i < m_active.size(); ++i) {
        stepNeighbours(m_active[i], dt);
    }
    for (usize i = 0; i < m_active.size();) {
        const ObjectHandle handle = m_active[i];
        stepObject(handle, dt);
        if (i < m_active.size() && m_active[i] == handle) {
            ++i; // otherwise it came to rest and the last one took its place
        }
    }
    stepPatches(dt);

    m_stats.objects       = static_cast<u32>(m_objects.size());
    m_stats.activeObjects = static_cast<u32>(m_active.size());
    m_stats.burning       = m_burning;
    m_stats.patches       = static_cast<u32>(m_patches.size());
    m_stats.heatSources   = static_cast<u32>(m_sources.size());
    m_stats.winds         = static_cast<u32>(m_winds.size());
    m_stats.exposures     = static_cast<u32>(m_exposures.size());
    u32 frozen = 0;
    for (const SurfacePatch& patch : m_patches.dense()) {
        frozen += patch.frozen() ? 1u : 0u;
    }
    m_stats.frozenPatches = frozen;
    m_stats.updateMicros  = std::chrono::duration<f32, std::micro>(std::chrono::steady_clock::now() - started).count();
}

// ---------------------------------------------------------------------------
// Life cycle
// ---------------------------------------------------------------------------
void ElementWorld::reset() {
    m_sources.clear();
    m_winds.clear();
    m_pulseQueue.clear();
    m_exposures.clear();
    m_hits.clear();
    m_events.clear();
    for (ActorWind& entry : m_actorWind) {
        entry.force = Vec3::zero();
    }
    for (usize i = 0; i < m_patches.size();) {
        removePatch(m_patches.handleAt(i)); // the last one takes this place
    }
    for (usize i = 0; i < m_objects.size();) {
        const ObjectHandle handle = m_objects.handleAt(i);
        ElementObject& object     = m_objects.atDense(i);
        if (!object.has(kObjectPinned)) {
            release(handle); // puts its body back; the last one takes this place
            continue;
        }
        deactivate(object);
        restoreBody(object);
        object.flags          = static_cast<u16>(object.flags & (kObjectPinned | kObjectActor | kObjectReports | kObjectSubstanceSet));
        object.water          = 0.0f;
        object.waterConductivity = 0.0f;
        object.ice            = object.baseIce;
        object.fuel           = 1.0f;
        object.flame          = 0.0f;
        object.wind           = 0.0f;
        object.massFraction   = 1.0f;
        object.heatBy         = {};
        object.coldBy         = {};
        object.ignitedBy      = {};
        object.heatDose       = 0.0f;
        object.coldDose       = 0.0f;
        object.doseClock      = 0.0f;
        object.gSum = object.gtSum = object.heatIn = 0.0f;
        object.neighbourCount = 0;
        object.neighbourTimer = 0.0f;
        if (const RigidBody* body = m_world->getBody(object.body)) {
            describeBody(object, *body);
        }
        object.temperature = restTemperature(object);
        ++i;
    }
    m_burning = 0;
    for (usize i = 0; i < m_fixtures.size(); ++i) {
        const FixtureDesc fixture = m_fixtures[i];
        placeFixture(fixture);
    }
    m_stats         = {};
    m_stats.objects = static_cast<u32>(m_objects.size());
    m_stats.patches = static_cast<u32>(m_patches.size());
}

void ElementWorld::clear() {
    for (usize i = 0; i < m_patches.size();) {
        removePatch(m_patches.handleAt(i));
    }
    for (ElementObject& object : m_objects.dense()) {
        restoreBody(object); // nothing happens for a body that is gone
    }
    m_objects.clear();
    m_patches.clear();
    m_sources.clear();
    m_winds.clear();
    m_links.clear();
    m_active.clear();
    m_actors.clear();
    m_actorWind.clear();
    m_fixtures.clear();
    m_pulseQueue.clear();
    m_pulseNodes.clear();
    m_exposures.clear();
    m_hits.clear();
    m_events.clear();
    m_burning = 0;
    m_stats   = {};
}

} // namespace agi::elements
