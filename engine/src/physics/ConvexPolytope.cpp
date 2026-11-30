#include "ConvexPolytope.hpp"
#include "agi/math/Mat3.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace agi::convex {

namespace {

using math::Mat3;
using math::Quat;
using math::Vec3;

// ---- The box as a polyhedron ------------------------------------------------
// Vertex i is at (+-x, +-y, +-z) with bit 0 for +x, bit 1 for +y, bit 2 for +z.
// Faces in the order +X -X +Y -Y +Z -Z, counter-clockwise from outside.
constexpr HullFace kBoxFaces[6] = {
    {{1.0f, 0.0f, 0.0f}, 0.0f, 0, 4},  {{-1.0f, 0.0f, 0.0f}, 0.0f, 4, 4}, {{0.0f, 1.0f, 0.0f}, 0.0f, 8, 4},
    {{0.0f, -1.0f, 0.0f}, 0.0f, 12, 4}, {{0.0f, 0.0f, 1.0f}, 0.0f, 16, 4}, {{0.0f, 0.0f, -1.0f}, 0.0f, 20, 4}};
constexpr u8 kBoxFaceVertices[24] = {1, 3, 7, 5, 0, 4, 6, 2, 2, 6, 7, 3, 0, 1, 5, 4, 4, 5, 7, 6, 0, 2, 3, 1};
constexpr HullEdge kBoxEdges[12] = {{0, 1, 3, 5}, {0, 2, 5, 1}, {0, 4, 1, 3}, {1, 3, 0, 5}, {1, 5, 3, 0}, {2, 3, 5, 2},
                                    {2, 6, 2, 1}, {3, 7, 0, 2}, {4, 5, 4, 3}, {4, 6, 1, 4}, {5, 7, 4, 0}, {6, 7, 2, 4}};

constexpr f32 kContactTolerance = 0.005f; // a clipped point this far above the reference face still counts (as the box code)
constexpr f32 kAbsoluteBias     = 0.0015f;
constexpr f32 kRelativeFace     = 0.98f;
constexpr f32 kRelativeEdge     = 0.90f;

[[nodiscard]] Vec3 faceVertex(const Polytope& p, const HullFace& face, u32 i) noexcept {
    return p.vertices[p.faceVertices[face.first + (i % face.count)]];
}

struct Projection {
    f32 lo;
    f32 hi;
};
[[nodiscard]] Projection project(const Polytope& p, const Vec3& axis) noexcept {
    Projection out{std::numeric_limits<f32>::infinity(), -std::numeric_limits<f32>::infinity()};
    for (u32 i = 0; i < p.vertexCount; ++i) {
        const f32 d = Vec3::dot(axis, p.vertices[i]);
        out.lo = std::min(out.lo, d);
        out.hi = std::max(out.hi, d);
    }
    return out;
}

struct FaceQuery {
    f32 separation{-std::numeric_limits<f32>::infinity()};
    u32 face{0};
};

// The face of `a` that `b` is least behind: its plane's distance to the
// lowest vertex of b. With `widest` the search does not stop at the first
// separating plane: the answer is the one that separates the two most.
[[nodiscard]] FaceQuery queryFaces(const Polytope& a, const Polytope& b, bool widest = false) noexcept {
    FaceQuery best{};
    for (u32 f = 0; f < a.faceCount; ++f) {
        const Vec3& n = a.normals[f];
        f32 lowest    = std::numeric_limits<f32>::infinity();
        for (u32 i = 0; i < b.vertexCount; ++i) {
            lowest = std::min(lowest, Vec3::dot(n, b.vertices[i]));
        }
        const f32 separation = lowest - a.offsets[f];
        if (separation > best.separation) {
            best.separation = separation;
            best.face       = f;
            if (separation > 0.0f && !widest) {
                return best; // a separating plane: no need for the others
            }
        }
    }
    return best;
}

struct EdgeQuery {
    f32  separation{-std::numeric_limits<f32>::infinity()};
    u32  edgeA{0};
    u32  edgeB{0};
    Vec3 normal{};
    bool found{false};
};

// The pair of edges, one of each, whose cross product separates the two most.
// Only pairs that make a face of the Minkowski difference can be the answer:
// on the unit sphere, the arc between the normals of the two faces of an edge
// of a must cross the arc of the edge of b reflected through the origin.
[[nodiscard]] EdgeQuery queryEdges(const Polytope& a, const Polytope& b, bool widest = false) noexcept {
    EdgeQuery best{};
    Vec3 arcB[kMaxHullEdges]; // cross(vB, uB) of every edge of b
    for (u32 j = 0; j < b.edgeCount; ++j) {
        arcB[j] = Vec3::cross(b.normals[b.edges[j].faceB], b.normals[b.edges[j].faceA]);
    }
    for (u32 i = 0; i < a.edgeCount; ++i) {
        const HullEdge& ea = a.edges[i];
        const Vec3& ua     = a.normals[ea.faceA];
        const Vec3& va     = a.normals[ea.faceB];
        const Vec3 arcA    = Vec3::cross(va, ua);
        const Vec3& pa     = a.vertices[ea.v0];
        const Vec3 da      = a.vertices[ea.v1] - pa;
        for (u32 j = 0; j < b.edgeCount; ++j) {
            const HullEdge& eb = b.edges[j];
            // c = -ub, d = -vb
            const f32 cba = -Vec3::dot(b.normals[eb.faceA], arcA);
            const f32 dba = -Vec3::dot(b.normals[eb.faceB], arcA);
            const f32 adc = Vec3::dot(ua, arcB[j]);
            const f32 bdc = Vec3::dot(va, arcB[j]);
            if (!(cba * dba < 0.0f && adc * bdc < 0.0f && cba * bdc > 0.0f)) {
                continue;
            }
            const Vec3& pb  = b.vertices[eb.v0];
            const Vec3 db   = b.vertices[eb.v1] - pb;
            Vec3 axis       = Vec3::cross(da, db);
            const f32 lenSq = axis.lengthSquared();
            if (!(lenSq > 1.0e-8f * da.lengthSquared() * db.lengthSquared())) {
                continue; // parallel edges: the face normals cover it
            }
            axis = axis / std::sqrt(lenSq);
            if (Vec3::dot(axis, pa - a.centre) < 0.0f) {
                axis = -axis;
            }
            const f32 separation = Vec3::dot(axis, pb - pa);
            if (separation > best.separation) {
                best.separation = separation;
                best.edgeA      = i;
                best.edgeB      = j;
                best.normal     = axis;
                best.found      = true;
                if (separation > 0.0f && !widest) {
                    return best;
                }
            }
        }
    }
    return best;
}

struct Candidate {
    Vec3 position{};
    f32  penetration{0.0f};
};

// At most four points, spread out: the deepest, the farthest from it, the one
// that makes the largest triangle with those, and the one farthest from all
// three (the reduction the box contacts use).
void reduceToFour(const Candidate* candidates, u32 count, ContactManifold& manifold) noexcept {
    if (count <= ContactManifold::kMaxPoints) {
        for (u32 i = 0; i < count; ++i) {
            manifold.addPoint(candidates[i].position, candidates[i].penetration);
        }
        return;
    }
    u32 i0 = 0;
    for (u32 i = 1; i < count; ++i) {
        if (candidates[i].penetration > candidates[i0].penetration) i0 = i;
    }
    u32 i1 = i0;
    f32 best = -1.0f;
    for (u32 i = 0; i < count; ++i) {
        const f32 d = (candidates[i].position - candidates[i0].position).lengthSquared();
        if (d > best) {
            best = d;
            i1   = i;
        }
    }
    u32 i2 = i0;
    best   = -1.0f;
    const Vec3 edge = candidates[i1].position - candidates[i0].position;
    for (u32 i = 0; i < count; ++i) {
        if (i == i0 || i == i1) continue;
        const f32 area = Vec3::cross(edge, candidates[i].position - candidates[i0].position).lengthSquared();
        if (area > best) {
            best = area;
            i2   = i;
        }
    }
    u32 i3 = i0;
    best   = -1.0f;
    for (u32 i = 0; i < count; ++i) {
        if (i == i0 || i == i1 || i == i2) continue;
        const f32 d = std::min({(candidates[i].position - candidates[i0].position).lengthSquared(),
                                (candidates[i].position - candidates[i1].position).lengthSquared(),
                                (candidates[i].position - candidates[i2].position).lengthSquared()});
        if (d > best) {
            best = d;
            i3   = i;
        }
    }
    manifold.addPoint(candidates[i0].position, candidates[i0].penetration);
    if (i1 != i0) manifold.addPoint(candidates[i1].position, candidates[i1].penetration);
    if (i2 != i0 && i2 != i1) manifold.addPoint(candidates[i2].position, candidates[i2].penetration);
    if (i3 != i0 && i3 != i1 && i3 != i2) manifold.addPoint(candidates[i3].position, candidates[i3].penetration);
}

// Face contact: the face of `incident` most against the reference face,
// clipped to the reference face's outline; what is left at or below the
// reference plane is the contact. The normal written points out of `reference`.
void clipFaceContact(const Polytope& reference, u32 referenceFace, const Polytope& incident, ContactManifold& out) noexcept {
    const Vec3& n          = reference.normals[referenceFace];
    const HullFace& refFace = reference.faces[referenceFace];
    u32 incidentFace = 0;
    f32 lowest       = std::numeric_limits<f32>::infinity();
    for (u32 f = 0; f < incident.faceCount; ++f) {
        const f32 d = Vec3::dot(incident.normals[f], n);
        if (d < lowest) {
            lowest       = d;
            incidentFace = f;
        }
    }
    // One clip adds at most one vertex per plane to a convex polygon.
    constexpr u32 kMaxClip = 2u * kMaxHullVertices + 2u;
    Vec3 bufferA[kMaxClip], bufferB[kMaxClip];
    Vec3* poly  = bufferA;
    Vec3* other = bufferB;
    const HullFace& incFace = incident.faces[incidentFace];
    u32 count = incFace.count;
    for (u32 i = 0; i < count; ++i) {
        poly[i] = faceVertex(incident, incFace, i);
    }
    for (u32 e = 0; e < refFace.count && count != 0u; ++e) {
        const Vec3 v0     = faceVertex(reference, refFace, e);
        const Vec3 v1     = faceVertex(reference, refFace, e + 1u);
        const Vec3 planeN = Vec3::cross(v1 - v0, n); // out of the face, in its plane
        u32 kept = 0;
        Vec3 a   = poly[count - 1u];
        f32 da   = Vec3::dot(planeN, a - v0);
        for (u32 i = 0; i < count && kept + 2u <= kMaxClip; ++i) {
            const Vec3 b = poly[i];
            const f32 db = Vec3::dot(planeN, b - v0);
            if ((da <= 0.0f) != (db <= 0.0f)) {
                const f32 denom = da - db;
                other[kept++]   = math::lerp(a, b, std::fabs(denom) > 1.0e-12f ? da / denom : 0.0f);
            }
            if (db <= 0.0f) {
                other[kept++] = b;
            }
            a  = b;
            da = db;
        }
        std::swap(poly, other);
        count = kept;
    }

    Candidate candidates[kMaxClip];
    u32 candidateCount = 0;
    for (u32 i = 0; i < count; ++i) {
        const f32 separation = Vec3::dot(n, poly[i]) - reference.offsets[referenceFace];
        if (separation > kContactTolerance) {
            continue;
        }
        const f32 depth  = std::max(-separation, 0.0f);
        const Vec3 point = poly[i] + n * (0.5f * depth); // halfway between the two surfaces
        bool duplicate   = false;
        for (u32 k = 0; k < candidateCount && !duplicate; ++k) {
            duplicate = (candidates[k].position - point).lengthSquared() < 1.0e-5f;
        }
        if (!duplicate) {
            candidates[candidateCount++] = {point, depth};
        }
    }
    out.normal = n;
    if (candidateCount == 0u) {
        // Everything was clipped away by rounding: the lowest vertex of the incident shape.
        u32 deepest = 0;
        f32 low     = std::numeric_limits<f32>::infinity();
        for (u32 i = 0; i < incident.vertexCount; ++i) {
            const f32 d = Vec3::dot(n, incident.vertices[i]);
            if (d < low) {
                low     = d;
                deepest = i;
            }
        }
        const f32 depth = std::max(reference.offsets[referenceFace] - low, 0.0f);
        out.addPoint(incident.vertices[deepest] + n * (0.5f * depth), depth);
        return;
    }
    reduceToFour(candidates, candidateCount, out);
}

[[nodiscard]] bool insideFace(const Polytope& p, u32 face, const Vec3& q, f32 slack) noexcept {
    const HullFace& f = p.faces[face];
    const Vec3& n     = p.normals[face];
    for (u32 e = 0; e < f.count; ++e) {
        const Vec3 v0 = faceVertex(p, f, e);
        const Vec3 v1 = faceVertex(p, f, e + 1u);
        const Vec3 planeN = Vec3::cross(v1 - v0, n);
        if (Vec3::dot(planeN, q - v0) > slack * planeN.length()) {
            return false;
        }
    }
    return true;
}

// The segment is inside the polyhedron: along which direction does it leave
// soonest, and how far is that. `normal` points out of the polyhedron.
void segmentPenetration(const Polytope& p, const Vec3& a, const Vec3& b, Vec3& normal, f32& depth) noexcept {
    f32 best = -std::numeric_limits<f32>::infinity();
    normal   = Vec3{0.0f, 1.0f, 0.0f};
    for (u32 f = 0; f < p.faceCount; ++f) {
        const Vec3& n = p.normals[f];
        const f32 s   = std::min(Vec3::dot(n, a), Vec3::dot(n, b)) - p.offsets[f];
        if (s > best) {
            best   = s;
            normal = n;
        }
    }
    const Vec3 d = b - a;
    if (d.lengthSquared() > 1.0e-12f) {
        for (u32 e = 0; e < p.edgeCount; ++e) {
            Vec3 axis       = Vec3::cross(p.vertices[p.edges[e].v1] - p.vertices[p.edges[e].v0], d);
            const f32 lenSq = axis.lengthSquared();
            if (!(lenSq > 1.0e-10f)) {
                continue;
            }
            axis                 = axis / std::sqrt(lenSq);
            const f32 at         = Vec3::dot(axis, a); // the whole segment: it is across the axis
            const Projection box = project(p, axis);
            const f32 forward    = at - box.hi;
            const f32 backward   = box.lo - at;
            const f32 s          = std::max(forward, backward);
            if (s > best + 0.002f) { // a face is preferred to an edge that is barely better
                best   = s;
                normal = forward >= backward ? axis : -axis;
            }
        }
    }
    depth = std::max(-best, 0.0f);
}

[[nodiscard]] constexpr bool isRound(ColliderType type) noexcept {
    return type == ColliderType::Sphere || type == ColliderType::Capsule;
}

// The segment a sphere or a capsule is swept from.
void roundAxis(const Collider& collider, const Vec3& position, const Quat& rotation, Vec3& a, Vec3& b) noexcept {
    const Vec3 half = collider.type == ColliderType::Capsule ? rotation.rotate({0.0f, collider.capsuleHalfHeight(), 0.0f}) : Vec3::zero();
    a = position - half;
    b = position + half;
}

} // namespace

void penetrationOfSegment(const Polytope& p, const Vec3& a, const Vec3& b, Vec3& normal, f32& depth) noexcept {
    segmentPenetration(p, a, b, normal, depth);
}

bool separation(const Collider& a, const Vec3& positionA, const Quat& rotationA, const Collider& b, const Vec3& positionB,
                const Quat& rotationB, Separation& out) noexcept {
    out = Separation{};
    if (isRound(a.type) && isRound(b.type)) {
        Vec3 a0{}, a1{}, b0{}, b1{}, onA{}, onB{};
        roundAxis(a, positionA, rotationA, a0, a1);
        roundAxis(b, positionB, rotationB, b0, b1);
        closestSegmentSegment(a0, a1, b0, b1, onA, onB);
        const Vec3 d  = onB - onA;
        const f32 len = d.length();
        out.normal    = len > 1.0e-7f ? d / len : Vec3{0.0f, 1.0f, 0.0f};
        out.distance  = len - a.radius - b.radius;
        out.point     = onB - out.normal * b.radius;
        return true;
    }
    if (isRound(a.type) || isRound(b.type)) {
        const bool roundIsA    = isRound(a.type);
        const Collider& round  = roundIsA ? a : b;
        Polytope polytope;
        if (!place(polytope, roundIsA ? b : a, roundIsA ? positionB : positionA, roundIsA ? rotationB : rotationA)) {
            return false;
        }
        Vec3 r0{}, r1{};
        roundAxis(round, roundIsA ? positionA : positionB, roundIsA ? rotationA : rotationB, r0, r1);
        const SpatialQuery::ClosestPoints closest = closestSegment(polytope, r0, r1);
        if (!(closest.distance > 0.0f) || !closest.normalValid) {
            out.distance = -round.radius; // the axis is inside: how deep does not matter to a sweep
            out.point    = closest.onSegment;
            return true;
        }
        // closest.normal points from the polyhedron to the round shape.
        out.distance = closest.distance - round.radius;
        out.normal   = roundIsA ? -closest.normal : closest.normal;
        out.point    = roundIsA ? closest.onBody : closest.onSegment - closest.normal * round.radius;
        return true;
    }
    Polytope pa;
    Polytope pb;
    if (!place(pa, a, positionA, rotationA) || !place(pb, b, positionB, rotationB)) {
        return false;
    }
    // The widest gap along a separating axis of the two polyhedra.
    const FaceQuery faceA = queryFaces(pa, pb, true);
    const FaceQuery faceB = queryFaces(pb, pa, true);
    const EdgeQuery edge  = queryEdges(pa, pb, true);
    // Where the two are closest, on b. Which feature that is depends on the
    // axis: a face of a means a vertex of b; a face of b means the vertex of
    // a nearest to it, dropped onto that face (not a corner of the face, which
    // may be metres away on a wall); an edge pair means the closest points of
    // the two edges. An impulse applied anywhere else has the wrong lever.
    if (edge.found && edge.separation > faceA.separation && edge.separation > faceB.separation) {
        out.distance = edge.separation;
        out.normal   = edge.normal;
        Vec3 onA{};
        closestSegmentSegment(pa.vertices[pa.edges[edge.edgeA].v0], pa.vertices[pa.edges[edge.edgeA].v1],
                              pb.vertices[pb.edges[edge.edgeB].v0], pb.vertices[pb.edges[edge.edgeB].v1], onA, out.point);
        return true;
    }
    if (faceB.separation > faceA.separation) {
        out.distance = faceB.separation;
        out.normal   = -pb.normals[faceB.face];
        f32 lowest   = std::numeric_limits<f32>::infinity();
        Vec3 nearest{};
        for (u32 i = 0; i < pa.vertexCount; ++i) {
            const f32 d = Vec3::dot(pb.normals[faceB.face], pa.vertices[i]);
            if (d < lowest) {
                lowest  = d;
                nearest = pa.vertices[i];
            }
        }
        out.point = nearest - pb.normals[faceB.face] * faceB.separation;
        return true;
    }
    out.distance = faceA.separation;
    out.normal   = pa.normals[faceA.face];
    f32 lowest   = std::numeric_limits<f32>::infinity();
    for (u32 i = 0; i < pb.vertexCount; ++i) {
        const f32 d = Vec3::dot(out.normal, pb.vertices[i]);
        if (d < lowest) {
            lowest    = d;
            out.point = pb.vertices[i];
        }
    }
    return true;
}

void closestSegmentSegment(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2, Vec3& outC1, Vec3& outC2) noexcept {
    const Vec3 d1 = q1 - p1;
    const Vec3 d2 = q2 - p2;
    const Vec3 r  = p1 - p2;
    const f32 a   = Vec3::dot(d1, d1);
    const f32 e   = Vec3::dot(d2, d2);
    const f32 f   = Vec3::dot(d2, r);
    constexpr f32 kEps = 1.0e-10f;
    f32 s = 0.0f, t = 0.0f;
    if (a <= kEps && e <= kEps) {
        outC1 = p1;
        outC2 = p2;
        return;
    }
    if (a <= kEps) {
        t = std::clamp(f / e, 0.0f, 1.0f);
    } else {
        const f32 c = Vec3::dot(d1, r);
        if (e <= kEps) {
            s = std::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const f32 b     = Vec3::dot(d1, d2);
            const f32 denom = a * e - b * b;
            s = denom > kEps * a * e ? std::clamp((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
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
    outC1 = p1 + d1 * s;
    outC2 = p2 + d2 * t;
}

void placeBox(Polytope& out, const Vec3& position, const Quat& rotation, const Vec3& halfExtents) noexcept {
    const Mat3 r   = Mat3::fromQuat(rotation);
    const Vec3 ax  = r.column(0) * halfExtents.x;
    const Vec3 ay  = r.column(1) * halfExtents.y;
    const Vec3 az  = r.column(2) * halfExtents.z;
    for (u32 i = 0; i < 8u; ++i) {
        out.vertices[i] = position + ((i & 1u) ? ax : -ax) + ((i & 2u) ? ay : -ay) + ((i & 4u) ? az : -az);
    }
    const Vec3 axes[3]  = {r.column(0), r.column(1), r.column(2)};
    const f32 extent[3] = {halfExtents.x, halfExtents.y, halfExtents.z};
    for (u32 f = 0; f < 6u; ++f) {
        const Vec3 n   = (f & 1u) ? -axes[f / 2u] : axes[f / 2u];
        out.normals[f] = n;
        out.offsets[f] = Vec3::dot(n, position) + extent[f / 2u];
    }
    out.faces        = kBoxFaces;
    out.faceVertices = kBoxFaceVertices;
    out.edges        = kBoxEdges;
    out.vertexCount  = 8u;
    out.faceCount    = 6u;
    out.edgeCount    = 12u;
    out.centre       = position;
}

void placeHull(Polytope& out, const ConvexHull& hull, const Vec3& position, const Quat& rotation) noexcept {
    const Mat3 r    = Mat3::fromQuat(rotation);
    out.vertexCount = static_cast<u32>(std::min(hull.vertices.size(), kMaxHullVertices));
    out.faceCount   = static_cast<u32>(std::min(hull.faces.size(), kMaxHullFaces));
    out.edgeCount   = static_cast<u32>(std::min(hull.edges.size(), kMaxHullEdges));
    for (u32 i = 0; i < out.vertexCount; ++i) {
        out.vertices[i] = position + r * hull.vertices[i];
    }
    for (u32 f = 0; f < out.faceCount; ++f) {
        const Vec3 n   = r * hull.faces[f].normal;
        out.normals[f] = n;
        out.offsets[f] = hull.faces[f].offset + Vec3::dot(n, position);
    }
    out.faces        = hull.faces.data();
    out.faceVertices = hull.faceVertices.data();
    out.edges        = hull.edges.data();
    out.centre       = position;
}

bool place(Polytope& out, const Collider& collider, const Vec3& position, const Quat& rotation) noexcept {
    if (collider.type == ColliderType::Box) {
        placeBox(out, position, rotation, collider.halfExtents);
        return true;
    }
    if (const ConvexHull* hull = CollisionShapes::hull(collider)) {
        placeHull(out, *hull, position, rotation);
        return true;
    }
    return false;
}

SpatialQuery::ClosestPoints closestSegment(const Polytope& p, const Vec3& a, const Vec3& b) noexcept {
    SpatialQuery::ClosestPoints out{};
    const Vec3 d       = b - a;
    const bool isPoint = d.lengthSquared() <= 1.0e-14f;

    // Does the segment enter the polyhedron? Clipped by every face plane.
    f32 tEnter = 0.0f, tExit = 1.0f;
    bool inside = true;
    for (u32 f = 0; f < p.faceCount && inside; ++f) {
        const f32 dist  = Vec3::dot(p.normals[f], a) - p.offsets[f];
        const f32 denom = isPoint ? 0.0f : Vec3::dot(p.normals[f], d);
        if (std::fabs(denom) < 1.0e-12f) {
            inside = dist <= 0.0f;
        } else {
            const f32 t = -dist / denom;
            if (denom < 0.0f) {
                tEnter = std::max(tEnter, t);
            } else {
                tExit = std::min(tExit, t);
            }
            inside = tEnter <= tExit;
        }
    }
    if (inside) {
        out.onSegment = a + d * (0.5f * (tEnter + tExit));
        out.onBody    = out.onSegment;
        out.distance  = 0.0f;
        return out; // normalValid stays false: there is no closest feature
    }

    f32 bestSq = std::numeric_limits<f32>::infinity();
    for (u32 e = 0; e < p.edgeCount; ++e) {
        Vec3 onSegment{}, onEdge{};
        closestSegmentSegment(a, b, p.vertices[p.edges[e].v0], p.vertices[p.edges[e].v1], onSegment, onEdge);
        const f32 sq = (onSegment - onEdge).lengthSquared();
        if (sq < bestSq) {
            bestSq        = sq;
            out.onSegment = onSegment;
            out.onBody    = onEdge;
        }
    }
    // An end of the segment straight over the inside of a face.
    const Vec3 ends[2] = {a, b};
    for (u32 k = 0; k < (isPoint ? 1u : 2u); ++k) {
        for (u32 f = 0; f < p.faceCount; ++f) {
            const f32 s = Vec3::dot(p.normals[f], ends[k]) - p.offsets[f];
            if (s <= 0.0f || s * s >= bestSq) {
                continue;
            }
            const Vec3 q = ends[k] - p.normals[f] * s;
            if (insideFace(p, f, q, 0.0f)) {
                bestSq        = s * s;
                out.onSegment = ends[k];
                out.onBody    = q;
            }
        }
    }
    out.distance = std::sqrt(bestSq);
    if (out.distance > 1.0e-7f) {
        out.normal      = (out.onSegment - out.onBody) / out.distance;
        out.normalValid = true;
    }
    return out;
}

bool overlap(const Polytope& a, const Polytope& b) noexcept {
    return queryFaces(a, b).separation <= 0.0f && queryFaces(b, a).separation <= 0.0f && queryEdges(a, b).separation <= 0.0f;
}

bool raycast(const Polytope& p, const Vec3& origin, const Vec3& direction, f32 maxDistance, f32& outDistance, Vec3& outNormal) noexcept {
    f32 tEnter = 0.0f, tExit = maxDistance;
    Vec3 normal = -direction;
    for (u32 f = 0; f < p.faceCount; ++f) {
        const f32 dist  = Vec3::dot(p.normals[f], origin) - p.offsets[f];
        const f32 denom = Vec3::dot(p.normals[f], direction);
        if (std::fabs(denom) < 1.0e-9f) {
            if (dist > 0.0f) {
                return false; // parallel to the face and outside it
            }
            continue;
        }
        const f32 t = -dist / denom;
        if (denom < 0.0f) {
            if (t > tEnter) {
                tEnter = t;
                normal = p.normals[f];
            }
        } else {
            tExit = std::min(tExit, t);
        }
        if (tEnter > tExit) {
            return false;
        }
    }
    outDistance = tEnter;
    outNormal   = normal;
    return true;
}

bool collide(const Polytope& a, const Polytope& b, ContactManifold& out) noexcept {
    const FaceQuery faceA = queryFaces(a, b);
    if (faceA.separation > 0.0f) {
        return false;
    }
    const FaceQuery faceB = queryFaces(b, a);
    if (faceB.separation > 0.0f) {
        return false;
    }
    const EdgeQuery edge = queryEdges(a, b);
    if (edge.found && edge.separation > 0.0f) {
        return false;
    }
    out.pointCount = 0;
    // Faces are preferred to edges and one face to the other by a margin: a
    // contact that hesitates between two features does not come to rest.
    const f32 bestFace = std::max(faceA.separation, faceB.separation);
    if (edge.found && edge.separation > kRelativeEdge * bestFace + kAbsoluteBias) {
        const HullEdge& ea = a.edges[edge.edgeA];
        const HullEdge& eb = b.edges[edge.edgeB];
        Vec3 onA{}, onB{};
        closestSegmentSegment(a.vertices[ea.v0], a.vertices[ea.v1], b.vertices[eb.v0], b.vertices[eb.v1], onA, onB);
        out.normal = edge.normal; // away from a's centre: towards b
        out.addPoint((onA + onB) * 0.5f, -edge.separation);
        return true;
    }
    if (faceB.separation > kRelativeFace * faceA.separation + kAbsoluteBias) {
        clipFaceContact(b, faceB.face, a, out);
        out.normal = -out.normal; // written out of b: towards a
    } else {
        clipFaceContact(a, faceA.face, b, out);
    }
    return out.pointCount > 0u;
}

bool collideCapsule(const Vec3& a, const Vec3& b, f32 radius, const Polytope& p, ContactManifold& out) noexcept {
    const SpatialQuery::ClosestPoints closest = closestSegment(p, a, b);
    Vec3 n{};            // out of the polyhedron, towards the capsule
    f32 separation = 0;  // of the capsule's axis from the polyhedron; negative inside
    Vec3 onAxis{};
    if (closest.distance > 0.0f && closest.normalValid) {
        if (closest.distance >= radius) {
            return false;
        }
        n          = closest.normal;
        separation = closest.distance;
        onAxis     = closest.onSegment;
    } else {
        f32 depth = 0.0f;
        segmentPenetration(p, a, b, n, depth);
        separation   = -depth;
        const f32 da = Vec3::dot(n, a), db = Vec3::dot(n, b);
        onAxis       = std::fabs(da - db) < 1.0e-4f ? (a + b) * 0.5f : (da < db ? a : b);
    }
    out.pointCount = 0;

    // Lying on a face: the part of the axis over the face, by its two ends.
    const Vec3 d = b - a;
    if (d.lengthSquared() > 1.0e-10f) {
        u32 face  = 0;
        f32 align = -1.0f;
        for (u32 f = 0; f < p.faceCount; ++f) {
            const f32 dot = Vec3::dot(p.normals[f], n);
            if (dot > align) {
                align = dot;
                face  = f;
            }
        }
        if (align > 0.966f) { // within 15 degrees of the face's normal
            const Vec3& nf    = p.normals[face];
            const HullFace& f = p.faces[face];
            f32 t0 = 0.0f, t1 = 1.0f;
            for (u32 e = 0; e < f.count && t0 < t1; ++e) {
                const Vec3 v0     = faceVertex(p, f, e);
                const Vec3 v1     = faceVertex(p, f, e + 1u);
                const Vec3 planeN = Vec3::cross(v1 - v0, nf);
                const f32 da      = Vec3::dot(planeN, a - v0);
                const f32 db      = Vec3::dot(planeN, b - v0);
                if (da > 0.0f && db > 0.0f) {
                    t0 = 1.0f;
                    t1 = 0.0f; // wholly outside this edge
                } else if (da > 0.0f) {
                    t0 = std::max(t0, da / (da - db));
                } else if (db > 0.0f) {
                    t1 = std::min(t1, da / (da - db));
                }
            }
            if (t1 - t0 > 1.0e-3f) {
                for (const f32 t : {t0, t1}) {
                    const Vec3 point = a + d * t;
                    const f32 s      = Vec3::dot(nf, point) - p.offsets[face];
                    if (radius - s > 0.0f) {
                        out.addPoint(point - nf * (0.5f * (radius + s)), radius - s);
                    }
                }
                if (out.pointCount == 2u) {
                    out.normal = -nf;
                    return true;
                }
                out.pointCount = 0; // one end only: the single closest point describes it better
            }
        }
    }
    const Vec3 onCapsule = onAxis - n * radius;
    const Vec3 onPolytope = onAxis - n * separation;
    out.normal = -n;
    out.addPoint((onCapsule + onPolytope) * 0.5f, radius - separation);
    return true;
}

} // namespace agi::convex
