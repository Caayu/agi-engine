// Continuous collision by sweeping single bodies (v0.6.6).
//
// The step is discrete: a body is where it is at the start of a substep and
// where its velocity puts it at the end, and what lies between is never
// looked at. PhysicsWorld::stepFixed() answers that with substeps of the
// whole world, sized by the fastest body: correct for what it reaches (16
// substeps) and paid by every body in the world.
//
// A body with RigidBody::sweptCcd is handled here instead, alone. Between
// the velocity solve and the integration of poses, its motion over the
// substep is advanced conservatively against each body it may collide with:
// at any moment the two are some distance apart and cannot close that
// distance faster than their relative speed plus what their spins can add at
// their farthest points, so they are safely moved up to that moment, and
// again, until they touch or the substep is over. Linear and angular motion
// of both bodies count. If what it touches is static or kinematic the body
// gets the impulse of the impact there (restitution and friction of the two
// materials, at the contact the narrowphase finds) and goes on with what is
// left of the substep, up to kMaxImpactsPerSubstep times. If it is dynamic
// the body stays where they touch, with its velocity, and the contact solver
// answers in the next substep (closing of v0.6.6): only the solver knows what
// else holds the other body or touches the two.
//
// What is promised, and what is not. The whole shape is advanced while it is
// apart from the other body. Once the two touch, the contact solver has the
// pair and the distance between them says nothing more, so from then on only
// a sphere at the body's centre (half its inner radius) is swept: the centre
// of a swept body does not cross what it collides with. A long body that
// touches with one end and swings the other through something thin inside
// one step is not caught.
//
// A sweep ends a little inside the other body (a fraction of the solver's
// slop), not a little short of it: the next substep then finds an ordinary
// contact there. Stopping short would leave nothing for the narrowphase to
// see and the body would be stopped at the same place for ever.
//
// Limits, explicit: kMaxAdvanceSteps advances per pair (a pair that needs
// more is stopped where the last safe advance left it, without an impulse)
// and kMaxImpactsPerSubstep impacts per body per substep (after the last one
// the body stays where it touched). In both cases time is lost and nothing is
// passed through. A body is swept only when it would move further than twice
// the solver's slop (or 1 cm) in the substep.

#include "ConvexPolytope.hpp"
#include "agi/physics/Narrowphase.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace agi {

namespace {

using math::Quat;
using math::Vec3;

constexpr u32 kMaxAdvanceSteps      = 24;
constexpr u32 kMaxImpactsPerSubstep = 4;
// As fractions of PhysicsConfig::penetrationSlop: how deep a sweep aims to
// end (so the next substep has a contact) and from where it counts as there.
constexpr f32 kAimDepth   = 0.4f;
constexpr f32 kTouchDepth = 0.2f;
// Touching at the start of the sweep and closing slower than this: the
// contact of this substep (already solved) owns the pair.
constexpr f32 kRestingClosingSpeed = 0.05f;

[[nodiscard]] Quat rotatedBy(Quat q, const Vec3& omega, f32 dt) noexcept {
    if (omega.lengthSquared() <= 1.0e-12f) {
        return q;
    }
    const Quat w{omega.x, omega.y, omega.z, 0.0f};
    const Quat dq = w * q;
    return Quat{q.x + 0.5f * dt * dq.x, q.y + 0.5f * dt * dq.y, q.z + 0.5f * dt * dq.z, q.w + 0.5f * dt * dq.w}.normalized();
}

// Farthest a point of the collider can be from the body's centre.
[[nodiscard]] f32 reachOf(const Collider& collider) noexcept {
    switch (collider.type) {
        case ColliderType::Sphere:   return 0.0f; // turning a sphere moves no surface towards anything
        case ColliderType::Box:      return collider.halfExtents.length();
        case ColliderType::Capsule:  return collider.halfExtents.y;
        case ColliderType::Hull:
        case ColliderType::Compound: return collider.radius;
    }
    return 0.0f;
}

[[nodiscard]] f32 effectiveInvMass(const RigidBody& a, const RigidBody& b, const Vec3& rA, const Vec3& rB, const Vec3& dir) noexcept {
    const Vec3 rnA = Vec3::cross(rA, dir);
    const Vec3 rnB = Vec3::cross(rB, dir);
    const f32 angA = a.hasFiniteMass() ? Vec3::dot(rnA, a.worldInvInertia * rnA) : 0.0f;
    const f32 angB = b.hasFiniteMass() ? Vec3::dot(rnB, b.worldInvInertia * rnB) : 0.0f;
    return (a.hasFiniteMass() ? a.invMass : 0.0f) + (b.hasFiniteMass() ? b.invMass : 0.0f) + angA + angB;
}

void applyImpulseAt(RigidBody& body, const Vec3& impulse, const Vec3& r) noexcept {
    if (!body.hasFiniteMass()) {
        return;
    }
    body.linearVelocity += impulse * body.invMass;
    if (!body.lockRotation) {
        body.angularVelocity += body.worldInvInertia * Vec3::cross(r, impulse);
    }
}

struct Part { // a convex collider with the pose it has in its body
    Collider collider{};
    Vec3     position{};
    Quat     rotation{Quat::identity()};
};

// The convex parts of a body's collider, in the body's space.
[[nodiscard]] u32 partsOf(const RigidBody& body, Part* out) noexcept {
    if (const CompoundShape* compound = CollisionShapes::compound(body.collider)) {
        u32 count = 0;
        for (const CompoundChild& child : compound->children) {
            if (count == kMaxCompoundChildren) break;
            out[count++] = {child.collider, child.position, child.rotation};
        }
        return count;
    }
    if (!body.collider.isConvex()) {
        return 0u; // a compound whose shape is gone
    }
    out[0] = {body.collider, Vec3::zero(), Quat::identity()};
    return 1u;
}

// A body as the sweep sees it: where it is at the start of the stretch being
// swept, and how it moves.
struct Motion {
    Vec3 position{};
    Quat rotation{Quat::identity()};
    Vec3 linear{};
    Vec3 angular{};
    f32  reach{0.0f};
};

struct Advance {
    bool hit{false};
    bool exhausted{false}; // stopped by kMaxAdvanceSteps: where it is, is safe; no touch was found
    f32  time{0.0f};
};

// When, within `duration`, does a part of a first touch a part of b? `core`
// says the part of a is the sphere at its centre: turning does not move it,
// and one that already touches is the solver's business.
[[nodiscard]] Advance advance(const Motion& a, const Part& partA, const Motion& b, const Part& partB, f32 duration, f32 slop,
                              bool core) noexcept {
    Advance out{};
    const f32 spin      = (core ? 0.0f : a.angular.length() * a.reach) + b.angular.length() * b.reach;
    const Vec3 relative = a.linear - b.linear;
    const f32 aim       = -kAimDepth * slop;
    const f32 touch     = -kTouchDepth * slop;
    f32 t = 0.0f;
    for (u32 step = 0; step < kMaxAdvanceSteps; ++step) {
        const Quat rotA = rotatedBy(a.rotation, a.angular, t);
        const Quat rotB = rotatedBy(b.rotation, b.angular, t);
        const Vec3 posA = a.position + a.linear * t;
        const Vec3 posB = b.position + b.linear * t;
        convex::Separation gap{};
        if (!convex::separation(partA.collider, posA + rotA.rotate(partA.position), rotA * partA.rotation,
                                partB.collider, posB + rotB.rotate(partB.position), rotB * partB.rotation, gap)) {
            return out;
        }
        if (gap.distance <= touch) {
            if (step == 0u) {
                // Already touching. Unless the two are driving into each
                // other, this is a contact the solver has just dealt with.
                const Vec3 vA = a.linear + Vec3::cross(a.angular, gap.point - posA);
                const Vec3 vB = b.linear + Vec3::cross(b.angular, gap.point - posB);
                if (core || Vec3::dot(vA - vB, gap.normal) <= kRestingClosingSpeed) {
                    return out;
                }
            }
            out.hit  = true;
            out.time = t;
            return out;
        }
        const f32 closing = Vec3::dot(relative, gap.normal) + spin;
        if (!(closing > 1.0e-5f)) {
            return out; // not getting any closer
        }
        t += (gap.distance - aim) / closing;
        if (!(t < duration)) {
            return out; // the stretch ends first
        }
    }
    out.hit       = true;
    out.exhausted = true;
    out.time      = t;
    return out;
}

} // namespace

// Sweeps every awake dynamic body with sweptCcd that would move further than
// is safe in this substep. Called between the velocity solve and the
// integration of poses; a body that touched something gets the pose from
// which the ordinary integration, with the velocity it has after its
// impacts, lands it where the sweep left it.
void PhysicsWorld::sweepFastBodies(f32 dt) {
    const std::span<RigidBody> bodies = m_bodies.dense();
    const u8* const activity          = m_activity.data();
    m_sweeps.clear();
    m_ccdTouches.clear();
    if (m_jointFilterDirty) {
        rebuildJointFilter();
    }
    const f32 slop = std::max(m_config.penetrationSlop, 1.0e-4f);
    const f32 safe = std::max(2.0f * slop, 0.01f);
    // How far the fastest thing in the world gets in this substep: a body
    // coming the other way is in a swept body's path though it is not there yet.
    f32 othersTravel = 0.0f;
    for (usize i = 0; i < bodies.size(); ++i) {
        if ((activity[i] & 1u) != 0u) {
            const f32 travel = (bodies[i].linearVelocity.length() + bodies[i].angularVelocity.length() * reachOf(bodies[i].collider)) * dt;
            othersTravel     = std::isfinite(travel) ? std::max(othersTravel, travel) : othersTravel;
        }
    }

    for (usize i = 0; i < bodies.size(); ++i) {
        RigidBody& body = bodies[i];
        if (activity[i] != kAwake || !body.sweptCcd || !body.enableCcd) {
            continue;
        }
        const f32 reach  = reachOf(body.collider);
        const f32 travel = (body.linearVelocity.length() + body.angularVelocity.length() * reach) * dt;
        if (!(travel > safe) || !std::isfinite(travel)) {
            continue; // too slow to get past anything the contact solver would not catch
        }
        ++m_stepStats.sweptBodies;

        // Everything it may meet in this substep: around where it is, as far
        // as it can go in any direction (an impact may turn it), what turning
        // can reach, and how far anything else can come towards it meanwhile.
        const AABB here = body.collider.computeWorldAABB(body.position, body.rotation);
        QueryFilter filter{};
        filter.categoryBits = body.filter.categoryBits;
        filter.maskBits     = body.filter.maskBits;
        filter.ignoreBody   = m_bodies.handleAt(i);
        overlapAabb(here.expanded(travel + reach + othersTravel + slop), m_sweepScratch, filter);
        if (m_sweepScratch.empty()) {
            continue;
        }

        Part partsA[kMaxCompoundChildren];
        const u32 countA = partsOf(body, partsA);
        const Part coreA{Collider::makeSphere(0.5f * body.collider.minCharacteristicRadius()), Vec3::zero(), Quat::identity()};

        // The body's pose as the sweep moves it; its velocities are the
        // body's own and change with every impact.
        Vec3 position = body.position;
        Quat rotation = body.rotation;
        f32 elapsed   = 0.0f;
        u32 impacts   = 0;
        bool touched  = false;
        bool stopped  = false;
        while (elapsed < dt && !stopped) {
            const Motion self{position, rotation, body.linearVelocity, body.angularVelocity, reach};
            f32 bestTime  = dt - elapsed;
            u32 bestOther = 0;
            bool hit = false, exhausted = false;
            for (const BodyHandle otherHandle : m_sweepScratch) {
                const u32 otherDense = m_bodies.denseIndexOf(otherHandle);
                if (!m_jointFilterKeys.empty() && jointsForbid(static_cast<u32>(i), otherDense)) {
                    continue;
                }
                const RigidBody& other = bodies[otherDense];
                // Where the other is by now: it has moved for as long as this one has.
                const Motion theirs{other.position + other.linearVelocity * elapsed,
                                    rotatedBy(other.rotation, other.angularVelocity, elapsed), other.linearVelocity,
                                    other.angularVelocity, reachOf(other.collider)};
                Part partsB[kMaxCompoundChildren];
                const u32 countB = partsOf(other, partsB);
                const auto consider = [&](const Advance& found) noexcept {
                    if (found.hit && found.time < bestTime) {
                        hit       = true;
                        exhausted = found.exhausted;
                        bestTime  = found.time;
                        bestOther = otherDense;
                    }
                };
                for (u32 pb = 0; pb < countB; ++pb) {
                    for (u32 pa = 0; pa < countA; ++pa) {
                        consider(advance(self, partsA[pa], theirs, partsB[pb], bestTime, slop, false));
                    }
                    if (coreA.collider.radius > 0.0f) {
                        consider(advance(self, coreA, theirs, partsB[pb], bestTime, slop, true));
                    }
                }
            }
            if (!hit) {
                break; // free for the rest of the substep
            }
            touched = true;
            ++m_stepStats.sweptHits;
            position = position + body.linearVelocity * bestTime;
            rotation = rotatedBy(rotation, body.angularVelocity, bestTime);
            elapsed += bestTime;
            if (exhausted) {
                stopped = true; // as far as it safely got; nothing touched yet
                break;
            }
            // What it hit decides who answers the impact. A dynamic body is
            // the solver's: the swept body stays where they touch, with the
            // velocity it came with, and the next substep finds an ordinary
            // contact there and solves it with everything else that holds or
            // touches the two (a hinge, a wall behind, the other crates of a
            // stack). Until the closing of v0.6.6 the sweep answered here, as
            // if the first body touched were free and the only one: a crate
            // thrown at a stack met two crates at once, was answered by the
            // one it touched with a strip of its face, at that strip, and left
            // tumbling at 13.9 rad/s with the crate it had struck squarely
            // still at rest (agi_telekinesis_throw_tests).
            if (bodies[bestOther].type == BodyType::Dynamic) {
                stopped = true;
                break;
            }

            // Static or kinematic: it moves as the sweep knows, so the impact
            // is answered here, with the two bodies where they touch, and the
            // rest of the substep can be swept too. The contact itself
            // (normal and where) is the narrowphase's: the sweep aimed just
            // inside the surface so that there is one.
            RigidBody& other = bodies[bestOther];
            RigidBody mine   = body;
            mine.position    = position;
            mine.rotation    = rotation;
            RigidBody theirs = other;
            theirs.position  = other.position + other.linearVelocity * elapsed;
            theirs.rotation  = rotatedBy(other.rotation, other.angularVelocity, elapsed);
            ContactManifold manifolds[Narrowphase::kMaxPairManifolds];
            const u32 found = Narrowphase::collideAll(mine, theirs, m_config.gravity, manifolds, Narrowphase::kMaxPairManifolds);
            const ContactManifold* contact = nullptr;
            f32 deepest = -1.0f;
            for (u32 k = 0; k < found; ++k) {
                for (u32 p = 0; p < manifolds[k].pointCount; ++p) {
                    if (manifolds[k].points[p].penetration > deepest) {
                        deepest = manifolds[k].points[p].penetration;
                        contact = &manifolds[k];
                    }
                }
            }
            if (contact == nullptr) {
                // Touching by the sweep's measure and not by the narrowphase's
                // (a rounding apart). It stays here; the next substep decides.
                stopped = true;
                break;
            }
            Vec3 point{};
            for (u32 p = 0; p < contact->pointCount; ++p) {
                point += contact->points[p].position;
            }
            point         = point / static_cast<f32>(contact->pointCount);
            const Vec3& n = contact->normal; // from this body towards the other
            const Vec3 rA = point - mine.position;
            const Vec3 rB = point - theirs.position;
            const Vec3 vA = body.linearVelocity + Vec3::cross(body.angularVelocity, rA);
            const Vec3 vB = other.linearVelocity + Vec3::cross(other.angularVelocity, rB);
            const f32 closing = Vec3::dot(vA - vB, n);
            const f32 invK    = effectiveInvMass(body, other, rA, rB, n);
            if (closing > 0.0f && invK > 1.0e-8f) {
                const f32 restitution = closing > m_config.restitutionVelocityThreshold ? contact->materialProps.restitution : 0.0f;
                const f32 jn          = (1.0f + restitution) * closing / invK;
                applyImpulseAt(body, n * -jn, rA);
                applyImpulseAt(other, n * jn, rB);
                // Friction: what slides along the surface loses up to mu times the blow.
                const Vec3 slideA = body.linearVelocity + Vec3::cross(body.angularVelocity, rA);
                const Vec3 slideB = other.linearVelocity + Vec3::cross(other.angularVelocity, rB);
                Vec3 tangent      = (slideA - slideB) - n * Vec3::dot(slideA - slideB, n);
                const f32 sliding = tangent.length();
                if (sliding > 1.0e-4f) {
                    tangent        = tangent / sliding;
                    const f32 invT = effectiveInvMass(body, other, rA, rB, tangent);
                    if (invT > 1.0e-8f) {
                        const f32 jt = std::min(contact->materialProps.dynamicFriction * jn, sliding / invT);
                        applyImpulseAt(body, tangent * -jt, rA);
                        applyImpulseAt(other, tangent * jt, rB);
                    }
                }
                // The same evidence a contact of the solver would have left.
                if ((body.reportImpacts || other.reportImpacts) && closing > m_config.impactSpeedThreshold) {
                    ContactImpact impact{};
                    impact.bodyA         = m_bodies.handleAt(i);
                    impact.bodyB         = m_bodies.handleAt(bestOther);
                    impact.point         = point;
                    impact.normal        = n;
                    impact.closingSpeed  = closing;
                    impact.effectiveMass = 1.0f / invK;
                    impact.approachA     = Vec3::dot(vA, n);
                    impact.approachB     = -Vec3::dot(vB, n);
                    m_impacts.push_back(impact);
                }
                if (body.reportContacts || other.reportContacts) {
                    m_ccdTouches.push_back({m_bodies.handleAt(i), m_bodies.handleAt(bestOther), jn});
                }
            }
            if (++impacts >= kMaxImpactsPerSubstep) {
                stopped = true; // it stays where it touched; time is lost, nothing is passed
            }
        }
        if (!touched) {
            continue; // nothing in the way: the ordinary integration is right
        }
        if (!stopped) {
            position = position + body.linearVelocity * (dt - elapsed);
            rotation = rotatedBy(rotation, body.angularVelocity, dt - elapsed);
        }
        Sweep record{};
        record.body     = static_cast<u32>(i);
        record.position = position;
        record.rotation = rotation;
        m_sweeps.push_back(record);
    }

    // Where each body that touched something must be for the integration that
    // follows (pose += velocity * dt, with the velocities it has now) to
    // leave it where the sweep did. Done last: until here every body is still
    // where the substep found it, which is what the sweeps of the others read.
    for (const Sweep& sweep : m_sweeps) {
        RigidBody& body = bodies[sweep.body];
        body.position   = sweep.position - body.linearVelocity * dt;
        if (!body.lockRotation) {
            body.rotation = rotatedBy(sweep.rotation, -body.angularVelocity, dt);
        }
    }
}

} // namespace agi
