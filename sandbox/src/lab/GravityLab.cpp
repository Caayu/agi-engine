#include "GravityLab.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace agi::sandbox {

namespace {

using math::Quat;
using math::Vec3;
using math::Vec4;

constexpr f32 kZoneX[GravityLab::kZones] = {3.0f, 14.0f, 25.0f, 36.0f, 47.0f};
constexpr f32 kZoneRadius                = 5.0f;
constexpr f32 kZoneHeight                = 3.0f; // of the middle of the sphere over the floor
constexpr f32 kStrengths[]               = {1.0f, 0.3f, 2.5f, 0.0f};
// The zones are cast by nobody of the game: numbers no combatant is issued.
constexpr arcana::CasterId kZoneCaster = 0x47520000u;

// What the hall, the ring and the zones are drawn with. The village is lit
// by one sun and by the sky: a face turned away from the sun gets a third of
// the light, and a face turned down a tenth. So the colours of the faces a
// visitor looks at from inside and that the sun never reaches (the ceiling,
// the west and south walls) are stronger than a colour is, by about what the
// light is weaker: every surface of the hall reads as itself.
constexpr Vec4 kStone{0.56f, 0.56f, 0.60f, 1.0f};
constexpr Vec4 kFloor{0.50f, 0.50f, 0.53f, 1.0f};
constexpr Vec4 kCeiling{1.45f, 1.90f, 2.55f, 1.0f}; // blue: the sky side
constexpr Vec4 kNorth{0.70f, 0.42f, 0.38f, 1.0f};   // red
constexpr Vec4 kSouth{0.72f, 1.20f, 0.76f, 1.0f};   // green
constexpr Vec4 kEast{0.76f, 0.66f, 0.38f, 1.0f};    // ochre
constexpr Vec4 kWest{1.05f, 0.78f, 1.25f, 1.0f};    // violet
constexpr Vec4 kWood{0.66f, 0.48f, 0.28f, 1.0f};
constexpr Vec4 kFlesh{0.82f, 0.56f, 0.50f, 1.0f};
constexpr Vec4 kFixture{0.36f, 0.38f, 0.42f, 1.0f};

[[nodiscard]] f32 worldGravity(const CharacterController& visitor) noexcept {
    const f32 g = visitor.world().config().gravity.length();
    return g > 0.1f ? g : 9.81f; // a world without gravity still lets the visitor have one
}

} // namespace

std::string_view GravityLab::stationName(Station station) noexcept {
    switch (station) {
        case Station::Hall:       return "salão: chão, paredes e teto";
        case Station::Ring:       return "anel: do chão ao teto andando";
        case Station::Weightless: return "zona sem gravidade";
        case Station::Light:      return "zona de gravidade reduzida (0,25 g)";
        case Station::Heavy:      return "zona de gravidade elevada (2,5 g)";
        case Station::Sideways:   return "zona de gravidade lateral";
        case Station::Inverted:   return "zona de gravidade invertida";
        case Station::Count:      break;
    }
    return "?";
}

std::string_view GravityLab::modeName(Mode mode) noexcept {
    switch (mode) {
        case Mode::World:    return "do mundo";
        case Mode::Chosen:   return "própria";
        case Mode::Surface:  return "própria, seguindo o chão";
        case Mode::Sequence: return "própria, em sequência";
    }
    return "?";
}

std::string GravityLab::directionName(const Vec3& down) {
    const Vec3 d = down.normalized();
    struct Named {
        Vec3             axis;
        std::string_view name;
    };
    const Named named[] = {{{0, -1, 0}, "chão (-Y)"},   {{0, 1, 0}, "teto (+Y)"},    {{1, 0, 0}, "parede +X"},
                           {{-1, 0, 0}, "parede -X"},   {{0, 0, 1}, "parede +Z"},    {{0, 0, -1}, "parede -Z"}};
    for (const Named& n : named) {
        if (Vec3::dot(d, n.axis) > 0.9962f) { // within 5 degrees
            return std::string{n.name};
        }
    }
    return std::format("oblíqua ({:+.2f}, {:+.2f}, {:+.2f})", d.x, d.y, d.z);
}

Vec3 GravityLab::stand(Station station) const noexcept {
    switch (station) {
        case Station::Hall: return m_origin + Vec3{kHallX, 0.02f, kRowZ - 5.0f};
        case Station::Ring: return m_origin + Vec3{kRingX, 0.02f, kRowZ};
        default: break;
    }
    const usize zoneIndex = std::min(static_cast<usize>(station) - 2u, kZones - 1u);
    return m_origin + Vec3{kZoneX[zoneIndex], 0.02f, kRowZ - 6.5f}; // south of the sphere, outside it
}

f32 GravityLab::standYawDeg(Station station) noexcept {
    return station == Station::Ring ? 90.0f : 0.0f; // the ring is walked towards +x; everything else is ahead (+z)
}

GravityLab::Zone GravityLab::zone(Station station) const noexcept {
    const usize index = std::min(static_cast<usize>(station) >= 2u ? static_cast<usize>(station) - 2u : 0u, kZones - 1u);
    Zone z{};
    z.center = m_origin + Vec3{kZoneX[index], kZoneHeight, kRowZ};
    z.radius = kZoneRadius;
    switch (static_cast<Station>(index + 2u)) {
        case Station::Weightless: z.scale = 0.0f; break;
        case Station::Light:      z.scale = 0.25f; break;
        case Station::Heavy:      z.scale = 2.5f; break;
        case Station::Sideways:   z.direction = {1.0f, 0.0f, 0.0f}; break;
        case Station::Inverted:   z.scale = -1.0f; break;
        default: break;
    }
    return z;
}

arcana::ManifestationHandle GravityLab::zoneField(Station station) const noexcept {
    const usize index = static_cast<usize>(station);
    return index >= 2u && index - 2u < kZones ? m_fields[index - 2u] : arcana::ManifestationHandle{};
}

bool GravityLab::contains(const Vec3& point) const noexcept {
    const Vec3 p = point - m_origin;
    return m_built && p.x > -50.0f && p.x < 56.0f && p.z > -12.0f && p.z < 24.0f && p.y > -3.0f && p.y < 30.0f;
}

bool GravityLab::isDummy(BodyHandle body) const noexcept {
    return !body.isNull() && std::find(m_dummies.begin(), m_dummies.end(), body) != m_dummies.end();
}

Vec4 GravityLab::tint(BodyHandle body) const noexcept {
    const auto it = std::find(m_bodies.begin(), m_bodies.end(), body);
    return it == m_bodies.end() ? kStone : m_colours[static_cast<usize>(it - m_bodies.begin())];
}

BodyHandle GravityLab::add(PhysicsWorld& world, BodyType type, const Collider& collider, const PhysicsMaterial& material,
                           const Vec3& localPosition, const Vec4& colour, const Quat& rotation) {
    const BodyHandle handle = world.createBody(type, collider, material, m_origin + localPosition, rotation);
    m_bodies.push_back(handle);
    m_colours.push_back(colour);
    if (type != BodyType::Static) {
        m_movable.push_back({handle, m_origin + localPosition, rotation});
    }
    return handle;
}

// A room closed on every side: whoever has a gravity of its own in here
// cannot fall out of the bench by a door. One arrives and leaves by the
// laboratory. Inside it is 14 x 7 x 14 m; the floor is the platform's.
void GravityLab::buildHall(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    const f32 cx = kHallX;
    const f32 cz = kRowZ;
    const Vec3 h = kHallHalf;
    const f32 t  = 0.2f; // half the thickness of a wall

    const BodyHandle ceiling = add(world, BodyType::Static, Collider::makeBox({h.x + 2.0f * t, t, h.z + 2.0f * t}), stone, {cx, 2.0f * h.y + t, cz}, kCeiling);
    add(world, BodyType::Static, Collider::makeBox({t, h.y, h.z + 2.0f * t}), stone, {cx - h.x - t, h.y, cz}, kWest);
    add(world, BodyType::Static, Collider::makeBox({t, h.y, h.z + 2.0f * t}), stone, {cx + h.x + t, h.y, cz}, kEast);
    const BodyHandle north = add(world, BodyType::Static, Collider::makeBox({h.x, h.y, t}), stone, {cx, h.y, cz + h.z + t}, kNorth);
    add(world, BodyType::Static, Collider::makeBox({h.x, h.y, t}), stone, {cx, h.y, cz - h.z - t}, kSouth);

    // A ramp of 25 degrees on the floor, rising to the east.
    add(world, BodyType::Static, Collider::makeBox({1.5f, 0.15f, 1.5f}), stone, {cx - 4.0f, 0.75f, cz + 4.5f}, kFixture,
        Quat::fromAxisAngle(Vec3::unitZ(), math::radians(25.0f)));
    // A slope of 45 degrees from the floor to the west wall: 2 m out, 2 m up, 6 m long.
    add(world, BodyType::Static, Collider::makeBox({1.6f, 0.15f, 3.0f}), stone, {cx - h.x + 1.0f - 0.106f, 1.0f - 0.106f, cz - 2.0f}, kFixture,
        Quat::fromAxisAngle(Vec3::unitZ(), math::radians(-45.0f)));
    // A pillar from the floor to the ceiling: four corners to go round on any wall.
    add(world, BodyType::Static, Collider::makeBox({0.5f, h.y, 0.5f}), stone, {cx + 3.5f, h.y, cz + 3.5f}, kFixture);
    // A step of 24 cm on the east wall, for whoever stands on that wall.
    add(world, BodyType::Static, Collider::makeBox({0.12f, 1.2f, 1.5f}), stone, {cx + h.x - 0.12f, h.y, cz - 3.0f}, kFixture);

    // Three dummies of flesh, as tall as a person's shoulder: one free on the
    // floor, one fixed to the north wall and one to the ceiling, each standing
    // on its surface as a visitor would.
    const PhysicsMaterial flesh = PhysicsMaterial::flesh();
    // (The one on the floor is off the line from the arrival to the north wall:
    // whoever falls to that wall from there does not fall through it.)
    m_dummies[0] = add(world, BodyType::Dynamic, Collider::makeBox({0.25f, 0.85f, 0.2f}), flesh, {cx + 2.0f, 0.86f, cz + 0.5f}, kFlesh);
    m_dummies[1] = add(world, BodyType::Dynamic, Collider::makeBox({0.25f, 0.2f, 0.85f}), flesh, {cx, h.y, cz + h.z - 0.86f}, kFlesh);
    m_dummies[2] = add(world, BodyType::Dynamic, Collider::makeBox({0.25f, 0.85f, 0.2f}), flesh, {cx - 2.0f, 2.0f * h.y - 0.86f, cz - 2.0f}, kFlesh);
    world.createFixedJoint(north, m_dummies[1]);
    world.createFixedJoint(ceiling, m_dummies[2]);

    // What the world's gravity keeps on the floor while the visitor is elsewhere.
    m_loose[0].push_back(add(world, BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {cx + 3.0f, 0.31f, cz - 3.0f}, kWood));
    m_loose[0].push_back(add(world, BodyType::Dynamic, Collider::makeSphere(0.22f), PhysicsMaterial::wood(), {cx + 4.2f, 0.23f, cz - 2.0f}, kWood));
}

// Eleven slabs and the platform make a tunnel of twelve faces round an axis
// along z. Each face is 30 degrees from the next: walkable from the one
// before it for whoever has the one before it as its ground.
void GravityLab::buildRing(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    const f32 a         = kRingApothem;
    const f32 halfWidth = a * std::tan(math::kPi / static_cast<f32>(kRingFaces)) + 0.08f;
    for (u32 i = 1; i < kRingFaces; ++i) {
        const f32 angle = math::kTwoPi * static_cast<f32>(i) / static_cast<f32>(kRingFaces);
        const Vec3 out{std::sin(angle), -std::cos(angle), 0.0f};
        // Lighter the more a face looks down (its inner side is what is walked on).
        const f32 lift    = 1.0f + 1.6f * std::max(std::cos(angle) * -1.0f, 0.0f) + 0.5f * std::max(std::sin(angle), 0.0f);
        const Vec4 base   = i % 2u == 0u ? kStone : kFloor;
        const Vec4 colour = i == kRingFaces / 2u ? kCeiling : Vec4{base.x * lift, base.y * lift, base.z * lift, 1.0f};
        add(world, BodyType::Static, Collider::makeBox({halfWidth, 0.15f, 2.5f}), stone, Vec3{kRingX, a, kRowZ} + out * (a + 0.15f), colour,
            Quat::fromAxisAngle(Vec3::unitZ(), angle));
    }
}

// What each zone has to show what its gravity does. The gravity itself is a
// field, cast while a visitor is here (tick).
void GravityLab::buildZones(PhysicsWorld& world) {
    const PhysicsMaterial stone = PhysicsMaterial::stone();
    const PhysicsMaterial wood  = PhysicsMaterial::wood();
    const auto crate = [&](Station station, const Vec3& p) {
        m_loose[static_cast<usize>(station)].push_back(add(world, BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), wood, p, kWood));
    };
    const f32 z = kRowZ;
    // Weightless: two crates to push.
    crate(Station::Weightless, {kZoneX[0] - 1.2f, 0.31f, z + 0.6f});
    crate(Station::Weightless, {kZoneX[0] + 1.2f, 0.31f, z - 0.4f});
    // Light: a block 3 m high, which a jump reaches here and nowhere else.
    add(world, BodyType::Static, Collider::makeBox({1.2f, 1.5f, 1.2f}), stone, {kZoneX[1] + 2.0f, 1.5f, z}, kFixture);
    crate(Station::Light, {kZoneX[1] - 1.5f, 0.31f, z});
    // Heavy: a step of 40 cm, which a jump barely clears here.
    add(world, BodyType::Static, Collider::makeBox({1.2f, 0.2f, 1.2f}), stone, {kZoneX[2] + 2.0f, 0.2f, z}, kFixture);
    crate(Station::Heavy, {kZoneX[2] - 1.5f, 0.31f, z});
    // Sideways: a wall to the east, which is the ground of the zone.
    add(world, BodyType::Static, Collider::makeBox({0.25f, 3.0f, 3.5f}), stone, {kZoneX[3] + 3.75f, 3.0f, z}, kEast);
    crate(Station::Sideways, {kZoneX[3] - 1.0f, 0.31f, z - 1.2f});
    crate(Station::Sideways, {kZoneX[3] - 1.0f, 0.31f, z + 1.2f});
    // Inverted: a slab 5.5 m up, on four posts, whose underside is the ground of the zone.
    add(world, BodyType::Static, Collider::makeBox({3.2f, 0.2f, 3.2f}), stone, {kZoneX[4], 5.7f, z}, kCeiling);
    for (const f32 sx : {-1.0f, 1.0f}) {
        for (const f32 sz : {-1.0f, 1.0f}) {
            add(world, BodyType::Static, Collider::makeBox({0.15f, 2.75f, 0.15f}), stone, {kZoneX[4] + 3.0f * sx, 2.75f, z + 3.0f * sz}, kFixture);
        }
    }
    crate(Station::Inverted, {kZoneX[4] - 1.0f, 0.31f, z});
    crate(Station::Inverted, {kZoneX[4] + 1.0f, 0.31f, z + 0.8f});
}

void GravityLab::build(PhysicsWorld& world, const Vec3& origin) {
    if (m_built) {
        destroy(world);
    }
    m_origin = origin;
    m_mode   = Mode::World; // a new world has a new visitor: nobody's gravity is anybody's yet
    m_scale  = 1.0f;
    m_down   = {0.0f, -1.0f, 0.0f};
    add(world, BodyType::Static, Collider::makeBox({51.0f, 0.25f, 16.0f}), PhysicsMaterial::stone(), {3.0f, -0.25f, kRowZ}, kFloor); // the platform
    buildHall(world);
    buildRing(world);
    buildZones(world);
    m_built = true;
}

void GravityLab::endZones(arcana::ArcanaWorld* arcana) {
    if (arcana != nullptr) {
        for (arcana::ManifestationHandle& field : m_fields) {
            arcana->end(field, arcana::EndReason::Released);
        }
    }
    m_fields.fill({});
    m_zonesActive = false;
}

void GravityLab::destroy(PhysicsWorld& world, arcana::ArcanaWorld* arcana) {
    endZones(arcana);
    for (const BodyHandle body : m_bodies) {
        world.removeBody(body); // its joints go with it
    }
    m_bodies.clear();
    m_colours.clear();
    m_movable.clear();
    m_dummies.fill({});
    for (std::vector<BodyHandle>& list : m_loose) {
        list.clear();
    }
    m_built = false;
}

void GravityLab::reset(PhysicsWorld& world) {
    for (const Placed& placed : m_movable) {
        if (RigidBody* body = world.getBodyMut(placed.body)) {
            body->linearVelocity  = Vec3::zero();
            body->angularVelocity = Vec3::zero();
            world.teleportBody(placed.body, placed.position, placed.rotation);
            world.wakeBody(placed.body);
        }
    }
}

// ---------------------------------------------------------------------------
// The visitor's own gravity
// ---------------------------------------------------------------------------
void GravityLab::apply(CharacterController& visitor) const {
    visitor.setPersonalGravity(m_down * (worldGravity(visitor) * m_scale));
}

bool GravityLab::aimAtSurface(const PhysicsWorld& world, CharacterController& visitor, const Vec3& eye, const Vec3& direction) {
    const RaycastHit hit = world.raycast(eye, direction.normalized(), 60.0f, visitor.queryFilter());
    if (!hit.hit || !(hit.normal.lengthSquared() > 0.5f)) {
        return false;
    }
    choose(visitor, hit.normal * -1.0f);
    return true;
}

void GravityLab::choose(CharacterController& visitor, const Vec3& down) {
    const Vec3 unit = down.normalized();
    if (!(unit.lengthSquared() > 0.5f) || !std::isfinite(unit.x + unit.y + unit.z)) {
        return;
    }
    m_down = unit;
    m_mode = Mode::Chosen;
    apply(visitor);
}

void GravityLab::release(CharacterController& visitor) {
    visitor.clearPersonalGravity();
    m_mode  = Mode::World;
    m_scale = 1.0f;
    m_down  = {0.0f, -1.0f, 0.0f};
}

void GravityLab::setStrength(CharacterController& visitor, f32 scale) {
    if (!std::isfinite(scale) || scale < 0.0f) {
        return;
    }
    if (m_mode == Mode::World) {
        // Its own from now on, along the gravity it has (or under its feet, with none).
        const Vec3 g = visitor.gravity();
        m_down       = g.lengthSquared() > 1.0e-4f ? g.normalized() : visitor.up() * -1.0f;
        m_mode       = Mode::Chosen;
    }
    m_scale = scale;
    apply(visitor);
}

void GravityLab::nextStrength(CharacterController& visitor) {
    usize next = 0;
    for (usize i = 0; i < std::size(kStrengths); ++i) {
        if (std::fabs(kStrengths[i] - m_scale) < 1.0e-3f) {
            next = (i + 1u) % std::size(kStrengths);
        }
    }
    setStrength(visitor, kStrengths[next]);
}

void GravityLab::setSurfaceMode(CharacterController& visitor, bool on) {
    if (on) {
        if (m_mode == Mode::World) {
            const Vec3 g = visitor.gravity();
            m_down       = g.lengthSquared() > 1.0e-4f ? g.normalized() : visitor.up() * -1.0f;
        }
        if (!(m_scale > 0.0f)) {
            m_scale = 1.0f; // there is no ground to follow without weight
        }
        m_mode = Mode::Surface;
        apply(visitor);
    } else if (m_mode == Mode::Surface) {
        m_mode = Mode::Chosen;
    }
}

void GravityLab::setSequence(CharacterController& visitor, bool on) {
    if (on) {
        if (!(m_scale > 0.0f)) {
            m_scale = 1.0f;
        }
        m_mode          = Mode::Sequence;
        m_sequenceTimer = 0.0f;
        m_sequenceStep  = 0;
        m_down          = {1.0f, 0.0f, 0.0f};
        apply(visitor);
    } else if (m_mode == Mode::Sequence) {
        m_mode = Mode::Chosen;
    }
}

void GravityLab::tick(arcana::ArcanaWorld* arcana, CharacterController& visitor, f32 dt) {
    if (!m_built || !std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    // The zones: fields that exist while somebody is here. Whoever clears the
    // ArcanaWorld (a reset of the game's experiments) ends them; they are
    // cast again at the next tick.
    if (arcana != nullptr) {
        if (contains(visitor.center())) {
            for (usize i = 0; i < kZones; ++i) {
                if (arcana->isActive(m_fields[i])) {
                    continue;
                }
                const Zone z = zone(static_cast<Station>(i + 2u));
                arcana::GravityFieldDesc desc{};
                desc.center      = z.center;
                desc.radius      = z.radius;
                desc.scale       = z.scale;
                desc.direction   = z.direction;
                desc.duration    = 0.0f; // until ended
                desc.eligibility = 0;    // no artifact ends a fixture of the bench
                m_fields[i]      = arcana->castGravityField(kZoneCaster + static_cast<arcana::CasterId>(i), desc);
            }
            m_zonesActive = true;
        } else if (m_zonesActive) {
            endZones(arcana);
        }
    }

    switch (m_mode) {
        case Mode::World:
            break;
        case Mode::Chosen:
            apply(visitor); // whoever cleared it (a respawn) did so through release(): this only keeps the strength in step with the world's
            break;
        case Mode::Surface:
            if (visitor.isGrounded()) {
                const Vec3 normal = visitor.groundNormal();
                if (normal.lengthSquared() > 0.5f && Vec3::dot(normal, m_down) > -0.999999f) {
                    m_down = normal.normalized() * -1.0f;
                }
            }
            apply(visitor);
            break;
        case Mode::Sequence: {
            static constexpr Vec3 kSteps[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, -1}, {-1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
            m_sequenceTimer += dt;
            if (m_sequenceTimer >= kSequencePeriod) {
                m_sequenceTimer -= kSequencePeriod;
                m_sequenceStep   = (m_sequenceStep + 1u) % static_cast<u32>(std::size(kSteps));
                m_down           = kSteps[m_sequenceStep];
            }
            apply(visitor);
            break;
        }
    }
}

std::string GravityLab::describe(const CharacterController& visitor) const {
    const Vec3 g      = visitor.gravity();
    const f32 unit    = worldGravity(visitor) * std::max(visitor.config().gravityScale, 1.0e-3f);
    const f32 gs      = g.length() / unit;
    std::string_view state = "no ar";
    if (visitor.isWeightless()) {
        state = "sem peso";
    } else if (visitor.events().reorientBlocked) {
        state = "sem espaço para girar";
    } else if (!visitor.isAlignedToGravity()) {
        state = "girando";
    } else if (visitor.isGrounded()) {
        state = "de pé";
    }
    // Whose it is: the visitor's own, a field's (the override differs from the world's), or the world's.
    const Vec3 worlds = visitor.world().config().gravity * visitor.config().gravityScale;
    // (Its own without the bench having given it: somebody else did, a spell.)
    const std::string_view whose = visitor.hasPersonalGravity() ? (m_mode == Mode::World ? std::string_view{"própria"} : modeName(m_mode))
                                 : (visitor.ambientGravity() - worlds).lengthSquared() > 1.0e-6f ? std::string_view{"de um campo"}
                                                                                               : std::string_view{"do mundo"};
    return std::format("gravidade {}: {} · {:.2f} g · {}", whose, visitor.isWeightless() ? std::string{"nenhuma"} : directionName(g), gs, state);
}

} // namespace agi::sandbox
