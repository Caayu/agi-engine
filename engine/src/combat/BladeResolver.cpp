#include "agi/combat/BladeResolver.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace agi::combat {

namespace {

using math::Quat;
using math::Vec3;

// A turn of the blade larger than this in one tick is not swept: the sword is
// placed (120 degrees is what the cast supports; this keeps a little short of it).
constexpr f32 kMaxTurnCos = -0.4f;

[[nodiscard]] bool finite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

[[nodiscard]] bool same(const Vec3& a, const Vec3& b) noexcept { return a.x == b.x && a.y == b.y && a.z == b.z; }

[[nodiscard]] bool same(const BladePose& a, const BladePose& b) noexcept {
    return same(a.origin, b.origin) && same(a.direction, b.direction) && a.grip == b.grip;
}

[[nodiscard]] AABB unite(const AABB& a, const AABB& b) noexcept {
    return {{std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y), std::min(a.min.z, b.min.z)},
            {std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y), std::max(a.max.z, b.max.z)}};
}

[[nodiscard]] bool contains(const AABB& outer, const AABB& inner) noexcept {
    return outer.min.x <= inner.min.x && outer.min.y <= inner.min.y && outer.min.z <= inner.min.z &&
           outer.max.x >= inner.max.x && outer.max.y >= inner.max.y && outer.max.z >= inner.max.z;
}

// The rotation a body had `dt` ago, turning at `omega` (the step's own integration, backwards).
[[nodiscard]] Quat rotatedBack(const Quat& q, const Vec3& omega, f32 dt) noexcept {
    if (omega.lengthSquared() <= 1.0e-12f) {
        return q;
    }
    const Quat w{omega.x, omega.y, omega.z, 0.0f};
    const Quat dq = w * q;
    return Quat{q.x - 0.5f * dt * dq.x, q.y - 0.5f * dt * dq.y, q.z - 0.5f * dt * dq.z, q.w - 0.5f * dt * dq.w}.normalized();
}

[[nodiscard]] Vec3 unitOr(const Vec3& v, const Vec3& fallback) noexcept {
    const f32 len2 = v.lengthSquared();
    return len2 > 1.0e-10f && std::isfinite(len2) ? v / std::sqrt(len2) : fallback;
}

// A unit vector across `n`, as near `prefer` as there is one.
[[nodiscard]] Vec3 across(const Vec3& n, const Vec3& prefer) noexcept {
    Vec3 e = prefer - n * Vec3::dot(n, prefer);
    if (e.lengthSquared() < 1.0e-6f) {
        e = std::fabs(n.y) < 0.9f ? Vec3::unitY() - n * n.y : Vec3::unitX() - n * n.x;
    }
    return e.normalized();
}

} // namespace

f32 BladeShape::bladeRadius() const noexcept { return std::hypot(halfWidth, halfThickness); }
f32 BladeShape::hiltRadius() const noexcept { return std::hypot(guardHalfWidth, guardHalfThickness); }

BladePose BladePose::between(const BladePose& a, const BladePose& b, f32 t) noexcept {
    BladePose out{};
    out.origin     = a.origin + (b.origin - a.origin) * t;
    const Vec3 m   = a.direction + (b.direction - a.direction) * t;
    const f32 len2 = m.lengthSquared();
    out.direction  = len2 > 1.0e-12f ? m / std::sqrt(len2) : a.direction; // RodMotion::axisAt
    out.grip       = a.grip + (b.grip - a.grip) * t;
    return out;
}

const char* bladeStatusName(BladeStatus status) noexcept {
    switch (status) {
        case BladeStatus::Free:       return "livre";
        case BladeStatus::Stopped:    return "parada no contato";
        case BladeStatus::Yielded:    return "recolhida";
        case BladeStatus::Stowed:     return "guardada junto ao corpo";
        case BladeStatus::Withdrawn:  return "colada ao corpo";
        case BladeStatus::Obstructed: return "sem espaço";
    }
    return "?";
}

BladeResolver::BladeResolver() {
    m_candidates.reserve(32);
    m_tracked.reserve(32);
    m_scratch.reserve(64);
}

void BladeResolver::invalidate() noexcept {
    m_valid   = false;
    m_snapped = true;
    m_status  = BladeStatus::Free;
    m_contact = BladeContact{};
    m_tracked.clear();
    m_steady  = Steady{};
}

void BladeResolver::beginTick() noexcept {
    m_start = m_pose;
    m_stats = BladeStats{};
}

std::array<RodSection, 2> BladeResolver::sections() const noexcept {
    return {RodSection{0.0f, m_shape.length, m_shape.bladeRadius()}, RodSection{-m_shape.hiltLength, 0.0f, m_shape.hiltRadius()}};
}

std::array<Capsule, 2> BladeResolver::solids(const BladePose& pose) const noexcept {
    return {Capsule{pose.guard(), pose.tip(m_shape), m_shape.bladeRadius()}, Capsule{pose.pommel(m_shape), pose.guard(), m_shape.hiltRadius()}};
}

RodCastParams BladeResolver::castParams() const noexcept {
    RodCastParams params{};
    params.skin = m_tuning.skin;
    return params;
}

BladePose BladeResolver::poseAt(f32 alpha) const noexcept {
    if (!m_valid || m_snapped) {
        return m_pose;
    }
    return BladePose::between(m_start, m_pose, std::clamp(alpha, 0.0f, 1.0f));
}

// Everything near `bounds`, with where each body was when the tick began: the
// pose kept from the last resolve() if the body was near then, else where its
// velocity says it came from.
void BladeResolver::gather(const AABB& bounds, const PhysicsWorld& world, const QueryFilter& filter, f32 dt) {
    m_gathered    = bounds;
    m_hasGathered = true;
    m_nearBodies  = 0;
    m_nearMoving  = false;
    m_candidates.clear();
    world.overlapAabb(bounds, m_scratch, filter);
    const f32 farthest = m_tuning.maxObstacleSpeed * std::max(dt, 0.0f) * 1.5f;
    for (const BodyHandle handle : m_scratch) {
        const RigidBody* body = world.getBody(handle);
        if (body == nullptr) {
            continue;
        }
        Candidate c{};
        c.handle         = handle;
        c.bounds         = body->collider.computeWorldAABB(body->position, body->rotation);
        c.start.position = body->position;
        c.start.rotation = body->rotation;
        if (body->type != BodyType::Static) {
            bool known = false;
            for (const Tracked& t : m_tracked) {
                if (t.handle == handle) {
                    c.start.position = t.position;
                    c.start.rotation = t.rotation;
                    known            = true;
                    break;
                }
            }
            if (!known && !body->isSleeping) {
                c.start.position = body->position - body->linearVelocity * dt;
                c.start.rotation = rotatedBack(body->rotation, body->angularVelocity, dt);
            }
            const f32 shift = (body->position - c.start.position).length();
            const Quat& q0  = c.start.rotation;
            const Quat& q1  = body->rotation;
            const f32 qdot  = std::fabs(q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w);
            // Too fast to be swept (or teleported): taken where it is.
            if (std::isfinite(shift) && shift <= farthest && qdot > 0.92f) {
                c.moves = shift > 1.0e-6f || qdot < 0.9999999f;
            }
            if (c.moves) {
                // Whatever it passes through: its centre's path, as far around it as it reaches.
                const Vec3 corner{std::max(c.bounds.max.x - body->position.x, body->position.x - c.bounds.min.x),
                                  std::max(c.bounds.max.y - body->position.y, body->position.y - c.bounds.min.y),
                                  std::max(c.bounds.max.z - body->position.z, body->position.z - c.bounds.min.z)};
                const f32 reach = corner.length();
                const Vec3& a   = c.start.position;
                const Vec3& b   = body->position;
                c.bounds = AABB{{std::min(a.x, b.x) - reach, std::min(a.y, b.y) - reach, std::min(a.z, b.z) - reach},
                                {std::max(a.x, b.x) + reach, std::max(a.y, b.y) + reach, std::max(a.z, b.z) + reach}};
            } else {
                c.start.position = body->position;
                c.start.rotation = body->rotation;
            }
        }
        m_candidates.push_back(c);
        // Which bodies, and in which order: a body that came or went changes it.
        m_nearBodies  = (m_nearBodies ^ handle.bits()) * 0x9E3779B97F4A7C15ull + 1u;
        m_nearMoving |= c.moves;
    }
    m_stats.candidates = std::max(m_stats.candidates, static_cast<u32>(m_candidates.size()));
}

void BladeResolver::ensureGathered(const BladePose& from, const BladePose& to, const PhysicsWorld& world, const QueryFilter& filter, f32 dt) {
    const std::array<RodSection, 2> rod = sections();
    const RodMotion motion{from.origin, to.origin, from.direction, to.direction, from.grip, to.grip};
    // Room for what comes towards the sword within the tick, and for the pose given way to.
    const f32 pad     = m_tuning.maxObstacleSpeed * std::max(dt, 0.0f) + m_tuning.clearance + m_tuning.skin + 0.01f;
    const AABB bounds = SpatialQuery::rodMotionBounds(motion, rod, pad);
    if (!m_hasGathered) {
        gather(bounds, world, filter, dt);
    } else if (!contains(m_gathered, bounds)) {
        gather(unite(m_gathered, bounds), world, filter, dt);
    }
}

RodCastHit BladeResolver::sweep(const BladePose& from, const BladePose& to, const PhysicsWorld& world) {
    const std::array<RodSection, 2> rod = sections();
    const RodMotion motion{from.origin, to.origin, from.direction, to.direction, from.grip, to.grip};
    RodCastParams params = castParams();
    const AABB bounds    = SpatialQuery::rodMotionBounds(motion, rod, params.skin + params.tolerance);
    RodCastHit best{};
    for (const Candidate& c : m_candidates) {
        if (!c.bounds.overlaps(bounds)) {
            continue;
        }
        const RigidBody* body = world.getBody(c.handle);
        if (body == nullptr) {
            continue;
        }
        RodCastHit hit{};
        ++m_stats.casts;
        if (SpatialQuery::castRodMotion(*body, c.moves ? &c.start : nullptr, motion, rod, params, hit)) {
            const bool deeper = hit.startOverlap && best.startOverlap && hit.gap < best.gap;
            if (!best.hit || hit.time < best.time || deeper || (hit.startOverlap && !best.startOverlap)) {
                best           = hit;
                best.body      = c.handle;
                params.maxTime = hit.time;
            }
        }
        m_stats.evaluations += hit.steps;
    }
    return best;
}

RodCastHit BladeResolver::overlapAt(const BladePose& pose, const PhysicsWorld& world) {
    const std::array<RodSection, 2> rod = sections();
    const RodMotion motion{pose.origin, pose.origin, pose.direction, pose.direction, pose.grip, pose.grip};
    RodCastParams params = castParams();
    params.overlap       = params.skin; // closer than the skin is not clear
    const AABB bounds    = SpatialQuery::rodMotionBounds(motion, rod, params.skin);
    RodCastHit worst{};
    for (const Candidate& c : m_candidates) {
        const RigidBody* body = world.getBody(c.handle);
        if (body == nullptr || !body->collider.computeWorldAABB(body->position, body->rotation).overlaps(bounds)) {
            continue;
        }
        RodCastHit hit{};
        ++m_stats.casts;
        if (SpatialQuery::castRodMotion(*body, nullptr, motion, rod, params, hit) && (!worst.hit || hit.gap < worst.gap)) {
            worst      = hit;
            worst.body = c.handle;
        }
        m_stats.evaluations += hit.steps;
    }
    return worst;
}

BladeContact BladeResolver::contactOf(const RodCastHit& hit, const BladePose& from, const BladePose& to, const PhysicsWorld& world,
                                      f32 dt) const noexcept {
    BladeContact contact{};
    contact.touching = true;
    contact.body     = hit.body;
    contact.section  = hit.section;
    contact.point    = hit.point;
    contact.normal   = hit.normal;
    contact.time     = hit.time;
    const BladePose there = BladePose::between(from, to, hit.time);
    contact.along         = std::clamp(Vec3::dot(hit.point - there.guard(), there.direction), -m_shape.hiltLength, m_shape.length);
    // How fast that point of the sword was coming, had nothing been there.
    const Vec3 was = from.origin + from.direction * (from.grip + contact.along);
    const Vec3 is  = to.origin + to.direction * (to.grip + contact.along);
    contact.closing = dt > 0.0f ? (is - was) / dt : Vec3::zero();
    if (const RigidBody* body = world.getBody(hit.body)) {
        contact.bodyType = body->type;
        if (body->type != BodyType::Static) {
            contact.closing -= body->linearVelocity + Vec3::cross(body->angularVelocity, hit.point - body->position);
        }
    }
    return contact;
}

// A convex body lies behind every plane that touches it. The one a contact
// gives (through the point met, across the line of closest approach) is the
// natural one to give way to: a blade that comes down on a crate stays above
// its top. But the sword turns about the shoulder, and when the shoulder is not
// in front of that plane (the blade met the top edge of a plank that stands
// taller than the wielder) no pose about the shoulder is in front of it. Then
// the plane that faces the shoulder is used: through the body's point nearest
// the shoulder. The shoulder is always in front of that one, by its whole
// distance from the body.
BladeResolver::Plane BladeResolver::planeOf(const RodCastHit& hit, const Vec3& shoulder, const PhysicsWorld& world) const noexcept {
    Plane plane{hit.point, hit.normal};
    const RigidBody* body = world.getBody(hit.body);
    if (body == nullptr) {
        return plane;
    }
    if (!hit.startOverlap) {
        for (const Candidate& c : m_candidates) {
            if (c.handle == hit.body && c.moves) {
                // The body goes on to where it is now: the plane goes with it.
                const Vec3 at   = c.start.position + (body->position - c.start.position) * hit.time;
                const Quat turn = Quat::slerp(c.start.rotation, body->rotation, hit.time).conjugate();
                plane.point     = body->position + body->rotation.rotate(turn.rotate(hit.point - at));
                plane.normal    = body->rotation.rotate(turn.rotate(hit.normal));
                break;
            }
        }
        if (Vec3::dot(plane.normal, shoulder - plane.point) >= m_shape.hiltRadius() + m_tuning.clearance) {
            return plane;
        }
    }
    const SpatialQuery::ClosestPoints facing = SpatialQuery::closestSegmentBody(*body, shoulder, shoulder);
    if (facing.normalValid && facing.distance > 1.0e-4f && std::isfinite(facing.distance)) {
        plane.point  = facing.onBody;
        plane.normal = facing.normal;
    }
    return plane;
}

// The pose nearest the one wanted whose whole sword stays `clearance` in front
// of every plane: first by drawing the arm back along the blade, then, with
// the arm drawn back, by turning the blade the least that will do. A plane
// stands for the convex body behind it, so a pose this finds is clear of those
// bodies; whether it is clear of everything else is for the sweep to say.
bool BladeResolver::project(const BladePose& wanted, std::span<const Plane> planes, const Vec3& up, BladePose& out) const noexcept {
    const f32 rb = m_shape.bladeRadius() + m_tuning.clearance;
    const f32 rh = m_shape.hiltRadius() + m_tuning.clearance;
    const f32 L  = m_shape.length;
    const f32 hl = m_shape.hiltLength;
    out          = wanted;

    // 1. The arm. Along the blade's own line every condition is linear in the grip.
    f32 lo = std::min(m_tuning.minGrip, wanted.grip);
    f32 hi = wanted.grip;
    for (const Plane& plane : planes) {
        const f32 H = Vec3::dot(plane.normal, wanted.origin - plane.point);
        const f32 g = Vec3::dot(plane.normal, wanted.direction);
        if (g < -1.0e-5f) {
            hi = std::min(hi, (H - rb) / -g - L); // the tip
            hi = std::min(hi, (H - rh) / -g);     // the guard
        } else if (g > 1.0e-5f) {
            lo = std::max(lo, (rh - H) / g + hl); // the pommel
            lo = std::max(lo, (rb - H) / g - L);  // the tip
        } else if (H < std::max(rb, rh)) {
            lo = std::numeric_limits<f32>::infinity(); // along the plane and too close to it: sliding does not help
        }
    }
    if (lo <= hi) {
        out.grip = hi;
        return true;
    }

    // 2. The blade, with the arm drawn back. For each plane the cosine between
    // its normal and the blade must be at least `need` (tip, guard and pommel).
    const f32 a = std::min(m_tuning.minGrip, wanted.grip);
    const auto need = [&](const Plane& plane) noexcept {
        const f32 H = Vec3::dot(plane.normal, wanted.origin - plane.point);
        return std::max({(rb - H) / (a + L), (rh - H) / std::max(a, 1.0e-3f), (rh - H) / std::max(a - hl, 1.0e-3f)});
    };
    Vec3 d = wanted.direction;
    for (u32 round = 0; round < 4u; ++round) {
        bool turned = false;
        for (const Plane& plane : planes) {
            const f32 g = need(plane);
            if (g > 1.0f) {
                return false; // the shoulder itself is too close to this plane
            }
            if (Vec3::dot(plane.normal, d) >= g - 1.0e-6f) {
                continue;
            }
            // Towards the normal, in the plane of the two, until the cosine is
            // the one needed. A blade that points straight at the plane has no
            // such plane: it is raised (the wielder's up).
            const f32 c     = std::max(g, -1.0f);
            const Vec3 side = across(plane.normal, std::fabs(Vec3::dot(plane.normal, d)) < 0.9999f ? d : up);
            d               = (plane.normal * c + side * std::sqrt(std::max(1.0f - c * c, 0.0f))).normalized();
            turned          = true;
        }
        if (!turned) {
            break;
        }
    }
    bool holds = true;
    for (const Plane& plane : planes) {
        holds = holds && Vec3::dot(plane.normal, d) >= need(plane) - 1.0e-4f;
    }
    if (!holds && planes.size() == 2u) {
        // Two planes that turning towards one and then the other does not
        // settle (a corner): the direction on both limits at once, on the
        // side the blade wanted.
        const Vec3& n1  = planes[0].normal;
        const Vec3& n2  = planes[1].normal;
        const f32 g1    = need(planes[0]);
        const f32 g2    = need(planes[1]);
        const f32 c12   = Vec3::dot(n1, n2);
        const f32 det   = 1.0f - c12 * c12;
        const Vec3 edge = Vec3::cross(n1, n2);
        if (det > 1.0e-4f) {
            const Vec3 base = n1 * ((g1 - g2 * c12) / det) + n2 * ((g2 - g1 * c12) / det);
            const f32 rest  = 1.0f - base.lengthSquared();
            if (rest >= 0.0f) {
                const Vec3 along = edge * (std::sqrt(rest / det) * (Vec3::dot(edge, wanted.direction) >= 0.0f ? 1.0f : -1.0f));
                d                = (base + along).normalized();
                holds            = true;
            }
        }
    }
    if (!holds) {
        return false;
    }
    out.direction = d;
    out.grip      = a;
    return true;
}

// The sword flat against the wielder: point down, a little behind the body's
// axis, inside the capsule the wielder itself occupies (which whoever moves
// the wielder keeps clear). The only room that is certain. False when the
// sword is longer than that room (a wielder crouching).
bool BladeResolver::bodyPose(const BladeRequest& request, BladePose& out) const noexcept {
    const f32 height = request.bodyHeight;
    const f32 radius = request.bodyRadius;
    if (!(height > 0.0f) || !(radius > 0.0f) || !finite(request.bodyFeet)) {
        return false;
    }
    const Vec3 up      = unitOr(request.up, Vec3::unitY());
    const Vec3 forward = unitOr(request.forward - up * Vec3::dot(request.forward, up), across(up, Vec3::unitZ()));
    const f32 margin   = m_tuning.skin + m_tuning.clearance;
    const f32 rod      = m_shape.hiltLength + m_shape.length;
    const f32 roomHilt = radius - m_shape.hiltRadius() - margin;  // how far from a cap's centre the pommel's end may be
    const f32 roomTip  = radius - m_shape.bladeRadius() - margin; // and the tip
    if (!(roomHilt > 0.0f) || !(roomTip > 0.0f) || height < 2.0f * radius) {
        return false;
    }
    // As far behind the axis as it still fits: the further, the less of it is in the wielder's eyes.
    for (const f32 share : {1.0f, 0.75f, 0.5f, 0.25f, 0.0f}) {
        const f32 offset = std::min(std::max(m_tuning.bodyOffset, 0.0f) * share, std::min(roomHilt, roomTip));
        const f32 top    = (height - radius) + std::sqrt(std::max(roomHilt * roomHilt - offset * offset, 0.0f)); // of the pommel's end
        const f32 bottom = radius - std::sqrt(std::max(roomTip * roomTip - offset * offset, 0.0f));               // of the tip
        if (top - bottom < rod) {
            continue;
        }
        const f32 pommel = bottom + rod + 0.5f * (top - bottom - rod);
        out.origin       = request.bodyFeet + up * pommel - forward * offset;
        out.direction    = up * -1.0f;
        out.grip         = m_shape.hiltLength; // the pommel's end is at the origin
        return true;
    }
    return false;
}

// No path from where the sword was (first use, a teleport, something came
// into it unseen, the pose kept trails too far): find a pose that is clear and
// put the sword there. Explicit, in order:
//   1. the pose wanted, then poses that give way to what it overlaps;
//   2. the pose it was stowed in a tick ago, carried with the shoulder (so a
//      sword that is stowed stays as it is while that is clear);
//   3. stowed poses: a few directions close to the body, each with the hand
//      where it normally is and then drawn back, a step at a time;
//   4. withdrawn: flat against the wielder's body, inside its own room;
//   5. none of them clear: Obstructed. The pose kept is where it would be
//      withdrawn to (or, for a wielder with no room of its own, the least bad
//      of those tried), it is not a free pose and penetration() says so.
void BladeResolver::place(const BladeRequest& request, const PhysicsWorld& world, const QueryFilter& filter) {
    m_snapped = true;
    const BladePose& wanted = request.wanted;
    const f32 reach = wanted.grip + m_shape.length + m_shape.hiltRadius() + m_tuning.clearance + m_tuning.maxObstacleSpeed * std::max(request.dt, 0.0f);
    gather(AABB{wanted.origin - Vec3{reach, reach, reach}, wanted.origin + Vec3{reach, reach, reach}}, world, filter, request.dt);

    BladePose leastBad = wanted;
    f32 leastGap       = -std::numeric_limits<f32>::infinity();
    const auto clear = [&](const BladePose& pose) {
        ++m_stats.attempts;
        const RodCastHit hit = overlapAt(pose, world);
        if (!hit.hit) {
            return true;
        }
        if (hit.gap > leastGap) {
            leastGap = hit.gap;
            leastBad = pose;
        }
        if (!m_contact.touching) {
            m_contact      = contactOf(hit, pose, pose, world, 0.0f);
            m_contact.time = 0.0f;
        }
        return false;
    };

    // At rest, and not teleported: first the sword as it points now, brought
    // to the shoulder (v0.6.7C-R1). It was left behind by something it could
    // not be swept past; put past it without being turned, it is then brought
    // back to where it rests as a movement (resolve(): returnRate), instead of
    // being turned in one frame to wherever is clear (157 degrees, measured
    // sprinting along a wall of posts and shutters).
    if (request.atRest && m_valid && (wanted.origin - m_start.origin).length() <= m_tuning.maxTravel &&
        Vec3::dot(m_start.direction, wanted.direction) < 0.985f) {
        const BladePose asIs{wanted.origin, m_start.direction, m_start.grip};
        ++m_stats.attempts;
        if (!overlapAt(asIs, world).hit) {
            m_pose   = asIs;
            m_status = BladeStatus::Yielded;
            return;
        }
        // Or as it points, the hand drawn back: under an eave with the blade
        // up, the wielder jumps and the sword slides down through the hand.
        const f32 back = std::max(m_tuning.maxDrawBack, 0.0f);
        for (const f32 grip : {m_start.grip - 0.34f * (m_start.grip + back), m_start.grip - 0.67f * (m_start.grip + back), -back}) {
            const BladePose drawn{wanted.origin, m_start.direction, grip};
            ++m_stats.attempts;
            if (grip < m_start.grip && !overlapAt(drawn, world).hit) {
                m_pose   = drawn;
                m_status = BladeStatus::Stowed;
                return;
            }
        }
    }

    // The pose wanted, then what gives way to what it is in.
    std::array<Plane, 4> planes{};
    u32 planeCount = 0;
    BladePose pose = wanted;
    for (u32 attempt = 0; attempt <= m_tuning.attempts; ++attempt) {
        const RodCastHit hit = overlapAt(pose, world);
        ++m_stats.attempts;
        if (!hit.hit) {
            m_pose   = pose;
            m_status = attempt == 0u ? BladeStatus::Free : BladeStatus::Yielded;
            return;
        }
        if (hit.gap > leastGap) {
            leastGap = hit.gap;
            leastBad = pose;
        }
        if (!m_contact.touching) {
            m_contact      = contactOf(hit, pose, pose, world, 0.0f);
            m_contact.time = 0.0f;
        }
        if (planeCount == planes.size()) {
            break;
        }
        planes[planeCount++] = planeOf(hit, wanted.origin, world); // an overlap's way out may be through the body: the plane that faces the shoulder
        if (!project(wanted, std::span<const Plane>{planes.data(), planeCount}, request.up, pose)) {
            break;
        }
    }

    // As it was stowed a tick ago, carried with the shoulder: a sword that is
    // stowed does not change hands while the place it has is still clear.
    if (m_valid && m_status == BladeStatus::Stowed) {
        const BladePose same{wanted.origin, m_start.direction, m_start.grip};
        if (clear(same)) {
            m_pose = same;
            return;
        }
    }

    // Stowed: the blade up, back over the shoulder, out to the side, down
    // ahead, down, level. First with the hand where it is normally held, then
    // drawn back: the sword slides back along its own line (the elbow goes
    // back; for a blade that points down, the hand goes up over the
    // shoulder), which is how 1.6 m of sword is held in a place 1.9 m high.
    const Vec3 up      = unitOr(request.up, Vec3::unitY());
    const Vec3 forward = unitOr(request.forward - up * Vec3::dot(request.forward, up), across(up, Vec3::unitZ()));
    const Vec3 right   = Vec3::cross(up, forward);
    const Vec3 stowed[] = {up,
                           up * 0.866f - forward * 0.5f,
                           up * 0.866f + right * 0.5f,
                           up * 0.866f + forward * 0.5f,
                           forward * 0.707f - up * 0.707f,
                           right * 0.5f - up * 0.866f,
                           -up,
                           forward,
                           right,
                           -forward};
    const f32 held     = std::min(m_tuning.minGrip, wanted.grip);
    const f32 drawBack = std::max(m_tuning.maxDrawBack, 0.0f);
    const f32 grips[]  = {held, 0.0f, -0.5f * drawBack, -drawBack};
    // Of the directions that are clear, the one nearest to where the sword
    // points now: it is jumped to, and the jump is to be the smallest there is.
    std::array<Vec3, std::size(stowed)> order{};
    for (usize i = 0; i < order.size(); ++i) {
        order[i] = stowed[i].normalized();
    }
    if (m_valid) {
        const Vec3 now = m_start.direction;
        std::stable_sort(order.begin(), order.end(), [&now](const Vec3& a, const Vec3& b) { return Vec3::dot(a, now) > Vec3::dot(b, now); });
    }
    for (usize g = 0; g < std::size(grips); ++g) {
        if (g > 0 && !(grips[g] < grips[g - 1])) {
            continue; // not further back than the one before
        }
        for (const Vec3& direction : order) {
            const BladePose candidate{wanted.origin, direction, grips[g]};
            if (clear(candidate)) {
                m_pose   = candidate;
                m_status = BladeStatus::Stowed;
                return;
            }
        }
    }

    // Not in the hand. Flat against the body, in the body's own room.
    BladePose body{};
    const bool hasBody = bodyPose(request, body);
    if (hasBody && clear(body)) {
        m_pose    = body;
        m_status  = BladeStatus::Withdrawn;
        m_contact = BladeContact{}; // nothing is met by a sword that is not held out
        return;
    }
    // Nowhere. Not a pose: where the sword would be, and how deep that is.
    m_pose   = hasBody ? body : leastBad;
    m_status = BladeStatus::Obstructed;
    if (hasBody) {
        const RodCastHit in = overlapAt(body, world);
        m_penetration       = in.hit ? std::max(m_tuning.skin - in.gap, 0.0f) : 0.0f;
    } else {
        m_penetration = std::max(m_tuning.skin - leastGap, 0.0f);
    }
    m_penetration = std::max(m_penetration, 1.0e-6f); // never zero: an obstructed pose is not a clear one
}

void BladeResolver::finish(const PhysicsWorld& world) {
    // Where the bodies near the sword are now: where they will have been when the next tick's motion begins.
    m_tracked.clear();
    for (const Candidate& c : m_candidates) {
        const RigidBody* body = world.getBody(c.handle);
        if (body != nullptr && body->type != BodyType::Static && m_tracked.size() < m_tracked.capacity()) {
            m_tracked.push_back({c.handle, body->position, body->rotation});
        }
    }
    m_valid = true;
}

BladeContact BladeResolver::probe(const BladePose& target, const PhysicsWorld& world, const QueryFilter& filter, f32 dt) {
    BladeContact none{};
    if (!m_valid || !finite(target.origin) || !finite(target.direction)) {
        return none;
    }
    if (Vec3::dot(m_start.direction, target.direction) < kMaxTurnCos) {
        // More of a turn than is swept in one tick: nothing can be said of
        // the way, so it is not free.
        BladeContact blocked{};
        blocked.touching = true;
        blocked.time     = 0.0f;
        blocked.point    = m_start.tip(m_shape);
        blocked.normal   = -m_start.direction;
        return blocked;
    }
    m_hasGathered = false;
    ensureGathered(m_start, target, world, filter, dt);
    if (m_candidates.empty()) {
        return none;
    }
    const RodCastHit hit = sweep(m_start, target, world);
    if (!hit.hit) {
        return none;
    }
    return contactOf(hit, m_start, target, world, dt);
}

BladeStatus BladeResolver::resolve(const BladeRequest& request, const PhysicsWorld& world, const QueryFilter& filter) {
    BladeRequest rq    = request;
    rq.wanted.direction = unitOr(rq.wanted.direction, m_valid ? m_pose.direction : Vec3::unitZ());
    m_hasGathered = false;
    if (!finite(rq.wanted.origin) || !std::isfinite(rq.wanted.grip)) {
        return m_status; // not a pose: the sword stays as it was
    }
    // Nothing changed since a resolve that left the sword where it was: the
    // same pose asked for, from the same pose, with the same bodies near and
    // none of them moving. The answer is the same one (a sword at rest by a
    // wall costs one query of the broadphase a tick, not two sweeps).
    if (m_valid && m_steady.valid && m_steady.intent == rq.intent && same(m_steady.wanted, rq.wanted) && same(m_start, m_pose)) {
        ensureGathered(m_start, rq.wanted, world, filter, rq.dt);
        if (!m_nearMoving && m_nearBodies == m_steady.bodies) {
            ++m_stats.reused;
            m_snapped = false;
            finish(world);
            return m_status;
        }
        m_hasGathered = false;
    }
    m_steady.valid = false;
    m_wanted       = rq.wanted;
    m_contact      = BladeContact{};
    m_penetration  = 0.0f;
    m_snapped      = false;

    // The way back to a pose of rest is a movement, not a jump (v0.6.7C-R1):
    // from where the world left the sword (given way, stopped, stowed,
    // withdrawn) it turns towards the pose asked for by at most returnRate a
    // tick, and is "given way" until it is there. What is asked of the rest
    // of this function is that step, not the whole way.
    BladePose goal = rq.wanted;
    bool returning = false;
    if (rq.atRest && m_valid && m_status != BladeStatus::Free && m_tuning.returnRate > 0.0f &&
        (rq.wanted.origin - m_start.origin).length() <= m_tuning.maxTravel) {
        const f32 angle = std::acos(std::clamp(Vec3::dot(m_start.direction, goal.direction), -1.0f, 1.0f));
        const f32 most  = m_tuning.returnRate * std::max(rq.dt, 0.0f);
        if (angle > most && most > 0.0f) {
            Vec3 axis = Vec3::cross(m_start.direction, goal.direction);
            if (axis.lengthSquared() < 1.0e-10f) {
                axis = across(m_start.direction, unitOr(rq.up, Vec3::unitY())); // opposite: over the top
            }
            goal.direction = math::Quat::fromAxisAngle(axis.normalized(), most).rotate(m_start.direction).normalized();
            goal.grip      = m_start.grip + (rq.wanted.grip - m_start.grip) * (most / angle);
            returning      = true;
        }
    }
    const auto done = [&]() {
        if (returning && m_status == BladeStatus::Free) {
            m_status = BladeStatus::Yielded; // on its way, not there
        }
        finish(world);
        return m_status;
    };

    const BladePose& wanted = goal;
    const bool jumped = !m_valid || (wanted.origin - m_start.origin).length() > m_tuning.maxTravel ||
                        Vec3::dot(m_start.direction, wanted.direction) < kMaxTurnCos;
    if (jumped) {
        place(rq, world, filter);
        finish(world);
        return m_status;
    }

    ensureGathered(m_start, wanted, world, filter, rq.dt);
    ++m_stats.attempts;
    if (m_candidates.empty()) {
        m_pose   = wanted; // nothing near: the common case costs one query of the broadphase
        m_status = BladeStatus::Free;
        return done();
    }
    RodCastHit hit = sweep(m_start, wanted, world);
    if (!hit.hit) {
        m_pose   = wanted;
        m_status = BladeStatus::Free;
        return done();
    }
    if (hit.startOverlap) {
        // Something is in the sword that was not there, or not seen coming,
        // when the tick began: there is no path to sweep from here.
        m_contact      = contactOf(hit, m_start, m_start, world, 0.0f);
        m_contact.time = 0.0f;
        place(rq, world, filter);
        finish(world);
        return m_status;
    }

    m_contact      = contactOf(hit, m_start, wanted, world, rq.dt);
    BladePose kept = BladePose::between(m_start, wanted, hit.time);
    m_status       = BladeStatus::Stopped;
    if (rq.intent == BladeIntent::Cut) {
        // The cut ends where it met something. If the wielder moved meanwhile,
        // the sword goes along as far as that is free.
        BladePose carried = kept;
        carried.origin    = wanted.origin;
        if ((carried.origin - kept.origin).lengthSquared() > 1.0e-10f) {
            ++m_stats.attempts;
            if (!sweep(m_start, carried, world).hit) {
                kept = carried;
            }
        }
    } else {
        // Give way: a pose near the one wanted that is clear of what was met,
        // reached by a path that is clear too. Each failure adds what it met.
        // And each failure asks for less: the pose wanted, then one half way
        // to it, a quarter... A pose that is itself clear may be out of reach
        // along the straight path (the sword raised against a wall, asked to
        // go level and to the side: the path between the two bulges into the
        // wall); half way to it, given way to the wall, is a pose along the
        // wall, and the next tick goes on from there.
        std::array<Plane, 4> planes{};
        u32 planeCount = 0;
        f32 share      = 1.0f;
        for (u32 attempt = 0; attempt < m_tuning.attempts && planeCount < planes.size(); ++attempt, share *= 0.5f) {
            planes[planeCount++] = planeOf(hit, wanted.origin, world);
            BladePose asked = BladePose::between(m_start, wanted, share);
            asked.origin    = wanted.origin; // the shoulder is where it is
            BladePose target{};
            if (!project(asked, std::span<const Plane>{planes.data(), planeCount}, rq.up, target)) {
                break;
            }
            ensureGathered(m_start, target, world, filter, rq.dt);
            ++m_stats.attempts;
            hit = sweep(m_start, target, world);
            if (!hit.hit) {
                kept     = target;
                m_status = BladeStatus::Yielded;
                // At rest, giving way is a movement too (v0.6.7C-R1): if the
                // pose that gives way is more of a turn from where the sword
                // is than returnRate allows in a tick, it turns that much
                // towards it, if the way there is clear. (It used to be taken
                // whole: tens of degrees between two frames.)
                if (rq.atRest && m_tuning.returnRate > 0.0f) {
                    const f32 angle = std::acos(std::clamp(Vec3::dot(m_start.direction, target.direction), -1.0f, 1.0f));
                    const f32 most  = m_tuning.returnRate * std::max(rq.dt, 0.0f);
                    const Vec3 axis = Vec3::cross(m_start.direction, target.direction);
                    if (angle > most && most > 0.0f && axis.lengthSquared() > 1.0e-10f) {
                        BladePose part{target.origin, math::Quat::fromAxisAngle(axis.normalized(), most).rotate(m_start.direction).normalized(),
                                       m_start.grip + (target.grip - m_start.grip) * (most / angle)};
                        ensureGathered(m_start, part, world, filter, rq.dt);
                        ++m_stats.attempts;
                        if (!sweep(m_start, part, world).hit) {
                            kept = part;
                        }
                    }
                }
                break;
            }
            if (hit.startOverlap) {
                break;
            }
            kept = BladePose::between(m_start, target, hit.time); // as far towards it as is free
        }
        if (m_status != BladeStatus::Yielded && (kept.origin - wanted.origin).lengthSquared() > 1.0e-10f) {
            // No pose found that gives way. Before the sword is left behind:
            // as it was, carried along with the wielder.
            const BladePose carried{wanted.origin, m_start.direction, m_start.grip};
            ++m_stats.attempts;
            if (!sweep(m_start, carried, world).hit) {
                kept = carried;
            }
        }
    }
    m_pose = kept;
    if ((m_pose.origin - wanted.origin).length() > m_tuning.maxLag) {
        place(rq, world, filter); // the sword cannot follow its wielder along any path found: it is put where it fits
        returning = false;        // placed: where it is now is what place() says it is
    }
    // Did the sword stay where it was? Then the next tick, if nothing changes, has the same answer.
    m_steady = Steady{rq.wanted, rq.intent, m_nearBodies, !m_snapped && !m_nearMoving && same(m_pose, m_start)};
    return done();
}

} // namespace agi::combat
