// A rod in general motion against bodies (v0.6.7): the queries a blade needs
// (docs/V0_6_7_BLADE_COLLISION.md, Q1 and Q2).
//
// The rod goes from one pose to another in one unit of time: a point of its
// line moves straight, its direction turns along the great arc (normalized
// interpolation) and its reference point slides along the direction. Sections
// of the rod have their own thickness. A body may move too: straight, turning
// by Quat::slerp from where it was to where it is.
//
// When does a section first come within `skin` of a convex part of a body?
// Conservative advancement on the exact distance, with two bounds on how far
// the motion can be advanced from a moment t at which the two are `gap` apart
// (both proved in the document, both independent of how thick the part is):
//
//   reach   No point of the section moves, relative to the body, further than
//           `speed` per unit of time: the straight travel of the origin, the
//           slide, the turn of the axis at the farthest point of the section,
//           the body's own travel and its turn at the farthest the section
//           gets from the body's centre. The distance between two sets is
//           1-Lipschitz in the displacement of one of them, so it cannot
//           close faster than that: clear until t + (gap - limit) / speed.
//
//   plane   The part is convex: it lies wholly behind the plane through its
//           closest point, normal to the line of closest approach. A section
//           whose two ends stay further than radius + limit in front of that
//           plane (moved along by how far a point of the body can travel)
//           cannot be closer than `limit`. The height of an end over the
//           plane is hO(t) + w(t) Q(t): hO linear (the origin), Q quadratic
//           (the slide times the unnormalized direction) and w = 1 / |m(t)|
//           the normalization, between 1 and 1 / cos(half the turn). Both
//           hO + Q and hO + Q / cos are quadratics: clear until the first
//           root of either. For a wall this is the moment of contact itself;
//           for a blade that slides along a wall it is "never".
//
// The larger of the two is taken, the distance is measured again, and so on
// until the gap is within `tolerance` of the limit (a stop), the motion ends
// (clear) or maxSteps evaluations were spent (reported stopped where the last
// safe advance left it: time is lost, nothing is passed through).
//
// A section that starts closer than `skin` may move away or along, and is
// stopped where it is (time 0) if the motion would bring it more than `creep`
// closer: pressing against something, tick after tick, does not wear the gap
// down. One that starts closer than `overlap` is not swept at all: the cast
// reports the overlap and the way out.

#include "ConvexPolytope.hpp"
#include "agi/physics/CollisionShapes.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include "agi/physics/SpatialQuery.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace agi {

namespace {

using math::Quat;
using math::Vec3;
using SpatialQuery::ClosestPoints;

constexpr f32 kInf = std::numeric_limits<f32>::infinity();
// What the plane bound keeps beyond the limit, against rounding in the
// closest features of a hull.
constexpr f32 kPlaneSlack = 1.0e-4f;
// A body that turns more than this within one cast is taken as standing.
constexpr f32 kMaxBodyTurn = 1.5708f;

[[nodiscard]] bool finite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// One convex part of a body, at the pose the body has now.
struct Part {
    ColliderType            type{ColliderType::Box};
    Vec3                    position{};
    Quat                    rotation{Quat::identity()};
    Vec3                    halfExtents{};
    f32                     radius{0.0f};
    Vec3                    axisA{};
    Vec3                    axisB{};
    const convex::Polytope* hull{nullptr};
};

// Box, sphere or capsule. A hull is placed by its caller (Part::hull).
[[nodiscard]] Part makePart(const Collider& collider, const Vec3& position, const Quat& rotation) noexcept {
    Part part{};
    part.type        = collider.type;
    part.position    = position;
    part.rotation    = rotation;
    part.halfExtents = collider.halfExtents;
    part.radius      = collider.radius;
    const Vec3 half  = collider.type == ColliderType::Capsule ? rotation.rotate({0.0f, collider.capsuleHalfHeight(), 0.0f}) : Vec3::zero();
    part.axisA       = position - half;
    part.axisB       = position + half;
    return part;
}

[[nodiscard]] ClosestPoints closestToPart(const Part& part, const Vec3& a, const Vec3& b) noexcept {
    switch (part.type) {
        case ColliderType::Box:
            return SpatialQuery::closestSegmentBox(a, b, part.position, part.rotation, part.halfExtents);
        case ColliderType::Sphere:
        case ColliderType::Capsule: {
            ClosestPoints out{};
            Vec3 onSegment{}, onAxis{};
            convex::closestSegmentSegment(a, b, part.axisA, part.axisB, onSegment, onAxis);
            const Vec3 off = onSegment - onAxis;
            const f32 len  = off.length();
            out.onSegment  = onSegment;
            out.distance   = len - part.radius; // negative inside
            if (len > 1.0e-7f) {
                out.normal      = off / len;
                out.normalValid = true;
            }
            out.onBody = onAxis + out.normal * part.radius;
            return out;
        }
        case ColliderType::Hull:
            if (part.hull != nullptr) {
                return convex::closestSegment(*part.hull, a, b);
            }
            break;
        case ColliderType::Compound:
            break;
    }
    ClosestPoints none{};
    none.distance = kInf; // a shape that no longer exists touches nothing
    return none;
}

// The way out of a part the capsule is in (or how far from it the capsule
// is). Its own function: the polyhedron of a box is 1.3 KB of stack that the
// advance, which calls this once in a blue moon, should not pay for.
[[nodiscard]] SegmentSeparation partSeparation(const Part& part, const Vec3& a, const Vec3& b, f32 radius) noexcept {
    SegmentSeparation out{};
    const ClosestPoints cp = closestToPart(part, a, b);
    if (!std::isfinite(cp.distance)) {
        return out;
    }
    out.valid = true;
    if (part.type == ColliderType::Sphere || part.type == ColliderType::Capsule) {
        out.separation = cp.distance - radius;
        out.normal     = cp.normal;
        if (!cp.normalValid) {
            // The two axes cross: any direction across both leaves soonest.
            Vec3 across = Vec3::cross(b - a, part.axisB - part.axisA);
            if (across.lengthSquared() < 1.0e-10f) {
                const Vec3 along = (b - a).lengthSquared() > 1.0e-10f ? b - a : part.axisB - part.axisA;
                across           = Vec3::cross(along, std::fabs(along.y) < 0.9f * along.length() ? Vec3::unitY() : Vec3::unitX());
            }
            out.normal = across.lengthSquared() > 1.0e-12f ? across.normalized() : Vec3::unitY();
        }
        out.point = cp.onSegment - out.normal * cp.distance; // on the surface, under the nearest point of the segment
        return out;
    }
    if (cp.distance > 0.0f && cp.normalValid) {
        out.separation = cp.distance - radius;
        out.normal     = cp.normal;
        out.point      = cp.onBody;
        return out;
    }
    convex::Polytope box;
    const convex::Polytope* polytope = part.hull;
    if (part.type == ColliderType::Box) {
        convex::placeBox(box, part.position, part.rotation, part.halfExtents);
        polytope = &box;
    }
    Vec3 n{0.0f, 1.0f, 0.0f};
    f32 depth = 0.0f;
    convex::penetrationOfSegment(*polytope, a, b, n, depth);
    const f32 da       = Vec3::dot(n, a);
    const f32 db       = Vec3::dot(n, b);
    const Vec3 deepest = std::fabs(da - db) < 1.0e-4f ? (a + b) * 0.5f : (da < db ? a : b);
    out.separation     = -depth - radius;
    out.normal         = n;
    out.point          = deepest + n * depth;
    return out;
}

// How the body moves during the cast.
struct Carrier {
    bool moves{false};
    Vec3 pos0{};
    Vec3 pos1{};
    Quat rot0{Quat::identity()};
    Quat rot1{Quat::identity()};
    f32  shift{0.0f}; // how far its centre goes
    f32  turn{0.0f};  // radians
    f32  drift{0.0f}; // how far a point of it can go in the world

    [[nodiscard]] Quat rotationAt(f32 t) const noexcept { return Quat::slerp(rot0, rot1, t); }
    // A point of the world at time t, where it is relative to the body, as if the body were where it is now.
    [[nodiscard]] Vec3 toPresent(const Vec3& x, f32 t, const Quat& rotation) const noexcept {
        return pos1 + rot1.rotate(rotation.conjugate().rotate(x - (pos0 + (pos1 - pos0) * t)));
    }
    [[nodiscard]] Vec3 pointToWorld(const Vec3& x, f32 t, const Quat& rotation) const noexcept {
        return pos0 + (pos1 - pos0) * t + rotation.rotate(rot1.conjugate().rotate(x - pos1));
    }
    [[nodiscard]] Vec3 directionToWorld(const Vec3& d, const Quat& rotation) const noexcept {
        return rotation.rotate(rot1.conjugate().rotate(d));
    }
};

// What is the same for every part and section of one cast.
struct Cast {
    const RodMotion*     motion{nullptr};
    const RodCastParams* params{nullptr};
    Carrier              carrier{};
    f32                  eps{0.0f};      // sin^2 of half the turn of the axis
    f32                  travel{0.0f};   // of the origin, plus the slide
    f32                  turnRate{0.0f}; // bound on |d axis / dt|: 2 tan(half the turn)
    RodCastHit*          out{nullptr};
    f32                  best{1.0f};     // the earliest stop so far
};

// The largest T >= t0 such that A t^2 + B t + C >= 0 on [t0, T] (t0 itself if
// it is negative there already, infinity if it never becomes negative).
[[nodiscard]] f32 nonNegativeUntil(f32 A, f32 B, f32 C, f32 t0) noexcept {
    const f32 at = (A * t0 + B) * t0 + C;
    if (!(at > 0.0f)) {
        return t0;
    }
    if (std::fabs(A) < 1.0e-9f) {
        return B >= 0.0f ? kInf : -C / B;
    }
    const f32 disc = B * B - 4.0f * A * C;
    if (!(disc > 0.0f)) {
        return kInf; // no change of sign
    }
    const f32 q = -0.5f * (B + std::copysign(std::sqrt(disc), B));
    f32 r1      = q / A;
    f32 r2      = q != 0.0f ? C / q : r1;
    if (r1 > r2) {
        std::swap(r1, r2);
    }
    if (A > 0.0f) {
        return t0 < r1 ? r1 : kInf; // negative only between the roots; positive at t0, so t0 is outside them
    }
    return r2; // positive only between the roots, and t0 is there
}

// The plane bound: until when both ends of the section stay further than
// radius + limit in front of the plane through the part's closest point.
// The normalization 1 / |m| is bounded over [t0, horizon] only, and nothing is
// claimed past the horizon: a short one gives a tight bound when the axis
// turns a lot.
[[nodiscard]] f32 planeLimit(const Cast& c, const ClosestPoints& cp, const RodSection& section, f32 limit, f32 t0, f32 horizon) noexcept {
    if (!cp.normalValid || !(cp.distance > 0.0f)) {
        return t0;
    }
    const RodMotion& m = *c.motion;
    const Vec3& n      = cp.normal;
    const f32 h0       = Vec3::dot(n, m.origin0 - cp.onBody);
    const f32 hd       = Vec3::dot(n, m.origin1 - m.origin0);
    const f32 c0       = Vec3::dot(n, m.axis0);
    const f32 cd       = Vec3::dot(n, m.axis1) - c0;
    const f32 ld       = m.near1 - m.near0;
    // |m(t)|^2 = 1 - 4 eps t (1 - t), least at t = 1/2: its range over [t0, horizon].
    const auto lengthSq = [&c](f32 t) noexcept { return 1.0f - 4.0f * c.eps * t * (1.0f - t); };
    const f32 atEnds    = std::min(lengthSq(t0), lengthSq(horizon));
    const f32 least     = (t0 <= 0.5f && horizon >= 0.5f) ? 1.0f - c.eps : atEnds;
    const f32 most      = std::max(lengthSq(t0), lengthSq(horizon));
    const f32 stretch   = 1.0f / std::sqrt(std::max(least, 0.2f));
    const f32 slack     = 1.0f / std::sqrt(std::clamp(most, 0.2f, 1.0f));
    const f32 need    = section.radius + limit + kPlaneSlack;
    const f32 drift   = c.carrier.drift;
    f32 until         = kInf;
    for (const f32 along : {section.from, section.to}) {
        const f32 l0 = m.near0 + along;
        for (const f32 k : {slack, stretch}) {
            const f32 A = k * ld * cd;
            const f32 B = hd + k * (l0 * cd + ld * c0) - drift;
            const f32 C = h0 + k * l0 * c0 + drift * t0 - need;
            until       = std::min(until, nonNegativeUntil(A, B, C, t0));
        }
    }
    return std::min(until, horizon);
}

// One section against one convex part: updates the earliest stop.
void advance(Cast& c, const Part& part, u32 sectionIndex, const RodSection& section, f32 speed) noexcept {
    const RodMotion& m       = *c.motion;
    const RodCastParams& prm = *c.params;
    RodCastHit& out          = *c.out;
    f32 t       = 0.0f;
    f32 limit   = prm.skin;
    f32 gap     = 0.0f;
    f32 gapAt0  = 0.0f;
    bool inside = false; // began inside the skin
    ClosestPoints cp{};
    Vec3 a{}, b{};
    Quat carried = Quat::identity();

    const auto evaluate = [&]() noexcept {
        const Vec3 origin = m.originAt(t);
        const Vec3 axis   = m.axisAt(t);
        const f32 near    = m.nearAt(t);
        a                 = origin + axis * (near + section.from);
        b                 = origin + axis * (near + section.to);
        if (c.carrier.moves) {
            carried = c.carrier.rotationAt(t);
            cp      = closestToPart(part, c.carrier.toPresent(a, t, carried), c.carrier.toPresent(b, t, carried));
            if (std::isfinite(cp.distance)) {
                cp.onBody    = c.carrier.pointToWorld(cp.onBody, t, carried);
                cp.onSegment = c.carrier.pointToWorld(cp.onSegment, t, carried);
                cp.normal    = c.carrier.directionToWorld(cp.normal, carried);
            }
        } else {
            cp = closestToPart(part, a, b);
        }
        gap = cp.distance - section.radius;
        ++out.steps;
    };
    const auto stop = [&](bool exhausted) noexcept {
        out.hit          = true;
        out.startOverlap = false;
        out.exhausted    = exhausted;
        out.section      = sectionIndex;
        // Begun inside the skin and pressing in: it stays exactly where it began.
        out.time         = inside ? 0.0f : t;
        out.gap          = inside ? gapAt0 : gap;
        out.point        = cp.onBody;
        out.normal       = cp.normalValid ? cp.normal : -m.axisAt(t);
        c.best           = out.time;
    };

    for (u32 step = 0; step < prm.maxSteps; ++step) {
        evaluate();
        if (cp.distance == kInf) {
            return; // nothing there
        }
        if (!std::isfinite(gap)) {
            stop(true); // not a number: nothing can be promised, so it does not move
            return;
        }
        if (step == 0u) {
            if (gap < prm.overlap) {
                // In it (or all but) before moving. The deepest of these is the answer.
                if (!out.startOverlap || gap < out.gap) {
                    SegmentSeparation sep{};
                    if (c.carrier.moves) {
                        sep        = partSeparation(part, c.carrier.toPresent(a, t, carried), c.carrier.toPresent(b, t, carried), section.radius);
                        sep.point  = c.carrier.pointToWorld(sep.point, t, carried);
                        sep.normal = c.carrier.directionToWorld(sep.normal, carried);
                    } else {
                        sep = partSeparation(part, a, b, section.radius);
                    }
                    out.hit          = true;
                    out.startOverlap = true;
                    out.exhausted    = false;
                    out.section      = sectionIndex;
                    out.time         = 0.0f;
                    out.gap          = sep.valid ? std::min(sep.separation, gap) : gap;
                    out.point        = sep.valid ? sep.point : cp.onBody;
                    out.normal       = sep.valid ? sep.normal : cp.normal;
                    c.best           = 0.0f;
                }
                return;
            }
            gapAt0 = gap;
            inside = gap < prm.skin + prm.creep;
            limit  = std::min(prm.skin, gap - prm.creep);
        }
        if (gap - limit <= prm.tolerance) {
            if (!out.startOverlap) {
                stop(false);
            }
            return;
        }
        const f32 byReach = speed > 0.0f ? t + (gap - limit) / speed : kInf;
        f32 next          = byReach;
        if (next < c.best) {
            // The plane, over all the time that matters; and, if the axis turns
            // enough for that to be loose, over the next few steps only.
            next = std::max(next, planeLimit(c, cp, section, limit, t, c.best));
            if (next < c.best && c.eps > 1.0e-4f) {
                next = std::max(next, planeLimit(c, cp, section, limit, t, std::min(c.best, t + 4.0f * (byReach - t))));
            }
        }
        if (!(next < c.best)) {
            return; // clear for as long as it matters
        }
        t = next;
    }
    // Out of steps. The rod is safe where the last advance left it.
    evaluate();
    if (!out.startOverlap) {
        stop(true);
    }
}

[[nodiscard]] f32 farthestFromCentre(const Collider& collider) noexcept {
    switch (collider.type) {
        case ColliderType::Sphere:   return collider.radius;
        case ColliderType::Box:      return collider.halfExtents.length();
        case ColliderType::Capsule:  return collider.capsuleHalfHeight() + collider.radius;
        case ColliderType::Hull:
        case ColliderType::Compound: return collider.radius;
    }
    return 0.0f;
}

void castPart(Cast& c, const Part& part, std::span<const RodSection> sections) noexcept {
    const RodMotion& m = *c.motion;
    for (u32 i = 0; i < sections.size(); ++i) {
        const RodSection& section = sections[i];
        const f32 farthest = std::max({std::fabs(m.near0 + section.from), std::fabs(m.near0 + section.to),
                                       std::fabs(m.near1 + section.from), std::fabs(m.near1 + section.to)});
        f32 speed = c.travel + farthest * c.turnRate;
        if (c.carrier.moves) {
            // Seen from the body: its own travel, and its turn at the farthest the section gets from its centre.
            const f32 from = std::max((m.pointAt(section.from, 0.0f) - c.carrier.pos0).length(),
                                      (m.pointAt(section.to, 0.0f) - c.carrier.pos0).length());
            speed += c.carrier.shift + c.carrier.turn * (from + speed + c.carrier.shift);
        }
        advance(c, part, i, section, speed);
    }
}

// A hull's polyhedron in the world is 1.3 KB: placed once per cast, here.
void castHull(Cast& c, const Collider& collider, const Vec3& position, const Quat& rotation, std::span<const RodSection> sections) noexcept {
    convex::Polytope polytope;
    if (!convex::place(polytope, collider, position, rotation)) {
        return;
    }
    Part part = makePart(collider, position, rotation);
    part.hull = &polytope;
    castPart(c, part, sections);
}

void castConvex(Cast& c, const Collider& collider, const Vec3& position, const Quat& rotation, std::span<const RodSection> sections) noexcept {
    if (collider.type == ColliderType::Hull) {
        castHull(c, collider, position, rotation, sections);
    } else if (collider.type != ColliderType::Compound) {
        castPart(c, makePart(collider, position, rotation), sections);
    }
}

} // namespace

math::Vec3 RodMotion::axisAt(f32 t) const noexcept {
    const Vec3 m   = axis0 + (axis1 - axis0) * t;
    const f32 len2 = m.lengthSquared();
    return len2 > 1.0e-12f ? m / std::sqrt(len2) : axis0;
}

SegmentSeparation SpatialQuery::separationSegmentBody(const RigidBody& body, const Vec3& a, const Vec3& b, f32 radius) noexcept {
    if (const CompoundShape* compound = CollisionShapes::compound(body.collider)) {
        SegmentSeparation deepest{};
        for (const CompoundChild& child : compound->children) {
            RigidBody part{};
            part.type     = body.type;
            part.collider = child.collider;
            part.position = body.position + body.rotation.rotate(child.position);
            part.rotation = body.rotation * child.rotation;
            const SegmentSeparation s = separationSegmentBody(part, a, b, radius);
            if (s.valid && (!deepest.valid || s.separation < deepest.separation)) {
                deepest = s;
            }
        }
        return deepest;
    }
    if (body.collider.type == ColliderType::Hull) {
        convex::Polytope polytope;
        if (!convex::place(polytope, body.collider, body.position, body.rotation)) {
            return {};
        }
        Part part = makePart(body.collider, body.position, body.rotation);
        part.hull = &polytope;
        return partSeparation(part, a, b, radius);
    }
    return partSeparation(makePart(body.collider, body.position, body.rotation), a, b, radius);
}

bool SpatialQuery::castRodMotion(const RigidBody& body, const BodyStart* start, const RodMotion& motion,
                                 std::span<const RodSection> sections, const RodCastParams& params, RodCastHit& out) noexcept {
    out      = RodCastHit{};
    out.time = params.maxTime;
    if (sections.empty() || !(params.maxTime >= 0.0f)) {
        return false;
    }
    Cast c{};
    c.motion = &motion;
    c.params = &params;
    c.out    = &out;
    c.best   = params.maxTime;

    const f32 cosTurn = std::clamp(Vec3::dot(motion.axis0, motion.axis1), -1.0f, 1.0f);
    const bool sound  = finite(motion.origin0) && finite(motion.origin1) && finite(motion.axis0) && finite(motion.axis1) &&
                        std::isfinite(motion.near0) && std::isfinite(motion.near1) && cosTurn >= kMaxRodTurnCos;
    if (!sound) {
        // More of a turn than is swept, or not a motion at all: nothing can be
        // promised about it, so the answer is "do not move".
        out.hit       = true;
        out.exhausted = true;
        out.time      = 0.0f;
        return true;
    }
    c.eps      = 0.5f * (1.0f - cosTurn);
    c.turnRate = 2.0f * std::sqrt(c.eps / std::max(1.0f - c.eps, 0.2f));
    c.travel   = (motion.origin1 - motion.origin0).length() + std::fabs(motion.near1 - motion.near0);

    if (start != nullptr && body.type != BodyType::Static) {
        const Quat& q0  = start->rotation;
        const Quat& q1  = body.rotation;
        const f32 qdot  = std::min(std::fabs(q0.x * q1.x + q0.y * q1.y + q0.z * q1.z + q0.w * q1.w), 1.0f);
        const f32 turn  = 2.0f * std::acos(qdot) * 1.001f; // slerp eases into a lerp for small angles: a thousandth covers it
        const f32 shift = (body.position - start->position).length();
        if ((shift > 1.0e-7f || turn > 1.0e-6f) && std::isfinite(shift) && turn <= kMaxBodyTurn) {
            c.carrier.moves = true;
            c.carrier.pos0  = start->position;
            c.carrier.pos1  = body.position;
            c.carrier.rot0  = q0;
            c.carrier.rot1  = q1;
            c.carrier.shift = shift;
            c.carrier.turn  = turn;
            c.carrier.drift = shift + turn * farthestFromCentre(body.collider);
        }
    }

    if (const CompoundShape* compound = CollisionShapes::compound(body.collider)) {
        for (const CompoundChild& child : compound->children) {
            castConvex(c, child.collider, body.position + body.rotation.rotate(child.position), body.rotation * child.rotation, sections);
        }
    } else {
        castConvex(c, body.collider, body.position, body.rotation, sections);
    }
    return out.hit;
}

AABB SpatialQuery::rodMotionBounds(const RodMotion& motion, std::span<const RodSection> sections, f32 margin) noexcept {
    // A point of the rod is O(t) + l(t) m(t) / |m(t)|, m the unnormalized
    // direction. O + l m is a quadratic curve: inside the hull of its three
    // control points. Normalizing moves the point by |l| (1 - |m|) at most,
    // and |m| >= cos(half the turn).
    const f32 cosTurn = std::clamp(Vec3::dot(motion.axis0, motion.axis1), -1.0f, 1.0f);
    const f32 cosHalf = std::sqrt(std::max(0.5f * (1.0f + cosTurn), 0.0f));
    AABB box{{kInf, kInf, kInf}, {-kInf, -kInf, -kInf}};
    f32 pad = 0.0f;
    const auto include = [&box](const Vec3& p) noexcept {
        box.min = {std::min(box.min.x, p.x), std::min(box.min.y, p.y), std::min(box.min.z, p.z)};
        box.max = {std::max(box.max.x, p.x), std::max(box.max.y, p.y), std::max(box.max.z, p.z)};
    };
    for (const RodSection& section : sections) {
        for (const f32 along : {section.from, section.to}) {
            const f32 l0 = motion.near0 + along;
            const f32 l1 = motion.near1 + along;
            include(motion.origin0 + motion.axis0 * l0);
            include((motion.origin0 + motion.origin1) * 0.5f + (motion.axis1 * l0 + motion.axis0 * l1) * 0.5f);
            include(motion.origin1 + motion.axis1 * l1);
            pad = std::max(pad, std::max(std::fabs(l0), std::fabs(l1)) * (1.0f - cosHalf) + section.radius);
        }
    }
    if (sections.empty()) {
        include(motion.origin0);
        include(motion.origin1);
    }
    return box.expanded(pad + std::max(margin, 0.0f));
}

RodCastHit PhysicsWorld::castRodMotion(const RodMotion& motion, std::span<const RodSection> sections, const RodCastParams& params,
                                       std::vector<BodyHandle>& scratch, const QueryFilter& filter) const {
    RodCastHit best{};
    best.time = params.maxTime;
    scratch.clear();
    if (sections.empty() || !finite(motion.origin0) || !finite(motion.origin1) || !finite(motion.axis0) || !finite(motion.axis1) ||
        !std::isfinite(motion.near0) || !std::isfinite(motion.near1)) {
        return best;
    }
    overlapAabb(SpatialQuery::rodMotionBounds(motion, sections, params.skin + params.tolerance), scratch, filter);
    RodCastParams bounded = params;
    u32 steps             = 0;
    for (const BodyHandle handle : scratch) {
        const RigidBody* body = getBody(handle);
        if (body == nullptr) {
            continue;
        }
        RodCastHit hit{};
        if (SpatialQuery::castRodMotion(*body, nullptr, motion, sections, bounded, hit)) {
            const bool deeper = hit.startOverlap && best.startOverlap && hit.gap < best.gap;
            if (!best.hit || hit.time < best.time || deeper || (hit.startOverlap && !best.startOverlap)) {
                best           = hit;
                best.body      = handle;
                bounded.maxTime = hit.time;
            }
        }
        steps += hit.steps;
    }
    best.steps = steps;
    return best;
}

} // namespace agi
