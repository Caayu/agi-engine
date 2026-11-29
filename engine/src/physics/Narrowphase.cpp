#include "agi/physics/Narrowphase.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <array>
#include <atomic>
#include <span>

namespace agi::Narrowphase {

namespace {

void buildTangentBasis(const math::Vec3& normal, math::Vec3& outT1, math::Vec3& outT2) noexcept {
    if (std::fabs(normal.x) >= 0.57735f) {
        outT1 = math::Vec3{normal.y, -normal.x, 0.0f}.normalized();
    } else {
        outT1 = math::Vec3{0.0f, normal.z, -normal.y}.normalized();
    }
    outT2 = math::Vec3::cross(normal, outT1).normalized();
}

[[nodiscard]] f32 getAxisComponent(const math::Vec3& v, usize idx) noexcept {
    if (idx == 0) return v.x;
    if (idx == 1) return v.y;
    return v.z;
}

void setAxisComponent(math::Vec3& v, usize idx, f32 val) noexcept {
    if (idx == 0) v.x = val;
    else if (idx == 1) v.y = val;
    else v.z = val;
}

[[nodiscard]] f32 projectObbRadius(
    const std::array<math::Vec3, 3>& axes,
    const math::Vec3& halfExtents,
    const math::Vec3& axis) noexcept {

    return halfExtents.x * std::fabs(math::Vec3::dot(axes[0], axis)) +
           halfExtents.y * std::fabs(math::Vec3::dot(axes[1], axis)) +
           halfExtents.z * std::fabs(math::Vec3::dot(axes[2], axis));
}

// ---------------------------------------------------------------------------
// Bounded clipping scratch (v0.3, D04). Replaces six heap vectors per
// face-face box contact with fixed stack storage.
//
// Capacity proof (independent of convexity and of floating-point rounding):
// one Sutherland-Hodgman pass emits, per input edge (a -> b), b when b is
// inside, plus one intersection when the inside flag changes. So
// out = I + C, where I = inside vertices and C = sign changes around the
// cycle. Every outside run is bounded by two changes and there are at most
// min(I, O) runs, so C <= 2 min(I, O) with I + O = n, giving
// out <= n + floor(n / 2). Starting from the 4-vertex incident face, the four
// side planes give 4 -> 6 -> 9 -> 13 -> 19 vertices at most. NaN distances
// compare as outside and obey the same count. Overflow is therefore
// unreachable; the guard below still refuses (and counts) instead of writing
// out of bounds or truncating silently.
// ---------------------------------------------------------------------------
[[nodiscard]] constexpr usize clipOutputBound(usize n) noexcept { return n + n / 2u; }
constexpr usize kMaxClipVertices = clipOutputBound(clipOutputBound(clipOutputBound(clipOutputBound(4u))));
static_assert(kMaxClipVertices == 19u, "4 incident vertices clipped by 4 side planes");

std::atomic<u64> g_clipCapacityOverflows{0};

struct ClipPolygon {
    std::array<math::Vec3, kMaxClipVertices> v{};
    usize count{0};

    [[nodiscard]] bool push(const math::Vec3& p) noexcept {
        if (count >= kMaxClipVertices) {
            g_clipCapacityOverflows.fetch_add(1u, std::memory_order_relaxed);
            return false;
        }
        v[count++] = p;
        return true;
    }
};

// Clips a convex 3D polygon against half-space: dot(p - planeOrigin, planeNormal) <= maxExtent.
// Same arithmetic and vertex order as the v0.2 std::vector version. Returns
// false only on the (unreachable) capacity guard.
[[nodiscard]] bool clipPolygonAgainstPlane(
    const ClipPolygon& poly,
    ClipPolygon& out,
    const math::Vec3& planeOrigin,
    const math::Vec3& planeNormal,
    f32 maxExtent) noexcept {

    out.count = 0;
    if (poly.count == 0) {
        return true;
    }

    // Each vertex distance is evaluated once and carried to the next edge: dB
    // of edge (i -> i+1) is the same expression, on the same inputs, as dA of
    // edge (i+1 -> i+2), so the values are bit-identical to recomputing them.
    // The wrap-around index is a compare instead of a 64-bit division.
    const usize count = poly.count;
    const f32 dFirst  = math::Vec3::dot(poly.v[0] - planeOrigin, planeNormal) - maxExtent;
    f32 dA            = dFirst;
    bool ok = true;
    for (usize i = 0; i < count; ++i) {
        const usize next    = (i + 1u == count) ? 0u : i + 1u;
        const math::Vec3& a = poly.v[i];
        const math::Vec3& b = poly.v[next];
        const f32 dB = (next == 0u) ? dFirst : math::Vec3::dot(b - planeOrigin, planeNormal) - maxExtent;

        const bool aInside = (dA <= 0.0f);
        const bool bInside = (dB <= 0.0f);

        if (aInside && bInside) {
            ok &= out.push(b);
        } else if (aInside && !bInside) {
            const f32 denom = dA - dB;
            const f32 t     = (std::fabs(denom) > 1.0e-7f) ? (dA / denom) : 0.0f;
            ok &= out.push(math::lerp(a, b, t));
        } else if (!aInside && bInside) {
            const f32 denom = dA - dB;
            const f32 t     = (std::fabs(denom) > 1.0e-7f) ? (dA / denom) : 0.0f;
            ok &= out.push(math::lerp(a, b, t));
            ok &= out.push(b);
        }
        dA = dB;
    }

    return ok;
}

struct CandidateContact {
    math::Vec3 pos{};
    f32        penetration{0.0f};
};

// Reduces >4 manifold points down to 4 maximally spread support points (PhysX/Bullet style)
void reduceContactsToFour(std::span<const CandidateContact> candidates, ContactManifold& manifold) noexcept {
    if (candidates.size() <= ContactManifold::kMaxPoints) {
        for (const auto& c : candidates) {
            manifold.addPoint(c.pos, c.penetration);
        }
        return;
    }

    // 1. Deepest penetration point
    usize idx0 = 0;
    for (usize i = 1; i < candidates.size(); ++i) {
        if (candidates[i].penetration > candidates[idx0].penetration) {
            idx0 = i;
        }
    }

    // 2. Point furthest from idx0
    usize idx1   = idx0;
    f32 maxDistSq = -1.0f;
    for (usize i = 0; i < candidates.size(); ++i) {
        const f32 dSq = (candidates[i].pos - candidates[idx0].pos).lengthSquared();
        if (dSq > maxDistSq) {
            maxDistSq = dSq;
            idx1      = i;
        }
    }

    // 3. Point maximizing triangle area with (idx0, idx1)
    usize idx2  = idx0;
    f32 maxArea = -1.0f;
    const math::Vec3 edge01 = candidates[idx1].pos - candidates[idx0].pos;
    for (usize i = 0; i < candidates.size(); ++i) {
        if (i == idx0 || i == idx1) continue;
        const f32 areaSq = math::Vec3::cross(edge01, candidates[i].pos - candidates[idx0].pos).lengthSquared();
        if (areaSq > maxArea) {
            maxArea = areaSq;
            idx2    = i;
        }
    }

    // 4. Point maximizing distance from centroid/triangle vertices
    usize idx3    = idx0;
    f32 maxSpread = -1.0f;
    for (usize i = 0; i < candidates.size(); ++i) {
        if (i == idx0 || i == idx1 || i == idx2) continue;
        const f32 d0 = (candidates[i].pos - candidates[idx0].pos).lengthSquared();
        const f32 d1 = (candidates[i].pos - candidates[idx1].pos).lengthSquared();
        const f32 d2 = (candidates[i].pos - candidates[idx2].pos).lengthSquared();
        const f32 minVertexDist = std::min({d0, d1, d2});
        if (minVertexDist > maxSpread) {
            maxSpread = minVertexDist;
            idx3      = i;
        }
    }

    manifold.addPoint(candidates[idx0].pos, candidates[idx0].penetration);
    if (idx1 != idx0) manifold.addPoint(candidates[idx1].pos, candidates[idx1].penetration);
    if (idx2 != idx0 && idx2 != idx1) manifold.addPoint(candidates[idx2].pos, candidates[idx2].penetration);
    if (idx3 != idx0 && idx3 != idx1 && idx3 != idx2) manifold.addPoint(candidates[idx3].pos, candidates[idx3].penetration);
}

void closestPointsSegmentSegment(
    const math::Vec3& p1,
    const math::Vec3& q1,
    const math::Vec3& p2,
    const math::Vec3& q2,
    math::Vec3& outC1,
    math::Vec3& outC2) noexcept {

    const math::Vec3 d1 = q1 - p1;
    const math::Vec3 d2 = q2 - p2;
    const math::Vec3 r  = p1 - p2;
    const f32 a         = math::Vec3::dot(d1, d1);
    const f32 e         = math::Vec3::dot(d2, d2);
    const f32 f         = math::Vec3::dot(d2, r);

    f32 s = 0.0f;
    f32 t = 0.0f;

    if (a <= 1.0e-6f && e <= 1.0e-6f) {
        outC1 = p1;
        outC2 = p2;
        return;
    }
    if (a <= 1.0e-6f) {
        s = 0.0f;
        t = math::clamp(f / e, 0.0f, 1.0f);
    } else {
        const f32 c = math::Vec3::dot(d1, r);
        if (e <= 1.0e-6f) {
            t = 0.0f;
            s = math::clamp(-c / a, 0.0f, 1.0f);
        } else {
            const f32 b     = math::Vec3::dot(d1, d2);
            const f32 denom = a * e - b * b;
            if (denom != 0.0f) {
                s = math::clamp((b * f - c * e) / denom, 0.0f, 1.0f);
            } else {
                s = 0.0f;
            }
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = math::clamp(-c / a, 0.0f, 1.0f);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = math::clamp((b - c) / a, 0.0f, 1.0f);
            }
        }
    }

    outC1 = p1 + d1 * s;
    outC2 = p2 + d2 * t;
}

bool collideSphereSphere(
    const RigidBody& a,
    const RigidBody& b,
    ContactManifold& outManifold) noexcept {

    const f32 rA        = a.collider.radius;
    const f32 rB        = b.collider.radius;
    const f32 radiusSum = rA + rB;
    const math::Vec3 d  = b.position - a.position;
    const f32 distSq    = d.lengthSquared();

    if (distSq >= radiusSum * radiusSum) {
        return false;
    }

    const f32 dist              = std::sqrt(distSq);
    const math::Vec3 normal     = (dist > 1.0e-6f) ? (d / dist) : math::Vec3::up();
    const f32 penetration       = radiusSum - dist;
    const math::Vec3 contactPos = a.position + normal * (rA - 0.5f * penetration);

    outManifold.normal = normal;
    outManifold.addPoint(contactPos, penetration);
    return true;
}

// Sphere (A) vs OBB (B), normal points A -> B
bool collideSphereBox(
    const RigidBody& sphereBody,
    const RigidBody& boxBody,
    ContactManifold& outManifold) noexcept {

    const f32 radius         = sphereBody.collider.radius;
    const math::Vec3 halfExt = boxBody.collider.halfExtents;
    const math::Mat3 rotB    = math::Mat3::fromQuat(boxBody.rotation);
    const math::Mat3 invRotB = rotB.transpose();

    const math::Vec3 localCenter = invRotB * (sphereBody.position - boxBody.position);
    math::Vec3 closestLocal{
        math::clamp(localCenter.x, -halfExt.x, halfExt.x),
        math::clamp(localCenter.y, -halfExt.y, halfExt.y),
        math::clamp(localCenter.z, -halfExt.z, halfExt.z)
    };

    const math::Vec3 diffLocal = localCenter - closestLocal; // Points B -> A in local space
    const f32 distSq           = diffLocal.lengthSquared();

    if (distSq > 1.0e-8f) {
        if (distSq >= radius * radius) {
            return false;
        }
        const f32 dist               = std::sqrt(distSq);
        const math::Vec3 localNormal = -(diffLocal / dist); // Points A -> B
        const math::Vec3 worldNormal = (rotB * localNormal).normalized();
        const math::Vec3 closestWorld = boxBody.position + rotB * closestLocal;

        outManifold.normal = worldNormal;
        outManifold.addPoint(closestWorld, radius - dist);
        return true;
    }

    // Sphere center is inside the OBB: find shallowest exit face
    const f32 dx = halfExt.x - std::fabs(localCenter.x);
    const f32 dy = halfExt.y - std::fabs(localCenter.y);
    const f32 dz = halfExt.z - std::fabs(localCenter.z);

    math::Vec3 localNormalBtoA{0.0f, 1.0f, 0.0f};
    f32 faceDist = dy;

    if (dx <= dy && dx <= dz) {
        faceDist        = dx;
        const f32 signX = (localCenter.x >= 0.0f) ? 1.0f : -1.0f;
        localNormalBtoA = {signX, 0.0f, 0.0f};
        closestLocal.x  = signX * halfExt.x;
    } else if (dy <= dx && dy <= dz) {
        faceDist        = dy;
        const f32 signY = (localCenter.y >= 0.0f) ? 1.0f : -1.0f;
        localNormalBtoA = {0.0f, signY, 0.0f};
        closestLocal.y  = signY * halfExt.y;
    } else {
        faceDist        = dz;
        const f32 signZ = (localCenter.z >= 0.0f) ? 1.0f : -1.0f;
        localNormalBtoA = {0.0f, 0.0f, signZ};
        closestLocal.z  = signZ * halfExt.z;
    }

    const math::Vec3 worldNormal  = (rotB * (-localNormalBtoA)).normalized(); // A -> B
    const math::Vec3 closestWorld = boxBody.position + rotB * closestLocal;

    outManifold.normal = worldNormal;
    outManifold.addPoint(closestWorld, radius + faceDist);
    return true;
}

// Unit direction a body is held up along: against its own gravity, or the
// world's when it has none of its own (weightless bodies are still pushed
// along floors). Zero when there is no gravity at all. Dividing by the length
// (not multiplying by its inverse) gives exactly (0, 1, 0) for any gravity
// along -Y, so the seam guard's comparisons are those of v0.2 to v0.6.5.
[[nodiscard]] math::Vec3 supportUp(const RigidBody& body, const math::Vec3& worldGravity) noexcept {
    math::Vec3 g = body.effectiveGravity(worldGravity);
    f32 length   = g.length();
    if (!(length > 1.0e-6f)) {
        g      = worldGravity;
        length = g.length();
        if (!(length > 1.0e-6f)) {
            return math::Vec3::zero();
        }
    }
    return -(g / length);
}

bool collideBoxBox(
    const RigidBody& a,
    const RigidBody& b,
    const math::Vec3& worldGravity,
    ContactManifold& outManifold) noexcept {

    const math::Mat3 rotA = math::Mat3::fromQuat(a.rotation);
    const math::Mat3 rotB = math::Mat3::fromQuat(b.rotation);

    const std::array<math::Vec3, 3> uA = {rotA.column(0), rotA.column(1), rotA.column(2)};
    const std::array<math::Vec3, 3> uB = {rotB.column(0), rotB.column(1), rotB.column(2)};
    const math::Vec3 eA                = a.collider.halfExtents;
    const math::Vec3 eB                = b.collider.halfExtents;
    const math::Vec3 d                 = b.position - a.position;

    enum class AxisCategory { FaceA, FaceB, EdgeEdge };

    // Separating-axis test. Arithmetic, operand order and comparisons are those
    // of the v0.2 implementation, so every penetration and the selected axis
    // are bit-identical (golden hashes). What changed is the amount of work:
    //   - The v0.2 code negated the axis when dot(d, axis) < 0 before
    //     projecting. Negation is exact, |dot(u, -n)| == |dot(u, n)| and
    //     |dot(d, -n)| == |dot(d, n)|, so the projections use the axis as is and
    //     the sign is applied only to the axis that wins. This removes a
    //     data-dependent branch and a second dot(d, axis) per axis.
    //   - dot(uA[i], uB[j]) is needed by the face tests of both boxes; the
    //     products commute and are added in the same x, y, z order, so one
    //     evaluation serves both.
    //   - The seam guard reuses the face penetrations instead of projecting
    //     the static box axes again.
    // Slot numbering: 0..2 face of A, 3..5 face of B, 6 + 3 i + j edge pair.
    f32  dotAB[3][3];   // dotAB[i][j] = dot(uB[j], uA[i]) == dot(uA[i], uB[j])
    f32  facePen[6];
    bool faceFlip[6];

    for (usize i = 0; i < 3; ++i) {
        const math::Vec3& axis = uA[i];
        const f32 s = math::Vec3::dot(d, axis);
        dotAB[i][0] = math::Vec3::dot(uB[0], axis);
        dotAB[i][1] = math::Vec3::dot(uB[1], axis);
        dotAB[i][2] = math::Vec3::dot(uB[2], axis);
        const f32 rA  = projectObbRadius(uA, eA, axis);
        const f32 rB  = eB.x * std::fabs(dotAB[i][0]) + eB.y * std::fabs(dotAB[i][1]) + eB.z * std::fabs(dotAB[i][2]);
        const f32 pen = (rA + rB) - std::fabs(s);
        if (pen <= 0.0f) {
            return false;
        }
        facePen[i]  = pen;
        faceFlip[i] = (s < 0.0f);
    }
    for (usize j = 0; j < 3; ++j) {
        const math::Vec3& axis = uB[j];
        const f32 s   = math::Vec3::dot(d, axis);
        const f32 rA  = eA.x * std::fabs(dotAB[0][j]) + eA.y * std::fabs(dotAB[1][j]) + eA.z * std::fabs(dotAB[2][j]);
        const f32 rB  = projectObbRadius(uB, eB, axis);
        const f32 pen = (rA + rB) - std::fabs(s);
        if (pen <= 0.0f) {
            return false;
        }
        facePen[3u + j]  = pen;
        faceFlip[3u + j] = (s < 0.0f);
    }

    constexpr usize kNoSlot = 15;
    usize bestSlot = kNoSlot;
    f32   bestPen  = std::numeric_limits<f32>::max();
    for (usize slot = 0; slot < 6; ++slot) {
        if (facePen[slot] < bestPen) {
            bestPen  = facePen[slot];
            bestSlot = slot;
        }
    }
    // Face axis of a slot, oriented from A towards B (the v0.2 "axis").
    const auto faceAxis = [&](usize slot) noexcept -> math::Vec3 {
        const math::Vec3& n = (slot < 3u) ? uA[slot] : uB[slot - 3u];
        return faceFlip[slot] ? -n : n;
    };

    // Internal-edge / coplanar-seam guard:
    // When a dynamic box slides onto a flush static tile seam, both the overlap along the
    // ground and the one into it are tiny (< 1.5 cm). Prefer the normal that supports the
    // moving box so sliding never snags on seams. "Supports" is against the moving box's
    // own gravity (v0.6.6): a wall or a ceiling is ground to a body that falls towards it.
    if ((a.type == BodyType::Static) != (b.type == BodyType::Static) && bestPen < 0.015f) {
        const bool aIsStatic  = (a.type == BodyType::Static);
        const math::Vec3 up   = supportUp(aIsStatic ? b : a, worldGravity);
        const f32 bestY       = (bestSlot == kNoSlot) ? 1.0f : math::Vec3::dot(faceAxis(bestSlot), up);
        const f32 supportUpY  = aIsStatic ? bestY : (-bestY);
        if (supportUpY < 0.5f) {
            for (usize i = 0; i < 3; ++i) {
                const usize slot            = aIsStatic ? i : (3u + i);
                const f32 axisY             = math::Vec3::dot(faceAxis(slot), up);
                const f32 candidateSupportY = aIsStatic ? axisY : (-axisY);
                if (candidateSupportY > 0.85f) {
                    const f32 pen = facePen[slot];
                    if (pen > 0.0f && pen < 0.015f) {
                        bestPen  = pen;
                        bestSlot = slot;
                        break;
                    }
                }
            }
        }
    }

    const f32 bestFacePen = bestPen;

    // 9 Edge-Edge cross axes
    math::Vec3 edgeAxis{};     // unit axis of the selected edge pair, before orientation
    bool       edgeFlip = false;
    for (usize i = 0; i < 3; ++i) {
        for (usize j = 0; j < 3; ++j) {
            const math::Vec3 raw = math::Vec3::cross(uA[i], uB[j]);
            if (raw.lengthSquared() < 1.0e-5f) {
                continue; // Parallel edges already handled by face axes
            }
            const math::Vec3 axis = raw.normalized();
            const f32 s   = math::Vec3::dot(d, axis);
            const f32 rA  = projectObbRadius(uA, eA, axis);
            const f32 rB  = projectObbRadius(uB, eB, axis);
            const f32 pen = (rA + rB) - std::fabs(s);
            if (pen <= 0.0f) {
                return false;
            }
            // Slight bias favoring face manifolds to prevent edge-face oscillation on resting boxes
            if (pen * 1.03f + 0.002f < bestFacePen && pen < bestPen) {
                bestPen  = pen;
                bestSlot = 6u + i * 3u + j;
                edgeAxis = axis;
                edgeFlip = (s < 0.0f);
            }
        }
    }

    AxisCategory bestCategory = AxisCategory::FaceA;
    usize        bestIndexA   = 0;
    usize        bestIndexB   = 0;
    math::Vec3   bestAxis     = math::Vec3::up(); // kept when no axis qualifies (non-finite input)
    if (bestSlot >= 6u && bestSlot != kNoSlot) {
        bestCategory = AxisCategory::EdgeEdge;
        bestIndexA   = (bestSlot - 6u) / 3u;
        bestIndexB   = (bestSlot - 6u) % 3u;
        bestAxis     = edgeFlip ? -edgeAxis : edgeAxis;
    } else if (bestSlot != kNoSlot) {
        bestCategory = (bestSlot < 3u) ? AxisCategory::FaceA : AxisCategory::FaceB;
        bestIndexA   = (bestSlot < 3u) ? bestSlot : (bestSlot - 3u);
        bestIndexB   = bestIndexA;
        bestAxis     = faceAxis(bestSlot);
    }

    outManifold.normal = bestAxis;

    if (bestCategory == AxisCategory::EdgeEdge) {
        // Compute support edges on A (+bestAxis) and B (-bestAxis)
        math::Vec3 midA = a.position;
        for (usize k = 0; k < 3; ++k) {
            if (k == bestIndexA) continue;
            const f32 sign = (math::Vec3::dot(uA[k], bestAxis) >= 0.0f) ? 1.0f : -1.0f;
            midA += uA[k] * (sign * getAxisComponent(eA, k));
        }
        const math::Vec3 halfEdgeA = uA[bestIndexA] * getAxisComponent(eA, bestIndexA);

        math::Vec3 midB = b.position;
        for (usize k = 0; k < 3; ++k) {
            if (k == bestIndexB) continue;
            const f32 sign = (math::Vec3::dot(uB[k], -bestAxis) >= 0.0f) ? 1.0f : -1.0f;
            midB += uB[k] * (sign * getAxisComponent(eB, k));
        }
        const math::Vec3 halfEdgeB = uB[bestIndexB] * getAxisComponent(eB, bestIndexB);

        math::Vec3 cA{}, cB{};
        closestPointsSegmentSegment(
            midA - halfEdgeA, midA + halfEdgeA,
            midB - halfEdgeB, midB + halfEdgeB,
            cA, cB
        );

        outManifold.addPoint((cA + cB) * 0.5f, bestPen);
        return true;
    }

    // Face-Face Clipping (Sutherland-Hodgman)
    const bool refIsA            = (bestCategory == AxisCategory::FaceA);
    const math::Vec3& posRef     = refIsA ? a.position : b.position;
    const math::Vec3& posInc     = refIsA ? b.position : a.position;
    const auto& uRef             = refIsA ? uA : uB;
    const auto& uInc             = refIsA ? uB : uA;
    const math::Vec3& eRef       = refIsA ? eA : eB;
    const math::Vec3& eInc       = refIsA ? eB : eA;
    const usize refAxisIdx       = refIsA ? bestIndexA : bestIndexB;
    const math::Vec3 refOutward  = refIsA ? bestAxis : (-bestAxis);

    const f32 refSign            = (math::Vec3::dot(uRef[refAxisIdx], refOutward) >= 0.0f) ? 1.0f : -1.0f;
    const math::Vec3 refNormal   = uRef[refAxisIdx] * refSign;
    const math::Vec3 refCenter   = posRef + refNormal * getAxisComponent(eRef, refAxisIdx);

    const usize side1            = (refAxisIdx + 1u) % 3u;
    const usize side2            = (refAxisIdx + 2u) % 3u;
    const f32 extSide1           = getAxisComponent(eRef, side1);
    const f32 extSide2           = getAxisComponent(eRef, side2);

    // Find incident face most anti-parallel to refNormal
    usize incAxisIdx = 0;
    f32 minDot       = std::numeric_limits<f32>::max();
    f32 incSign      = 1.0f;
    for (usize i = 0; i < 3; ++i) {
        const f32 dPos = math::Vec3::dot(uInc[i], refNormal);
        if (dPos < minDot) {
            minDot     = dPos;
            incAxisIdx = i;
            incSign    = 1.0f;
        }
        if (-dPos < minDot) {
            minDot     = -dPos;
            incAxisIdx = i;
            incSign    = -1.0f;
        }
    }

    const usize incS1            = (incAxisIdx + 1u) % 3u;
    const usize incS2            = (incAxisIdx + 2u) % 3u;
    const math::Vec3 incCenter   = posInc + uInc[incAxisIdx] * (incSign * getAxisComponent(eInc, incAxisIdx));
    const math::Vec3 span1       = uInc[incS1] * getAxisComponent(eInc, incS1);
    const math::Vec3 span2       = uInc[incS2] * getAxisComponent(eInc, incS2);

    // Ping-pong between two bounded buffers (2 x 19 x 12 B on the stack).
    ClipPolygon polyA{};
    ClipPolygon polyB{};
    polyA.v[0]  = incCenter - span1 - span2;
    polyA.v[1]  = incCenter + span1 - span2;
    polyA.v[2]  = incCenter + span1 + span2;
    polyA.v[3]  = incCenter - span1 + span2;
    polyA.count = 4;

    bool clipOk = clipPolygonAgainstPlane(polyA, polyB, refCenter,  uRef[side1], extSide1);
    clipOk &= clipPolygonAgainstPlane(polyB, polyA, refCenter, -uRef[side1], extSide1);
    clipOk &= clipPolygonAgainstPlane(polyA, polyB, refCenter,  uRef[side2], extSide2);
    clipOk &= clipPolygonAgainstPlane(polyB, polyA, refCenter, -uRef[side2], extSide2);
    if (!clipOk) {
        // Unreachable by the bound above; refuse the manifold (counted) rather
        // than solve with a truncated polygon.
        outManifold.pointCount = 0;
        return false;
    }
    const ClipPolygon& poly = polyA;

    // At most poly.count candidates survive, so the same bound applies.
    std::array<CandidateContact, kMaxClipVertices> surviving{};
    usize survivingCount = 0;

    for (usize vi = 0; vi < poly.count; ++vi) {
        const math::Vec3& v = poly.v[vi];
        const f32 depth = math::Vec3::dot(refCenter - v, refNormal);
        if (depth >= -0.005f) {
            const f32 clampedPen = std::max(depth, 0.0f);
            // Deduplicate nearly identical vertices
            bool duplicate = false;
            for (usize k = 0; k < survivingCount; ++k) {
                if ((surviving[k].pos - v).lengthSquared() < 1.0e-5f) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) {
                surviving[survivingCount++] = CandidateContact{
                    v + refNormal * (0.5f * clampedPen),
                    clampedPen
                };
            }
        }
    }

    if (survivingCount == 0) {
        // Fallback single midpoint if numerical grazing clipped all vertices
        outManifold.addPoint(refCenter, bestPen);
    } else {
        reduceContactsToFour(std::span<const CandidateContact>(surviving.data(), survivingCount), outManifold);
    }

    return outManifold.pointCount > 0;
}

} // namespace

bool collide(
    const RigidBody& bodyA,
    const RigidBody& bodyB,
    ContactManifold& outManifold) noexcept {
    return collide(bodyA, bodyB, math::Vec3{0.0f, -9.81f, 0.0f}, outManifold);
}

bool collide(
    const RigidBody& bodyA,
    const RigidBody& bodyB,
    const math::Vec3& worldGravity,
    ContactManifold& outManifold) noexcept {

    outManifold               = detail::kDefaultContactManifold;
    outManifold.materialProps = combineMaterials(bodyA.material, bodyB.material);

    bool hit = false;
    if (bodyA.collider.type == ColliderType::Sphere && bodyB.collider.type == ColliderType::Sphere) {
        hit = collideSphereSphere(bodyA, bodyB, outManifold);
    } else if (bodyA.collider.type == ColliderType::Sphere && bodyB.collider.type == ColliderType::Box) {
        hit = collideSphereBox(bodyA, bodyB, outManifold);
    } else if (bodyA.collider.type == ColliderType::Box && bodyB.collider.type == ColliderType::Sphere) {
        ContactManifold reversed{};
        hit = collideSphereBox(bodyB, bodyA, reversed);
        if (hit) {
            outManifold.normal     = -reversed.normal; // Flip B->A into A->B!
            outManifold.points     = reversed.points;
            outManifold.pointCount = reversed.pointCount;
        }
    } else {
        hit = collideBoxBox(bodyA, bodyB, worldGravity, outManifold);
    }

    if (hit) {
        buildTangentBasis(outManifold.normal, outManifold.tangent1, outManifold.tangent2);
    }
    return hit;
}

bool raycastBody(
    const RigidBody& body,
    const math::Vec3& rayOrigin,
    const math::Vec3& rayDirNormalized,
    f32 maxDistance,
    RaycastHit& outHit) noexcept {

    outHit = RaycastHit{};

    if (body.collider.type == ColliderType::Sphere) {
        const math::Vec3 m = rayOrigin - body.position;
        const f32 b        = math::Vec3::dot(m, rayDirNormalized);
        const f32 c        = math::Vec3::dot(m, m) - body.collider.radius * body.collider.radius;
        if (c > 0.0f && b > 0.0f) {
            return false;
        }
        const f32 discr = b * b - c;
        if (discr < 0.0f) {
            return false;
        }
        f32 t = -b - std::sqrt(discr);
        if (t < 0.0f) {
            t = 0.0f;
        }
        if (t > maxDistance) {
            return false;
        }
        outHit.hit      = true;
        outHit.distance = t;
        outHit.point    = rayOrigin + rayDirNormalized * t;
        outHit.normal   = (outHit.point - body.position).normalized();
        return true;
    }

    // Ray vs OBB (Kay-Kajiya slab intersection in local OBB space)
    const math::Mat3 rot    = math::Mat3::fromQuat(body.rotation);
    const math::Mat3 invRot = rot.transpose();
    const math::Vec3 localO = invRot * (rayOrigin - body.position);
    const math::Vec3 localD = invRot * rayDirNormalized;
    const math::Vec3 ext    = body.collider.halfExtents;

    f32 tMin            = 0.0f;
    f32 tMax            = maxDistance;
    math::Vec3 localN{0.0f, 1.0f, 0.0f};

    for (usize i = 0; i < 3; ++i) {
        const f32 o = getAxisComponent(localO, i);
        const f32 d = getAxisComponent(localD, i);
        const f32 e = getAxisComponent(ext, i);

        if (std::fabs(d) < 1.0e-7f) {
            if (std::fabs(o) > e) {
                return false;
            }
        } else {
            const f32 invD = 1.0f / d;
            f32 t1         = (-e - o) * invD;
            f32 t2         = ( e - o) * invD;
            f32 nSign      = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                nSign = 1.0f;
            }
            if (t1 > tMin) {
                tMin   = t1;
                localN = math::Vec3::zero();
                setAxisComponent(localN, i, nSign);
            }
            tMax = std::min(tMax, t2);
            if (tMin > tMax) {
                return false;
            }
        }
    }

    outHit.hit      = true;
    outHit.distance = tMin;
    outHit.point    = rayOrigin + rayDirNormalized * tMin;
    outHit.normal   = (rot * localN).normalized();
    return true;
}

u64 clipCapacityOverflowCount() noexcept {
    return g_clipCapacityOverflows.load(std::memory_order_relaxed);
}

} // namespace agi::Narrowphase
