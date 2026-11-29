// Joints (v0.6.6): the part of PhysicsWorld that creates, removes and solves
// constraints between two bodies. The step itself is in PhysicsWorld.cpp;
// what is here is called from it at four points (prepare, warm start, one
// velocity pass, one position pass) and from the sleeping code.
//
// Method. Sequential impulses, like the contacts, with the rows that belong
// together solved as one block: the three rows that hold two anchors together
// as a 3x3 system, the rotation rows as 3x3 (fixed, slider) or 2x2 (hinge).
// Blocks keep a heavy door on a light frame from needing many passes. Limits
// are speculative rows (a limit that is still d away lets the bodies close at
// d / dt and no faster), so a door arrives at its stop without bouncing off a
// penetration. Position errors are removed by a non-linear Gauss-Seidel pass
// on the poses, as for contacts: no velocity is invented to fix a drift.

#include "agi/physics/PhysicsWorld.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>
#include <cmath>

namespace agi {

namespace {

using math::Mat3;
using math::Quat;
using math::Vec3;

constexpr f32 kMaxLinearCorrection  = 0.20f;   // m per position pass
constexpr f32 kMaxAngularCorrection = 0.20f;   // rad per position pass
constexpr f32 kLinearSlop           = 0.0005f; // m: a limit is not corrected for less
constexpr f32 kAngularSlop          = 0.002f;  // rad
constexpr f32 kRigidTolerance       = 1.0e-5f; // Distance: limits this close are a rod

constexpr Vec3 kAxisX{1.0f, 0.0f, 0.0f};
constexpr Vec3 kAxisY{0.0f, 1.0f, 0.0f};
constexpr Vec3 kAxisZ{0.0f, 0.0f, 1.0f};

[[nodiscard]] bool isFinite(const Vec3& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
[[nodiscard]] bool isFinite(const Quat& q) noexcept {
    return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w);
}

[[nodiscard]] Mat3 add(const Mat3& a, const Mat3& b) noexcept {
    Mat3 out = a;
    for (usize r = 0; r < 3; ++r) {
        for (usize c = 0; c < 3; ++c) {
            out.m[r][c] += b.m[r][c];
        }
    }
    return out;
}

// Inverse of a symmetric positive semi-definite 3x3 matrix; zero when it is
// singular (both bodies unable to move along some row: nothing to solve).
[[nodiscard]] Mat3 inverse3(const Mat3& k) noexcept {
    const f32 a = k.m[0][0], b = k.m[0][1], c = k.m[0][2];
    const f32 d = k.m[1][0], e = k.m[1][1], f = k.m[1][2];
    const f32 g = k.m[2][0], h = k.m[2][1], i = k.m[2][2];
    const f32 c00 = e * i - f * h;
    const f32 c01 = f * g - d * i;
    const f32 c02 = d * h - e * g;
    const f32 det = a * c00 + b * c01 + c * c02;
    // For such a matrix det <= a*e*i; the ratio is how well conditioned it is.
    const f32 scale = std::fabs(a * e * i);
    if (!(scale > 0.0f) || !(det > 1.0e-7f * scale)) {
        return Mat3::zero();
    }
    const f32 inv = 1.0f / det;
    Mat3 out{};
    out.m[0][0] = c00 * inv;
    out.m[0][1] = (c * h - b * i) * inv;
    out.m[0][2] = (b * f - c * e) * inv;
    out.m[1][0] = c01 * inv;
    out.m[1][1] = (a * i - c * g) * inv;
    out.m[1][2] = (c * d - a * f) * inv;
    out.m[2][0] = c02 * inv;
    out.m[2][1] = (b * g - a * h) * inv;
    out.m[2][2] = (a * e - b * d) * inv;
    return out;
}

// Inverse of a symmetric 2x2 system, stored in the upper-left block.
[[nodiscard]] Mat3 inverse2(f32 k11, f32 k12, f32 k22) noexcept {
    const f32 det   = k11 * k22 - k12 * k12;
    const f32 scale = std::fabs(k11 * k22);
    Mat3 out = Mat3::zero();
    if (!(scale > 0.0f) || !(det > 1.0e-7f * scale)) {
        return out;
    }
    const f32 inv = 1.0f / det;
    out.m[0][0] = k22 * inv;
    out.m[0][1] = -k12 * inv;
    out.m[1][0] = -k12 * inv;
    out.m[1][1] = k11 * inv;
    return out;
}

[[nodiscard]] f32 invMassOf(const RigidBody& b) noexcept { return b.hasFiniteMass() ? b.invMass : 0.0f; }

// How the relative velocity of the two anchors answers an impulse there.
[[nodiscard]] Mat3 pointK(const RigidBody& a, const RigidBody& b, const Vec3& rA, const Vec3& rB) noexcept {
    const f32 m = invMassOf(a) + invMassOf(b);
    Mat3 k{};
    const Vec3 basis[3] = {kAxisX, kAxisY, kAxisZ};
    for (usize col = 0; col < 3; ++col) {
        Vec3 v = basis[col] * m;
        if (a.hasFiniteMass()) {
            v += Vec3::cross(a.worldInvInertia * Vec3::cross(rA, basis[col]), rA);
        }
        if (b.hasFiniteMass()) {
            v += Vec3::cross(b.worldInvInertia * Vec3::cross(rB, basis[col]), rB);
        }
        k.m[0][col] = v.x;
        k.m[1][col] = v.y;
        k.m[2][col] = v.z;
    }
    return k;
}

[[nodiscard]] Mat3 angularK(const RigidBody& a, const RigidBody& b) noexcept {
    Mat3 k = Mat3::zero();
    if (a.hasFiniteMass()) k = add(k, a.worldInvInertia);
    if (b.hasFiniteMass()) k = add(k, b.worldInvInertia);
    return k;
}

void setRowMass(Joint::Row& row, const RigidBody& a, const RigidBody& b) noexcept {
    f32 k = Vec3::dot(row.lin, row.lin) * (invMassOf(a) + invMassOf(b));
    if (a.hasFiniteMass()) k += Vec3::dot(row.angA, a.worldInvInertia * row.angA);
    if (b.hasFiniteMass()) k += Vec3::dot(row.angB, b.worldInvInertia * row.angB);
    row.mass = k > 1.0e-12f ? 1.0f / k : 0.0f;
}

[[nodiscard]] f32 rowSpeed(const Joint::Row& row, const RigidBody& a, const RigidBody& b) noexcept {
    return Vec3::dot(row.lin, b.linearVelocity - a.linearVelocity) + Vec3::dot(row.angB, b.angularVelocity) -
           Vec3::dot(row.angA, a.angularVelocity);
}

void applyRow(const Joint::Row& row, RigidBody& a, RigidBody& b, f32 impulse) noexcept {
    if (a.hasFiniteMass()) {
        a.linearVelocity  -= row.lin * (impulse * a.invMass);
        a.angularVelocity -= a.worldInvInertia * (row.angA * impulse);
    }
    if (b.hasFiniteMass()) {
        b.linearVelocity  += row.lin * (impulse * b.invMass);
        b.angularVelocity += b.worldInvInertia * (row.angB * impulse);
    }
}

void applyAtAnchors(RigidBody& a, RigidBody& b, const Vec3& rA, const Vec3& rB, const Vec3& impulse) noexcept {
    if (a.hasFiniteMass()) {
        a.linearVelocity  -= impulse * a.invMass;
        a.angularVelocity -= a.worldInvInertia * Vec3::cross(rA, impulse);
    }
    if (b.hasFiniteMass()) {
        b.linearVelocity  += impulse * b.invMass;
        b.angularVelocity += b.worldInvInertia * Vec3::cross(rB, impulse);
    }
}

void applyAngular(RigidBody& a, RigidBody& b, const Vec3& impulse) noexcept {
    if (a.hasFiniteMass()) a.angularVelocity -= a.worldInvInertia * impulse;
    if (b.hasFiniteMass()) b.angularVelocity += b.worldInvInertia * impulse;
}

// Small rotation of a pose (first order, renormalized), as the contact
// position pass does it.
void rotatePose(RigidBody& body, const Vec3& dTheta) noexcept {
    if (dTheta.lengthSquared() <= 1.0e-14f) {
        return;
    }
    const Quat w{dTheta.x, dTheta.y, dTheta.z, 0.0f};
    const Quat dq = w * body.rotation;
    body.rotation = Quat{body.rotation.x + 0.5f * dq.x, body.rotation.y + 0.5f * dq.y,
                         body.rotation.z + 0.5f * dq.z, body.rotation.w + 0.5f * dq.w}.normalized();
}

// The same three applications on poses: a positional "impulse" moves the
// bodies by what a velocity impulse would have changed their velocities by.
void moveRow(const Joint::Row& row, RigidBody& a, RigidBody& b, f32 impulse) noexcept {
    if (a.hasFiniteMass()) {
        a.position -= row.lin * (impulse * a.invMass);
        rotatePose(a, -(a.worldInvInertia * (row.angA * impulse)));
    }
    if (b.hasFiniteMass()) {
        b.position += row.lin * (impulse * b.invMass);
        rotatePose(b, b.worldInvInertia * (row.angB * impulse));
    }
}

void moveAtAnchors(RigidBody& a, RigidBody& b, const Vec3& rA, const Vec3& rB, const Vec3& impulse) noexcept {
    if (a.hasFiniteMass()) {
        a.position -= impulse * a.invMass;
        rotatePose(a, -(a.worldInvInertia * Vec3::cross(rA, impulse)));
    }
    if (b.hasFiniteMass()) {
        b.position += impulse * b.invMass;
        rotatePose(b, b.worldInvInertia * Vec3::cross(rB, impulse));
    }
}

// Closes a gap between a point of A and a point of B (gap = pointB - pointA)
// by moving the two bodies without turning them, each by its share of the
// inverse mass. Once the rotations of a joint are right, this puts its
// anchors together without making them wrong again: fixing a gap with an
// impulse at the anchor turns the body, and a hinge under load (a locked door
// with a crate pressed on it) then never settles within the position passes
// (measured: the door stood 1.5 deg open; with this, under 0.2).
void translateTogether(RigidBody& a, RigidBody& b, const Vec3& gap) noexcept {
    const f32 mA    = invMassOf(a);
    const f32 mB    = invMassOf(b);
    const f32 total = mA + mB;
    if (!(total > 0.0f)) {
        return;
    }
    if (mA > 0.0f) a.position += gap * (mA / total);
    if (mB > 0.0f) b.position -= gap * (mB / total);
}

void moveAngular(RigidBody& a, RigidBody& b, const Vec3& impulse) noexcept {
    if (a.hasFiniteMass()) rotatePose(a, -(a.worldInvInertia * impulse));
    if (b.hasFiniteMass()) rotatePose(b, b.worldInvInertia * impulse);
}

// Rotation taking the X axis to `axis` (unit).
[[nodiscard]] Quat frameFromAxis(const Vec3& axis) noexcept {
    const f32 d = Vec3::dot(kAxisX, axis);
    if (d > 0.999999f) {
        return Quat::identity();
    }
    if (d < -0.999999f) {
        return Quat::fromAxisAngle(kAxisY, math::kPi);
    }
    const Vec3 c = Vec3::cross(kAxisX, axis);
    return Quat{c.x, c.y, c.z, 1.0f + d}.normalized();
}

// Axis times angle of a unit quaternion, the angle in (-pi, pi].
[[nodiscard]] Vec3 rotationVector(const Quat& q) noexcept {
    Vec3 v{q.x, q.y, q.z};
    f32 w = q.w;
    if (w < 0.0f) {
        v = -v;
        w = -w;
    }
    const f32 s = v.length();
    if (s < 1.0e-9f) {
        return v * 2.0f;
    }
    return v * (2.0f * std::atan2(s, w) / s);
}

[[nodiscard]] Vec3 clampLength(const Vec3& v, f32 maxLength) noexcept {
    const f32 lengthSq = v.lengthSquared();
    if (lengthSq <= maxLength * maxLength) {
        return v;
    }
    return v * (maxLength / std::sqrt(lengthSq));
}

struct Frames {
    Quat a{};
    Quat b{};
    Vec3 pointA{};
    Vec3 pointB{};
};

// World frames and anchors of a joint at the bodies' current poses; writes
// the lever arms into the joint.
[[nodiscard]] Frames placeJoint(Joint& j, const RigidBody& a, const RigidBody& b) noexcept {
    Frames f{};
    f.a      = a.rotation * j.localFrameA;
    f.b      = b.rotation * j.localFrameB;
    j.rA     = a.rotation.rotate(j.localAnchorA);
    j.rB     = b.rotation.rotate(j.localAnchorB);
    f.pointA = a.position + j.rA;
    f.pointB = b.position + j.rB;
    return f;
}

[[nodiscard]] f32 hingeAngle(const Frames& f, const Vec3& axis) noexcept {
    const Vec3 yA = f.a.rotate(kAxisY);
    const Vec3 yB = f.b.rotate(kAxisY);
    return std::atan2(Vec3::dot(Vec3::cross(yA, yB), axis), Vec3::dot(yA, yB));
}

// The rows across a slider's axis, and the one along it.
void sliderRows(Joint& j, const RigidBody& a, const RigidBody& b, const Vec3& d) noexcept {
    const Vec3 arm = j.rA + d; // from A's centre to B's anchor
    j.perpAngA[0]  = Vec3::cross(arm, j.perp1);
    j.perpAngA[1]  = Vec3::cross(arm, j.perp2);
    j.perpAngB[0]  = Vec3::cross(j.rB, j.perp1);
    j.perpAngB[1]  = Vec3::cross(j.rB, j.perp2);
    const f32 m    = invMassOf(a) + invMassOf(b);
    f32 k11 = m, k12 = 0.0f, k22 = m;
    if (a.hasFiniteMass()) {
        const Vec3 i0 = a.worldInvInertia * j.perpAngA[0];
        const Vec3 i1 = a.worldInvInertia * j.perpAngA[1];
        k11 += Vec3::dot(j.perpAngA[0], i0);
        k12 += Vec3::dot(j.perpAngA[0], i1);
        k22 += Vec3::dot(j.perpAngA[1], i1);
    }
    if (b.hasFiniteMass()) {
        const Vec3 i0 = b.worldInvInertia * j.perpAngB[0];
        const Vec3 i1 = b.worldInvInertia * j.perpAngB[1];
        k11 += Vec3::dot(j.perpAngB[0], i0);
        k12 += Vec3::dot(j.perpAngB[0], i1);
        k22 += Vec3::dot(j.perpAngB[1], i1);
    }
    j.pointMass  = inverse2(k11, k12, k22);
    j.axial.lin  = j.axis;
    j.axial.angA = Vec3::cross(arm, j.axis);
    j.axial.angB = Vec3::cross(j.rB, j.axis);
    setRowMass(j.axial, a, b);
}

[[nodiscard]] Joint::Row perpRow(const Joint& j, usize i) noexcept {
    Joint::Row row{};
    row.lin  = i == 0u ? j.perp1 : j.perp2;
    row.angA = j.perpAngA[i];
    row.angB = j.perpAngB[i];
    return row;
}

void hingeAngularMass(Joint& j, const RigidBody& a, const RigidBody& b) noexcept {
    const Mat3 k   = angularK(a, b);
    const Vec3 k1  = k * j.perp1;
    const Vec3 k2  = k * j.perp2;
    j.angularMass  = inverse2(Vec3::dot(j.perp1, k1), Vec3::dot(j.perp1, k2), Vec3::dot(j.perp2, k2));
    j.axial.lin    = Vec3::zero();
    j.axial.angA   = j.axis;
    j.axial.angB   = j.axis;
    setRowMass(j.axial, a, b);
}

// Everything a substep needs of a joint that does not change while it is
// being solved. Reads poses and inertias only.
void prepareJoint(Joint& j, const RigidBody& a, const RigidBody& b) noexcept {
    const Frames f = placeJoint(j, a, b);
    const Vec3 d   = f.pointB - f.pointA;
    const f32 lo   = std::min(j.lowerLimit, j.upperLimit);
    const f32 hi   = std::max(j.lowerLimit, j.upperLimit);
    j.rigid        = false;
    switch (j.type) {
        case JointType::Distance: {
            const f32 length = d.length();
            if (length > 1.0e-6f) {
                j.axis = d / length;
            } // else: the direction of the last substep
            j.axial.lin  = j.axis;
            j.axial.angA = Vec3::cross(j.rA, j.axis);
            j.axial.angB = Vec3::cross(j.rB, j.axis);
            setRowMass(j.axial, a, b);
            j.position = length;
            j.rigid    = hi - lo < kRigidTolerance;
            j.lowerC   = length - lo;
            j.upperC   = hi - length;
            break;
        }
        case JointType::Fixed:
            j.pointMass   = inverse3(pointK(a, b, j.rA, j.rB));
            j.angularMass = inverse3(angularK(a, b));
            j.position    = 0.0f;
            break;
        case JointType::Hinge:
            j.axis      = f.a.rotate(kAxisX);
            j.perp1     = f.a.rotate(kAxisY);
            j.perp2     = f.a.rotate(kAxisZ);
            j.pointMass = inverse3(pointK(a, b, j.rA, j.rB));
            hingeAngularMass(j, a, b);
            j.position = hingeAngle(f, j.axis);
            j.lowerC   = j.position - lo;
            j.upperC   = hi - j.position;
            break;
        case JointType::Slider:
            j.axis  = f.a.rotate(kAxisX);
            j.perp1 = f.a.rotate(kAxisY);
            j.perp2 = f.a.rotate(kAxisZ);
            sliderRows(j, a, b, d);
            j.angularMass = inverse3(angularK(a, b));
            j.position    = Vec3::dot(d, j.axis);
            j.lowerC      = j.position - lo;
            j.upperC      = hi - j.position;
            break;
    }
    const bool limited = j.type == JointType::Distance || j.enableLimit;
    if (!limited || j.type == JointType::Fixed) {
        j.lowerImpulse = 0.0f;
        j.upperImpulse = 0.0f;
    }
    if (!j.enableMotor || j.type == JointType::Distance || j.type == JointType::Fixed) {
        j.motorImpulse = 0.0f;
    }
}

void warmStartJoint(Joint& j, RigidBody& a, RigidBody& b) noexcept {
    switch (j.type) {
        case JointType::Distance:
            applyRow(j.axial, a, b, j.lowerImpulse - j.upperImpulse);
            return;
        case JointType::Fixed:
            applyAngular(a, b, j.angularImpulse);
            applyAtAnchors(a, b, j.rA, j.rB, j.linearImpulse);
            return;
        case JointType::Hinge:
            // The stored impulses are world vectors of the last substep: the
            // part of them the rows of this one can hold is kept.
            j.angularImpulse = j.perp1 * Vec3::dot(j.angularImpulse, j.perp1) + j.perp2 * Vec3::dot(j.angularImpulse, j.perp2);
            applyAngular(a, b, j.angularImpulse);
            applyRow(j.axial, a, b, j.lowerImpulse - j.upperImpulse + j.motorImpulse);
            applyAtAnchors(a, b, j.rA, j.rB, j.linearImpulse);
            return;
        case JointType::Slider: {
            const f32 l1    = Vec3::dot(j.linearImpulse, j.perp1);
            const f32 l2    = Vec3::dot(j.linearImpulse, j.perp2);
            j.linearImpulse = j.perp1 * l1 + j.perp2 * l2;
            applyAngular(a, b, j.angularImpulse);
            applyRow(j.axial, a, b, j.lowerImpulse - j.upperImpulse + j.motorImpulse);
            applyRow(perpRow(j, 0), a, b, l1);
            applyRow(perpRow(j, 1), a, b, l2);
            return;
        }
    }
}

// The two one-sided rows of a pair of limits along the joint's axial row.
// A limit still `room` away lets the bodies close at room / dt.
void solveLimits(Joint& j, RigidBody& a, RigidBody& b, f32 invDt) noexcept {
    {
        const f32 speed   = rowSpeed(j.axial, a, b);
        const f32 impulse = -j.axial.mass * (speed + std::max(j.lowerC, 0.0f) * invDt);
        const f32 old     = j.lowerImpulse;
        j.lowerImpulse    = std::max(old + impulse, 0.0f);
        applyRow(j.axial, a, b, j.lowerImpulse - old);
    }
    {
        const f32 speed   = -rowSpeed(j.axial, a, b);
        const f32 impulse = -j.axial.mass * (speed + std::max(j.upperC, 0.0f) * invDt);
        const f32 old     = j.upperImpulse;
        j.upperImpulse    = std::max(old + impulse, 0.0f);
        applyRow(j.axial, a, b, -(j.upperImpulse - old));
    }
}

void solveMotor(Joint& j, RigidBody& a, RigidBody& b, f32 dt) noexcept {
    const f32 limit   = std::max(j.maxMotorForce, 0.0f) * dt;
    const f32 impulse = -j.axial.mass * (rowSpeed(j.axial, a, b) - j.motorSpeed);
    const f32 old     = j.motorImpulse;
    j.motorImpulse    = std::clamp(old + impulse, -limit, limit);
    applyRow(j.axial, a, b, j.motorImpulse - old);
}

void solvePoint(Joint& j, RigidBody& a, RigidBody& b) noexcept {
    const Vec3 speed   = (b.linearVelocity + Vec3::cross(b.angularVelocity, j.rB)) -
                         (a.linearVelocity + Vec3::cross(a.angularVelocity, j.rA));
    const Vec3 impulse = -(j.pointMass * speed);
    j.linearImpulse   += impulse;
    applyAtAnchors(a, b, j.rA, j.rB, impulse);
}

void solveJointVelocity(Joint& j, RigidBody& a, RigidBody& b, f32 dt) noexcept {
    const f32 invDt = 1.0f / dt;
    // The rows a mechanism can do without come first, the ones that hold it
    // together last: a later row is the one best satisfied when a pass ends.
    switch (j.type) {
        case JointType::Distance:
            if (j.rigid) {
                const f32 impulse = -j.axial.mass * rowSpeed(j.axial, a, b);
                j.lowerImpulse   += impulse;
                applyRow(j.axial, a, b, impulse);
            } else {
                solveLimits(j, a, b, invDt);
            }
            return;
        case JointType::Fixed: {
            const Vec3 impulse = -(j.angularMass * (b.angularVelocity - a.angularVelocity));
            j.angularImpulse  += impulse;
            applyAngular(a, b, impulse);
            solvePoint(j, a, b);
            return;
        }
        case JointType::Hinge: {
            if (j.enableMotor) solveMotor(j, a, b, dt);
            if (j.enableLimit) solveLimits(j, a, b, invDt);
            const Vec3 w       = b.angularVelocity - a.angularVelocity;
            const f32 c1       = Vec3::dot(w, j.perp1);
            const f32 c2       = Vec3::dot(w, j.perp2);
            const f32 l1       = -(j.angularMass.m[0][0] * c1 + j.angularMass.m[0][1] * c2);
            const f32 l2       = -(j.angularMass.m[1][0] * c1 + j.angularMass.m[1][1] * c2);
            const Vec3 impulse = j.perp1 * l1 + j.perp2 * l2;
            j.angularImpulse  += impulse;
            applyAngular(a, b, impulse);
            solvePoint(j, a, b);
            return;
        }
        case JointType::Slider: {
            if (j.enableMotor) solveMotor(j, a, b, dt);
            if (j.enableLimit) solveLimits(j, a, b, invDt);
            const Vec3 impulse = -(j.angularMass * (b.angularVelocity - a.angularVelocity));
            j.angularImpulse  += impulse;
            applyAngular(a, b, impulse);
            const Joint::Row r0 = perpRow(j, 0);
            const Joint::Row r1 = perpRow(j, 1);
            const f32 c1        = rowSpeed(r0, a, b);
            const f32 c2        = rowSpeed(r1, a, b);
            const f32 l1        = -(j.pointMass.m[0][0] * c1 + j.pointMass.m[0][1] * c2);
            const f32 l2        = -(j.pointMass.m[1][0] * c1 + j.pointMass.m[1][1] * c2);
            j.linearImpulse    += j.perp1 * l1 + j.perp2 * l2;
            applyRow(r0, a, b, l1);
            applyRow(r1, a, b, l2);
            return;
        }
    }
}

// Error of a limited coordinate: negative below the lower limit, positive
// above the upper one, 0 inside (a slop is left uncorrected).
[[nodiscard]] f32 limitError(f32 value, f32 lo, f32 hi, f32 slop, f32 maxCorrection) noexcept {
    if (value < lo - slop) {
        return std::max(value - lo + slop, -maxCorrection);
    }
    if (value > hi + slop) {
        return std::min(value - hi - slop, maxCorrection);
    }
    return 0.0f;
}

void alignFrames(Joint& j, RigidBody& a, RigidBody& b) noexcept {
    const Frames f = placeJoint(j, a, b);
    const Vec3 err = clampLength(rotationVector((f.b * f.a.conjugate()).normalized()), kMaxAngularCorrection);
    moveAngular(a, b, -(inverse3(angularK(a, b)) * err));
    a.updateWorldInertia();
    b.updateWorldInertia();
}

void solveJointPosition(Joint& j, RigidBody& a, RigidBody& b) noexcept {
    const f32 lo = std::min(j.lowerLimit, j.upperLimit);
    const f32 hi = std::max(j.lowerLimit, j.upperLimit);
    switch (j.type) {
        case JointType::Distance: {
            const Frames f   = placeJoint(j, a, b);
            const Vec3 d     = f.pointB - f.pointA;
            const f32 length = d.length();
            if (length > 1.0e-6f) {
                j.axis = d / length;
            }
            const f32 error = hi - lo < kRigidTolerance
                ? std::clamp(length - lo, -kMaxLinearCorrection, kMaxLinearCorrection)
                : limitError(length, lo, hi, kLinearSlop, kMaxLinearCorrection);
            if (error == 0.0f) {
                return;
            }
            j.axial.lin  = j.axis;
            j.axial.angA = Vec3::cross(j.rA, j.axis);
            j.axial.angB = Vec3::cross(j.rB, j.axis);
            setRowMass(j.axial, a, b);
            moveRow(j.axial, a, b, -j.axial.mass * error);
            break;
        }
        case JointType::Fixed: {
            alignFrames(j, a, b);
            const Frames f = placeJoint(j, a, b);
            translateTogether(a, b, clampLength(f.pointB - f.pointA, kMaxLinearCorrection));
            break;
        }
        case JointType::Hinge: {
            Frames f = placeJoint(j, a, b);
            j.axis   = f.a.rotate(kAxisX);
            j.perp1  = f.a.rotate(kAxisY);
            j.perp2  = f.a.rotate(kAxisZ);
            hingeAngularMass(j, a, b);
            // The two axes back onto each other.
            const Vec3 off = Vec3::cross(j.axis, f.b.rotate(kAxisX));
            f32 c1         = Vec3::dot(off, j.perp1);
            f32 c2         = Vec3::dot(off, j.perp2);
            const f32 size = std::sqrt(c1 * c1 + c2 * c2);
            if (size > kMaxAngularCorrection) {
                c1 *= kMaxAngularCorrection / size;
                c2 *= kMaxAngularCorrection / size;
            }
            const f32 l1 = -(j.angularMass.m[0][0] * c1 + j.angularMass.m[0][1] * c2);
            const f32 l2 = -(j.angularMass.m[1][0] * c1 + j.angularMass.m[1][1] * c2);
            moveAngular(a, b, j.perp1 * l1 + j.perp2 * l2);
            bool held = false; // at a limit: the free rotation is not free
            if (j.enableLimit) {
                const f32 angle = hingeAngle(placeJoint(j, a, b), j.axis);
                const f32 error = limitError(angle, lo, hi, kAngularSlop, kMaxAngularCorrection);
                if (error != 0.0f) {
                    moveRow(j.axial, a, b, -j.axial.mass * error);
                }
                held = angle <= lo + kAngularSlop || angle >= hi - kAngularSlop;
            }
            a.updateWorldInertia();
            b.updateWorldInertia();
            f              = placeJoint(j, a, b);
            const Vec3 gap = clampLength(f.pointB - f.pointA, kMaxLinearCorrection);
            if (held) {
                translateTogether(a, b, gap);
            } else {
                // Swinging freely: the gap is closed as an impulse at the
                // anchor would close it, letting the bodies turn (a chain
                // converges faster that way: 0.55 mm against 1.5 mm).
                moveAtAnchors(a, b, j.rA, j.rB, -(inverse3(pointK(a, b, j.rA, j.rB)) * gap));
            }
            break;
        }
        case JointType::Slider: {
            alignFrames(j, a, b);
            const Frames f = placeJoint(j, a, b);
            j.axis         = f.a.rotate(kAxisX);
            j.perp1        = f.a.rotate(kAxisY);
            j.perp2        = f.a.rotate(kAxisZ);
            const Vec3 d   = f.pointB - f.pointA;
            // What is off the axis, and what is past a limit along it.
            Vec3 gap = j.perp1 * Vec3::dot(d, j.perp1) + j.perp2 * Vec3::dot(d, j.perp2);
            if (j.enableLimit) {
                gap += j.axis * limitError(Vec3::dot(d, j.axis), lo, hi, kLinearSlop, kMaxLinearCorrection);
            }
            translateTogether(a, b, clampLength(gap, kMaxLinearCorrection));
            break;
        }
    }
    a.updateWorldInertia();
    b.updateWorldInertia();
}

// Net linear impulse the joint gave body B over the substep (A the opposite).
[[nodiscard]] Vec3 jointReaction(const Joint& j) noexcept {
    switch (j.type) {
        case JointType::Distance: return j.axis * (j.lowerImpulse - j.upperImpulse);
        case JointType::Fixed:    return j.linearImpulse;
        case JointType::Hinge:    return j.linearImpulse;
        case JointType::Slider:   return j.linearImpulse + j.axis * (j.lowerImpulse - j.upperImpulse + j.motorImpulse);
    }
    return Vec3::zero();
}

} // namespace

// ---------------------------------------------------------------------------
// Creation, removal, access
// ---------------------------------------------------------------------------
JointHandle PhysicsWorld::createJoint(const JointDesc& desc) {
    const RigidBody* a = m_bodies.get(desc.bodyA);
    const RigidBody* b = m_bodies.get(desc.bodyB);
    if (a == nullptr || b == nullptr || desc.bodyA == desc.bodyB ||
        (a->type != BodyType::Dynamic && b->type != BodyType::Dynamic)) {
        return {}; // unknown body, a body with itself, or nothing that could move
    }
    if (!isFinite(desc.localAnchorA) || !isFinite(desc.localAnchorB) || !isFinite(desc.localFrameA) ||
        !isFinite(desc.localFrameB) || !std::isfinite(desc.lowerLimit) || !std::isfinite(desc.upperLimit) ||
        !std::isfinite(desc.motorSpeed) || !std::isfinite(desc.maxMotorForce) || desc.lowerLimit > desc.upperLimit ||
        static_cast<u8>(desc.type) > static_cast<u8>(JointType::Slider)) {
        return {};
    }
    if (desc.type == JointType::Distance && desc.lowerLimit < 0.0f) {
        return {};
    }
    if (m_slotJointCount[desc.bodyA.index] == 0xFFFFu || m_slotJointCount[desc.bodyB.index] == 0xFFFFu) {
        return {}; // 65535 joints on one body
    }

    Joint joint{};
    joint.type             = desc.type;
    joint.collideConnected = desc.collideConnected;
    joint.enableLimit      = desc.enableLimit;
    joint.enableMotor      = desc.enableMotor;
    joint.bodyA            = desc.bodyA;
    joint.bodyB            = desc.bodyB;
    joint.localAnchorA     = desc.localAnchorA;
    joint.localAnchorB     = desc.localAnchorB;
    joint.localFrameA      = desc.localFrameA.normalized();
    joint.localFrameB      = desc.localFrameB.normalized();
    joint.lowerLimit       = desc.lowerLimit;
    joint.upperLimit       = desc.upperLimit;
    joint.motorSpeed       = desc.motorSpeed;
    joint.maxMotorForce    = desc.maxMotorForce;

    const JointHandle handle = m_joints.insert(joint);
    // The step lists the joints it solves without allocating.
    if (m_activeJoints.capacity() < m_joints.size()) {
        m_activeJoints.reserve(std::max(m_joints.size(), 2u * m_activeJoints.capacity()));
    }
    if (m_jointFilterKeys.capacity() < m_joints.size()) {
        m_jointFilterKeys.reserve(std::max(m_joints.size(), 2u * m_jointFilterKeys.capacity()));
    }
    ++m_slotJointCount[desc.bodyA.index];
    ++m_slotJointCount[desc.bodyB.index];
    m_jointFilterDirty = true;
    // What the joint holds is new to both: a sleeping body may have to move.
    wakeBody(desc.bodyA);
    wakeBody(desc.bodyB);
    return handle;
}

JointHandle PhysicsWorld::createDistanceJoint(BodyHandle bodyA, BodyHandle bodyB, const math::Vec3& worldAnchorA,
                                              const math::Vec3& worldAnchorB, f32 minLength, f32 maxLength) {
    const RigidBody* a = m_bodies.get(bodyA);
    const RigidBody* b = m_bodies.get(bodyB);
    if (a == nullptr || b == nullptr) {
        return {};
    }
    const f32 length = (worldAnchorB - worldAnchorA).length();
    JointDesc desc{};
    desc.type         = JointType::Distance;
    desc.bodyA        = bodyA;
    desc.bodyB        = bodyB;
    desc.localAnchorA = a->rotation.conjugate().rotate(worldAnchorA - a->position);
    desc.localAnchorB = b->rotation.conjugate().rotate(worldAnchorB - b->position);
    desc.lowerLimit   = minLength < 0.0f ? length : minLength;
    desc.upperLimit   = maxLength < 0.0f ? length : maxLength;
    return createJoint(desc);
}

JointHandle PhysicsWorld::createFixedJoint(BodyHandle bodyA, BodyHandle bodyB) {
    const RigidBody* a = m_bodies.get(bodyA);
    const RigidBody* b = m_bodies.get(bodyB);
    if (a == nullptr || b == nullptr) {
        return {};
    }
    // The joint's frame is B's own, seen from A: the weld holds the pose they have now.
    JointDesc desc{};
    desc.type         = JointType::Fixed;
    desc.bodyA        = bodyA;
    desc.bodyB        = bodyB;
    desc.localAnchorA = a->rotation.conjugate().rotate(b->position - a->position);
    desc.localFrameA  = (a->rotation.conjugate() * b->rotation).normalized();
    return createJoint(desc);
}

JointHandle PhysicsWorld::createHingeJoint(BodyHandle bodyA, BodyHandle bodyB, const math::Vec3& worldPivot,
                                           const math::Vec3& worldAxis) {
    const RigidBody* a = m_bodies.get(bodyA);
    const RigidBody* b = m_bodies.get(bodyB);
    const Vec3 axis    = worldAxis.normalized();
    if (a == nullptr || b == nullptr || !(axis.lengthSquared() > 0.5f)) {
        return {};
    }
    const Quat frame = frameFromAxis(axis);
    JointDesc desc{};
    desc.type         = JointType::Hinge;
    desc.bodyA        = bodyA;
    desc.bodyB        = bodyB;
    desc.localAnchorA = a->rotation.conjugate().rotate(worldPivot - a->position);
    desc.localAnchorB = b->rotation.conjugate().rotate(worldPivot - b->position);
    desc.localFrameA  = (a->rotation.conjugate() * frame).normalized();
    desc.localFrameB  = (b->rotation.conjugate() * frame).normalized();
    return createJoint(desc);
}

JointHandle PhysicsWorld::createSliderJoint(BodyHandle bodyA, BodyHandle bodyB, const math::Vec3& worldAxis) {
    const RigidBody* a = m_bodies.get(bodyA);
    const RigidBody* b = m_bodies.get(bodyB);
    const Vec3 axis    = worldAxis.normalized();
    if (a == nullptr || b == nullptr || !(axis.lengthSquared() > 0.5f)) {
        return {};
    }
    // Anchored at B's centre: translation 0 is where B is now.
    const Quat frame = frameFromAxis(axis);
    JointDesc desc{};
    desc.type         = JointType::Slider;
    desc.bodyA        = bodyA;
    desc.bodyB        = bodyB;
    desc.localAnchorA = a->rotation.conjugate().rotate(b->position - a->position);
    desc.localFrameA  = (a->rotation.conjugate() * frame).normalized();
    desc.localFrameB  = (b->rotation.conjugate() * frame).normalized();
    return createJoint(desc);
}

bool PhysicsWorld::removeJoint(JointHandle handle) noexcept {
    const Joint* joint = m_joints.get(handle);
    if (joint == nullptr) {
        return false;
    }
    // What it held up may fall now.
    wakeBody(joint->bodyA);
    wakeBody(joint->bodyB);
    --m_slotJointCount[joint->bodyA.index];
    --m_slotJointCount[joint->bodyB.index];
    m_joints.erase(handle);
    m_jointFilterDirty = true;
    return true;
}

Joint* PhysicsWorld::getJointMut(JointHandle handle) noexcept {
    Joint* joint = m_joints.get(handle);
    if (joint != nullptr) {
        wakeBody(joint->bodyA); // a new limit or motor may move what was at rest
        wakeBody(joint->bodyB);
        m_jointFilterDirty = true; // collideConnected may change
    }
    return joint;
}

bool PhysicsWorld::jointWorldFrame(JointHandle handle, math::Vec3& anchorA, math::Vec3& anchorB, math::Vec3& axis) const noexcept {
    const Joint* joint = m_joints.get(handle);
    if (joint == nullptr) {
        return false;
    }
    const RigidBody* a = m_bodies.get(joint->bodyA);
    const RigidBody* b = m_bodies.get(joint->bodyB);
    if (a == nullptr || b == nullptr) {
        return false;
    }
    anchorA = a->position + a->rotation.rotate(joint->localAnchorA);
    anchorB = b->position + b->rotation.rotate(joint->localAnchorB);
    axis    = joint->type == JointType::Distance ? (anchorB - anchorA).normalized()
                                                 : (a->rotation * joint->localFrameA).rotate(kAxisX);
    return true;
}

f32 PhysicsWorld::jointPosition(JointHandle handle) const noexcept {
    const Joint* joint = m_joints.get(handle);
    if (joint == nullptr) {
        return 0.0f;
    }
    const RigidBody* a = m_bodies.get(joint->bodyA);
    const RigidBody* b = m_bodies.get(joint->bodyB);
    if (a == nullptr || b == nullptr) {
        return 0.0f;
    }
    Joint copy     = *joint; // placeJoint writes the lever arms
    const Frames f = placeJoint(copy, *a, *b);
    switch (joint->type) {
        case JointType::Distance: return (f.pointB - f.pointA).length();
        case JointType::Fixed:    return 0.0f;
        case JointType::Hinge:    return hingeAngle(f, f.a.rotate(kAxisX));
        case JointType::Slider:   return Vec3::dot(f.pointB - f.pointA, f.a.rotate(kAxisX));
    }
    return 0.0f;
}

// Removes every joint of a body that is about to be removed and wakes what
// they were attached to. Never allocates.
void PhysicsWorld::removeJointsOf(BodyHandle body) noexcept {
    for (usize i = m_joints.size(); i-- > 0u;) {
        const Joint& joint = m_joints.atDense(i);
        if (joint.bodyA != body && joint.bodyB != body) {
            continue;
        }
        wakeBody(joint.bodyA == body ? joint.bodyB : joint.bodyA);
        --m_slotJointCount[joint.bodyA.index];
        --m_slotJointCount[joint.bodyB.index];
        m_joints.erase(m_joints.handleAt(i)); // the last one takes this place; it was looked at already
    }
    m_jointFilterDirty = true;
}

// The bodies jointed to the body in `slot` wake: it was moved, changed or
// stopped being what it was while they slept hanging from it.
void PhysicsWorld::wakeJointPartners(u32 slot) noexcept {
    const BodyHandle body = handleOfSlot(slot);
    for (const Joint& joint : m_joints.dense()) {
        if (joint.bodyA == body) {
            m_wokenPending += (wakeIfAsleep(joint.bodyB) ? 1u : 0u);
        } else if (joint.bodyB == body) {
            m_wokenPending += (wakeIfAsleep(joint.bodyA) ? 1u : 0u);
        }
    }
}

bool PhysicsWorld::wakeIfAsleep(BodyHandle handle) noexcept {
    RigidBody* body = m_bodies.get(handle);
    if (body == nullptr || body->type != BodyType::Dynamic || !body->isSleeping) {
        return false;
    }
    body->wakeUp();
    return true;
}

// Pairs of body slots that a joint keeps from colliding, sorted.
void PhysicsWorld::rebuildJointFilter() {
    m_jointFilterDirty = false;
    m_jointFilterKeys.clear();
    for (const Joint& joint : m_joints.dense()) {
        if (!joint.collideConnected) {
            const u64 lo = std::min(joint.bodyA.index, joint.bodyB.index);
            const u64 hi = std::max(joint.bodyA.index, joint.bodyB.index);
            m_jointFilterKeys.push_back((lo << 32u) | hi);
        }
    }
    std::sort(m_jointFilterKeys.begin(), m_jointFilterKeys.end());
}

bool PhysicsWorld::jointsForbid(u32 denseA, u32 denseB) const noexcept {
    const u32 slotA = m_bodies.slotIndexAt(denseA);
    const u32 slotB = m_bodies.slotIndexAt(denseB);
    if (m_slotJointCount[slotA] == 0u || m_slotJointCount[slotB] == 0u) {
        return false; // the usual case: one array read each
    }
    const u64 lo = std::min(slotA, slotB);
    const u64 hi = std::max(slotA, slotB);
    return std::binary_search(m_jointFilterKeys.begin(), m_jointFilterKeys.end(), (lo << 32u) | hi);
}

// ---------------------------------------------------------------------------
// The step
// ---------------------------------------------------------------------------

// A sleeping body jointed to an awake one, or to a kinematic body in motion,
// wakes; repeated until nothing changes, so a chain wakes whole. Returns
// whether anything woke.
bool PhysicsWorld::wakeThroughJoints() noexcept {
    u8* const activity = m_activity.data();
    bool any = false;
    for (;;) {
        bool woke = false;
        for (const Joint& joint : m_joints.dense()) {
            const u32 ia = m_bodies.denseIndexOf(joint.bodyA);
            const u32 ib = m_bodies.denseIndexOf(joint.bodyB);
            if (ia >= m_activity.size() || ib >= m_activity.size()) {
                continue;
            }
            u32 sleeper = 0;
            if (activity[ia] == kAsleep && (activity[ib] & 1u) != 0u) {
                sleeper = ia;
            } else if (activity[ib] == kAsleep && (activity[ia] & 1u) != 0u) {
                sleeper = ib;
            } else {
                continue;
            }
            RigidBody& body = m_bodies.atDense(sleeper);
            body.wakeUp();
            body.updateWorldInertia();
            activity[sleeper] = kAwake;
            --m_sleepingCount;
            ++m_wokenPending;
            woke = true;
        }
        if (!woke) {
            break;
        }
        any = true;
    }
    return any;
}

// Lists the joints this substep has to solve (those with an awake dynamic
// body) and computes what does not change while they are solved. Writes no
// velocity. Returns how many there are.
u32 PhysicsWorld::prepareJoints() {
    m_activeJoints.clear();
    if (m_joints.empty()) {
        return 0u;
    }
    const u8* const activity = m_activity.data();
    for (usize i = 0; i < m_joints.size(); ++i) {
        Joint& joint = m_joints.atDense(i);
        const u32 ia = m_bodies.denseIndexOf(joint.bodyA);
        const u32 ib = m_bodies.denseIndexOf(joint.bodyB);
        if (ia >= m_activity.size() || ib >= m_activity.size() ||
            (activity[ia] != kAwake && activity[ib] != kAwake)) {
            continue; // nothing in it can move
        }
        joint.indexA = ia;
        joint.indexB = ib;
        prepareJoint(joint, m_bodies.atDense(ia), m_bodies.atDense(ib));
        m_activeJoints.push_back(static_cast<u32>(i)); // capacity reserved in createJoint
    }
    return static_cast<u32>(m_activeJoints.size());
}

void PhysicsWorld::warmStartJoints() {
    for (const u32 dense : m_activeJoints) {
        Joint& joint = m_joints.atDense(dense);
        if (!m_config.enableWarmStarting) {
            joint.linearImpulse  = Vec3::zero();
            joint.angularImpulse = Vec3::zero();
            joint.lowerImpulse   = 0.0f;
            joint.upperImpulse   = 0.0f;
            joint.motorImpulse   = 0.0f;
            continue;
        }
        warmStartJoint(joint, m_bodies.atDense(joint.indexA), m_bodies.atDense(joint.indexB));
    }
}

void PhysicsWorld::solveJointVelocities(f32 dt) {
    for (const u32 dense : m_activeJoints) {
        Joint& joint = m_joints.atDense(dense);
        solveJointVelocity(joint, m_bodies.atDense(joint.indexA), m_bodies.atDense(joint.indexB), dt);
    }
}

void PhysicsWorld::solveJointPositions() {
    for (const u32 dense : m_activeJoints) {
        Joint& joint = m_joints.atDense(dense);
        RigidBody& a = m_bodies.atDense(joint.indexA);
        RigidBody& b = m_bodies.atDense(joint.indexB);
        solveJointPosition(joint, a, b);
        if (a.hasFiniteMass()) {
            markPoseDirtyAt(joint.indexA);
            queueProxyAt(joint.indexA);
        }
        if (b.hasFiniteMass()) {
            markPoseDirtyAt(joint.indexB);
            queueProxyAt(joint.indexB);
        }
    }
}

// Sleeping: what the joints of this substep held each body with.
void PhysicsWorld::accumulateJointSupport(math::Vec3* held) const noexcept {
    for (const u32 dense : m_activeJoints) {
        const Joint& joint  = m_joints.atDense(dense);
        const Vec3 reaction = jointReaction(joint);
        held[joint.indexB] += reaction;
        held[joint.indexA] -= reaction;
    }
}

} // namespace agi
