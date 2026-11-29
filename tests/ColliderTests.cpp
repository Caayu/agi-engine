// v0.6.6D Advanced Colliders: capsules, convex hulls and compounds in every
// path that knows about a collider.
//
//   shapes     hulls from points (a box, a tetrahedron, a cloud), refusals,
//              the registry and stale shapes, the size of a collider
//   mass       capsule, hull and compound against the formulas; a hull that
//              is a box weighs and turns like the box; a rotated hull
//   contacts   a box-shaped hull against the box narrowphase (the oracle);
//              every type resting on every type; a capsule lying down; a
//              stack of hulls; an L-shaped compound; edge on edge
//   queries    raycast, overlaps and capsule cast on every type, hulls
//              against boxes (the oracle) and the world's queries against a
//              loop over the bodies
//   character  walking over a log, a hull ramp and a compound
//   sensors    a capsule sensor
//
// `--report` prints the measurements; `--bench` times the narrowphase.

#include "agi/Engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <random>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

constexpr f32 kDt = 1.0f / 120.0f;
constexpr f32 kPi = math::kPi;

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

std::vector<Vec3> boxCorners(const Vec3& half, const Vec3& offset = {}, const Quat& rotation = Quat::identity()) {
    std::vector<Vec3> out;
    for (int i = 0; i < 8; ++i) {
        out.push_back(offset + rotation.rotate({(i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z}));
    }
    return out;
}

// A collider that is the convex hull of the points; fails the test if refused.
Collider hullOf(const std::vector<Vec3>& points, Vec3* centre = nullptr) {
    const ShapeBuild built = CollisionShapes::createHull(points);
    if (built.id.isNull()) {
        std::cerr << "[FAIL] hull refused: " << (built.error != nullptr ? built.error : "?") << "\n";
        ++g_failures;
    }
    if (centre != nullptr) *centre = built.centerOfMass;
    return CollisionShapes::collider(built.id);
}

std::vector<Vec3> wedgePoints() { // a ramp: 2 m long, 1 m wide, rising to 0.8 m
    return {{0.0f, 0.0f, -0.5f}, {2.0f, 0.0f, -0.5f}, {2.0f, 0.8f, -0.5f}, {0.0f, 0.0f, 0.5f}, {2.0f, 0.0f, 0.5f}, {2.0f, 0.8f, 0.5f}};
}

BodyHandle addFloor(PhysicsWorld& world) {
    return world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
}
void run(PhysicsWorld& world, int ticks) {
    for (int i = 0; i < ticks; ++i) world.stepFixed(kDt);
}
f32 deepestContact(const PhysicsWorld& world) {
    f32 deepest = 0.0f;
    for (const ContactManifold& m : world.activeManifolds()) {
        for (u32 p = 0; p < m.pointCount; ++p) deepest = std::max(deepest, m.points[p].penetration);
    }
    return deepest;
}

// ---------------------------------------------------------------------------
// Shapes
// ---------------------------------------------------------------------------
void testHullConstruction() {
    AGI_EXPECT(sizeof(Collider) == 20u);
    const usize before = CollisionShapes::count();

    // A box given as its corners, off-centre: the hull is the box about its centre.
    const Vec3 half{0.5f, 0.25f, 1.0f};
    const Vec3 shift{3.0f, -2.0f, 1.0f};
    const ShapeBuild box = CollisionShapes::createHull(boxCorners(half, shift));
    AGI_EXPECT(!box.id.isNull() && CollisionShapes::isAlive(box.id) && box.error == nullptr);
    const Collider boxCollider = CollisionShapes::collider(box.id);
    const ConvexHull* hull     = CollisionShapes::hull(boxCollider);
    AGI_EXPECT(hull != nullptr && boxCollider.type == ColliderType::Hull);
    if (hull != nullptr) {
        report(std::format("\n== Hull of a box's corners: {} vertices, {} faces, {} edges, volume {:.4f} (box {:.4f}), centre ({:.3f}, {:.3f}, {:.3f}) ==",
                           hull->vertices.size(), hull->faces.size(), hull->edges.size(), hull->volume, 8.0f * half.x * half.y * half.z,
                           box.centerOfMass.x, box.centerOfMass.y, box.centerOfMass.z));
        AGI_EXPECT(hull->vertices.size() == 8u && hull->faces.size() == 6u && hull->edges.size() == 12u);
        AGI_EXPECT(near(hull->volume, 1.0f, 1.0e-4f));
        AGI_EXPECT((box.centerOfMass - shift).length() < 1.0e-4f);
        AGI_EXPECT(near(hull->innerRadius, 0.25f, 1.0e-4f) && near(hull->boundingRadius, half.length(), 1.0e-4f));
        AGI_EXPECT(near(hull->bounds.max.x, 0.5f, 1.0e-4f) && near(hull->bounds.min.y, -0.25f, 1.0e-4f));
        for (const HullFace& f : hull->faces) AGI_EXPECT(f.count == 4u && near(f.normal.length(), 1.0f, 1.0e-4f));
    }
    AGI_EXPECT((boxCollider.halfExtents - half).length() < 1.0e-4f);
    AGI_EXPECT(near(boxCollider.computeVolume(), 1.0f, 1.0e-4f) && near(boxCollider.minCharacteristicRadius(), 0.25f, 1.0e-4f));

    // A tetrahedron.
    const std::vector<Vec3> tetra{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    Vec3 centre{};
    const Collider tetraCollider = hullOf(tetra, &centre);
    if (const ConvexHull* t = CollisionShapes::hull(tetraCollider)) {
        AGI_EXPECT(t->vertices.size() == 4u && t->faces.size() == 4u && t->edges.size() == 6u);
        AGI_EXPECT(near(t->volume, 1.0f / 6.0f, 1.0e-5f));
        AGI_EXPECT((centre - Vec3{0.25f, 0.25f, 0.25f}).length() < 1.0e-4f);
    }

    // A cloud of 600 points on a sphere, with points inside it: reduced to 32
    // vertices, closed, and inside the sphere.
    std::mt19937 rng(7);
    std::uniform_real_distribution<f32> uni(-1.0f, 1.0f);
    std::vector<Vec3> cloud;
    while (cloud.size() < 600u) {
        const Vec3 p{uni(rng), uni(rng), uni(rng)};
        const f32 len = p.length();
        if (len > 0.05f && len <= 1.0f) cloud.push_back(cloud.size() % 3u == 0u ? p * 0.5f : p / len);
    }
    const Collider ball = hullOf(cloud, &centre);
    if (const ConvexHull* b = CollisionShapes::hull(ball)) {
        const f32 sphere = (4.0f / 3.0f) * kPi;
        report(std::format("== Hull of 600 points of a unit sphere: {} vertices, {} faces, {} edges, volume {:.3f} ({:.0f}% of the sphere),"
                           " inner radius {:.3f}, centre off by {:.3f} ==", b->vertices.size(), b->faces.size(), b->edges.size(), b->volume,
                           100.0f * b->volume / sphere, b->innerRadius, centre.length()));
        AGI_EXPECT(b->vertices.size() <= kMaxHullVertices && b->vertices.size() >= 16u);
        AGI_EXPECT(b->vertices.size() + b->faces.size() == b->edges.size() + 2u);
        AGI_EXPECT(b->volume > 0.6f * sphere && b->volume < sphere);
        AGI_EXPECT(b->boundingRadius < 1.0f + centre.length() + 1.0e-3f && b->innerRadius > 0.6f);
        AGI_EXPECT(centre.length() < 0.1f);
    }

    // Refused, with a reason.
    AGI_EXPECT(CollisionShapes::createHull(std::vector<Vec3>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}).id.isNull());
    const ShapeBuild flat = CollisionShapes::createHull(std::vector<Vec3>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {0.5f, 0.5f, 0.0f}});
    AGI_EXPECT(flat.id.isNull() && flat.error != nullptr);
    AGI_EXPECT(CollisionShapes::createHull(std::vector<Vec3>{{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}}).id.isNull());
    AGI_EXPECT(CollisionShapes::createHull(std::vector<Vec3>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {std::nanf(""), 0, 1}}).id.isNull());
    AGI_EXPECT(CollisionShapes::createHull(std::vector<Vec3>{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}}).id.isNull());

    // A destroyed shape: the collider that still refers to it is empty, not dangling.
    AGI_EXPECT(CollisionShapes::count() == before + 3u);
    const ShapeBuild gone   = CollisionShapes::createHull(boxCorners({0.3f, 0.3f, 0.3f}));
    const Collider dangling = CollisionShapes::collider(gone.id);
    AGI_EXPECT(CollisionShapes::destroy(gone.id) && !CollisionShapes::destroy(gone.id) && !CollisionShapes::isAlive(gone.id));
    AGI_EXPECT(CollisionShapes::hull(dangling) == nullptr && dangling.computeVolume() == 0.0f);
    const ShapeBuild reused = CollisionShapes::createHull(boxCorners({0.3f, 0.3f, 0.3f}));
    AGI_EXPECT(reused.id.index == gone.id.index && reused.id != gone.id);
    AGI_EXPECT(CollisionShapes::hull(dangling) == nullptr); // the slot has a new shape; the old collider does not see it
    {
        PhysicsWorld world{};
        addFloor(world);
        const BodyHandle ghost = world.createBody(BodyType::Dynamic, dangling, PhysicsMaterial::wood(), {0.0f, 1.0f, 0.0f});
        run(world, 240); // nothing to collide with: it falls through, and nothing crashes
        AGI_EXPECT(world.getBody(ghost)->position.y < -1.0f);
        AGI_EXPECT(!world.raycast({0.0f, 50.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 49.0f).hit);
    }
    CollisionShapes::destroy(reused.id);
    AGI_EXPECT(CollisionShapes::collider(ShapeId{}).computeVolume() == 0.0f);
}

// ---------------------------------------------------------------------------
// Mass
// ---------------------------------------------------------------------------
void testMassProperties() {
    PhysicsWorld world{};
    const PhysicsMaterial wood = PhysicsMaterial::wood();
    // Capsule: a cylinder and a sphere.
    const f32 r = 0.3f, h = 0.5f;
    const BodyHandle capsule = world.createBody(BodyType::Dynamic, Collider::makeCapsule(r, h), wood, {});
    const f32 cylinder = wood.density * kPi * r * r * 2.0f * h;
    const f32 sphere   = wood.density * (4.0f / 3.0f) * kPi * r * r * r;
    const f32 along    = 0.5f * cylinder * r * r + 0.4f * sphere * r * r;
    const f32 across   = cylinder * ((2.0f * h) * (2.0f * h) / 12.0f + r * r / 4.0f) +
                         sphere * (0.4f * r * r + h * h + 0.375f * 2.0f * h * r);
    const RigidBody& c = *world.getBody(capsule);
    report(std::format("\n== Capsule r 0.3 h 0.5: {:.2f} kg (formula {:.2f}), I along {:.3f} ({:.3f}), across {:.3f} ({:.3f}) ==",
                       c.mass, cylinder + sphere, 1.0f / c.localInvInertia.y, along, 1.0f / c.localInvInertia.x, across));
    AGI_EXPECT(near(c.mass, cylinder + sphere, 1.0e-3f * c.mass));
    AGI_EXPECT(near(1.0f / c.localInvInertia.y, along, 1.0e-3f * along));
    AGI_EXPECT(near(1.0f / c.localInvInertia.x, across, 1.0e-3f * across) && near(c.localInvInertia.x, c.localInvInertia.z, 1.0e-6f));

    // A hull that is a box is the box, to the solver.
    const Vec3 half{0.4f, 0.2f, 0.6f};
    const Quat turned = Quat::fromAxisAngle(Vec3{1.0f, 2.0f, 0.5f}.normalized(), 0.7f);
    const BodyHandle asBox  = world.createBody(BodyType::Dynamic, Collider::makeBox(half), wood, {5.0f, 0.0f, 0.0f}, turned);
    const BodyHandle asHull = world.createBody(BodyType::Dynamic, hullOf(boxCorners(half)), wood, {5.0f, 0.0f, 0.0f}, turned);
    const RigidBody& b  = *world.getBody(asBox);
    const RigidBody& hb = *world.getBody(asHull);
    f32 worst = 0.0f;
    for (usize row = 0; row < 3; ++row) {
        for (usize col = 0; col < 3; ++col) worst = std::max(worst, std::fabs(b.worldInvInertia.m[row][col] - hb.worldInvInertia.m[row][col]));
    }
    AGI_EXPECT(near(b.mass, hb.mass, 1.0e-4f * b.mass));
    AGI_EXPECT(worst < 1.0e-4f * b.worldInvInertia.m[0][0]);

    // The same box given already rotated: its principal axes are not the
    // hull's own, and the world inertia must still be that of the box.
    const Quat skew = Quat::fromAxisAngle(Vec3{0.3f, 1.0f, -0.6f}.normalized(), 0.9f);
    const BodyHandle skewHull = world.createBody(BodyType::Dynamic, hullOf(boxCorners(half, {}, skew)), wood, {9.0f, 0.0f, 0.0f});
    const BodyHandle skewBox  = world.createBody(BodyType::Dynamic, Collider::makeBox(half), wood, {9.0f, 0.0f, 0.0f}, skew);
    const RigidBody& sb = *world.getBody(skewBox);
    const RigidBody& sh = *world.getBody(skewHull);
    worst = 0.0f;
    for (usize row = 0; row < 3; ++row) {
        for (usize col = 0; col < 3; ++col) worst = std::max(worst, std::fabs(sb.worldInvInertia.m[row][col] - sh.worldInvInertia.m[row][col]));
    }
    report(std::format("== Hull of a rotated box: world inverse inertia differs from the box's by {:.2e} (largest term {:.3e}) ==",
                       worst, sb.worldInvInertia.m[0][0]));
    AGI_EXPECT(worst < 2.0e-3f * sb.worldInvInertia.m[0][0]);

    // Compound: two boxes making an L. Mass, centre and inertia about the centre by hand.
    const Vec3 halfA{1.0f, 0.1f, 0.2f}, halfB{0.1f, 0.5f, 0.2f};
    const CompoundChild children[2] = {{Collider::makeBox(halfA), {0.0f, 0.0f, 0.0f}, Quat::identity()},
                                       {Collider::makeBox(halfB), {0.9f, 0.6f, 0.0f}, Quat::identity()}};
    const ShapeBuild built = CollisionShapes::createCompound(children);
    AGI_EXPECT(!built.id.isNull());
    const Collider lCollider = CollisionShapes::collider(built.id);
    AGI_EXPECT(lCollider.type == ColliderType::Compound && CollisionShapes::compound(lCollider) != nullptr);
    const f32 vA = 8.0f * halfA.x * halfA.y * halfA.z, vB = 8.0f * halfB.x * halfB.y * halfB.z;
    const Vec3 com = (Vec3{0.0f, 0.0f, 0.0f} * vA + Vec3{0.9f, 0.6f, 0.0f} * vB) / (vA + vB);
    AGI_EXPECT((built.centerOfMass - com).length() < 1.0e-5f);
    const BodyHandle lBody = world.createBody(BodyType::Dynamic, lCollider, wood, {12.0f, 0.0f, 0.0f});
    const RigidBody& l     = *world.getBody(lBody);
    AGI_EXPECT(near(l.mass, wood.density * (vA + vB), 1.0e-4f * l.mass));
    // About Z (the axis out of the L's plane) the two boxes and their offsets add up.
    const auto boxIz = [](const Vec3& hf, f32 m) { return m * ((2 * hf.x) * (2 * hf.x) + (2 * hf.y) * (2 * hf.y)) / 12.0f; };
    const f32 mA = wood.density * vA, mB = wood.density * vB;
    const Vec3 dA = Vec3{0.0f, 0.0f, 0.0f} - com, dB = Vec3{0.9f, 0.6f, 0.0f} - com;
    const f32 izz = boxIz(halfA, mA) + mA * (dA.x * dA.x + dA.y * dA.y) + boxIz(halfB, mB) + mB * (dB.x * dB.x + dB.y * dB.y);
    // The world inverse inertia's zz term: Z is a principal axis of an L in the XY plane.
    report(std::format("== L of two boxes: {:.1f} kg, centre ({:.3f}, {:.3f}), I about Z {:.3f} (by hand {:.3f}) ==",
                       l.mass, built.centerOfMass.x, built.centerOfMass.y, 1.0f / l.worldInvInertia.m[2][2], izz));
    AGI_EXPECT(near(1.0f / l.worldInvInertia.m[2][2], izz, 2.0e-3f * izz));

    // Refused compounds.
    AGI_EXPECT(CollisionShapes::createCompound({}).id.isNull());
    const CompoundChild nested[1] = {{lCollider, {}, Quat::identity()}};
    AGI_EXPECT(CollisionShapes::createCompound(nested).id.isNull());
}

// ---------------------------------------------------------------------------
// Contacts: the box narrowphase as oracle for box-shaped hulls
// ---------------------------------------------------------------------------
void testHullAgainstBoxOracle() {
    std::mt19937 rng(11);
    std::uniform_real_distribution<f32> uni(-1.0f, 1.0f);
    const auto randomQuat = [&] { return Quat{uni(rng), uni(rng), uni(rng), uni(rng)}.normalized(); };
    u32 pairs = 0, hits = 0, disagree = 0, clear = 0;
    f32 worstDepth = 0.0f, worstNormal = 1.0f;
    for (int i = 0; i < 4000; ++i) {
        const Vec3 halfA{0.2f + 0.4f * std::fabs(uni(rng)), 0.2f + 0.4f * std::fabs(uni(rng)), 0.2f + 0.4f * std::fabs(uni(rng))};
        const Vec3 halfB{0.2f + 0.4f * std::fabs(uni(rng)), 0.2f + 0.4f * std::fabs(uni(rng)), 0.2f + 0.4f * std::fabs(uni(rng))};
        RigidBody a{}, b{};
        a.collider = Collider::makeBox(halfA);
        b.collider = Collider::makeBox(halfB);
        a.rotation = (i % 5 == 0) ? Quat::identity() : randomQuat();
        b.rotation = (i % 7 == 0) ? Quat::identity() : randomQuat();
        b.position = Vec3{uni(rng), uni(rng), uni(rng)} * 1.1f;
        RigidBody ha = a, hb = b;
        static std::vector<ShapeId> made;
        const ShapeBuild sa = CollisionShapes::createHull(boxCorners(halfA));
        const ShapeBuild sb = CollisionShapes::createHull(boxCorners(halfB));
        ha.collider = CollisionShapes::collider(sa.id);
        hb.collider = CollisionShapes::collider(sb.id);
        ContactManifold boxes{}, hulls{}, mixed{};
        const bool hitBoxes = Narrowphase::collide(a, b, boxes);
        const bool hitHulls = Narrowphase::collide(ha, hb, hulls);
        const bool hitMixed = Narrowphase::collide(a, hb, mixed);
        ++pairs;
        hits += hitBoxes ? 1u : 0u;
        f32 depthBoxes = 0.0f, depthHulls = 0.0f;
        for (u32 p = 0; p < boxes.pointCount; ++p) depthBoxes = std::max(depthBoxes, boxes.points[p].penetration);
        for (u32 p = 0; p < hulls.pointCount; ++p) depthHulls = std::max(depthHulls, hulls.points[p].penetration);
        if (hitBoxes != hitHulls || hitBoxes != hitMixed) {
            // Only a grazing pair may be told differently.
            ++disagree;
            AGI_EXPECT(std::max(depthBoxes, depthHulls) < 0.003f);
        } else if (hitBoxes && depthBoxes > 0.02f) {
            ++clear;
            // The two use different rules to choose between nearly equal
            // axes; where the choice is the same the depth is the same.
            const f32 align = Vec3::dot(boxes.normal, hulls.normal);
            if (align > 0.9999f) {
                worstDepth = std::max(worstDepth, std::fabs(depthBoxes - depthHulls));
            }
            worstNormal = std::min(worstNormal, align);
            AGI_EXPECT(hulls.pointCount >= 1u && hulls.pointCount <= 4u);
            AGI_EXPECT(near(hulls.normal.length(), 1.0f, 1.0e-3f));
        }
        CollisionShapes::destroy(sa.id);
        CollisionShapes::destroy(sb.id);
    }
    report(std::format("\n== 4000 random box pairs, as boxes and as hulls: {} hit, {} told differently (all grazing), same axis: depth differs by"
                       " {:.4f} m at most ({} clear hits, least alignment of the normals {:.3f}) ==",
                       hits, disagree, worstDepth, clear, worstNormal));
    AGI_EXPECT(hits > 1000u && disagree < pairs / 200u);
    AGI_EXPECT(worstDepth < 0.004f);
}

// ---------------------------------------------------------------------------
// Contacts: resting
// ---------------------------------------------------------------------------
struct Rest {
    f32  height{0.0f};
    f32  deepest{0.0f};
    bool asleep{false};
    f32  drift{0.0f}; // sideways, m
    u32  mostPoints{0};
};

Rest dropOn(const Collider& top, const Quat& topRotation, const Collider* under, const Vec3& underPosition, f32 dropHeight) {
    PhysicsWorld world{};
    addFloor(world);
    if (under != nullptr) {
        world.createBody(BodyType::Static, *under, PhysicsMaterial::stone(), underPosition);
    }
    const BodyHandle body = world.createBody(BodyType::Dynamic, top, PhysicsMaterial::wood(), {0.0f, dropHeight, 0.0f}, topRotation);
    Rest rest{};
    for (int i = 0; i < 8 * 120; ++i) {
        world.stepFixed(kDt);
        if (i > 240) rest.deepest = std::max(rest.deepest, deepestContact(world));
        for (const ContactManifold& m : world.activeManifolds()) rest.mostPoints = std::max(rest.mostPoints, m.pointCount);
    }
    const RigidBody& b = *world.getBody(body);
    rest.height = b.position.y;
    rest.asleep = b.isSleeping;
    rest.drift  = std::hypot(b.position.x, b.position.z);
    return rest;
}

void testRestingOnTheFloor() {
    const Quat lying = Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, kPi * 0.5f);
    // Capsule standing, capsule lying (two points), hulls, a compound.
    const Rest standing = dropOn(Collider::makeCapsule(0.25f, 0.5f), Quat::identity(), nullptr, {}, 1.0f);
    const Rest lyingCap = dropOn(Collider::makeCapsule(0.25f, 0.5f), lying, nullptr, {}, 0.5f);
    const Rest hullBox  = dropOn(hullOf(boxCorners({0.3f, 0.2f, 0.4f})), Quat::identity(), nullptr, {}, 0.6f);
    const Rest plainBox = dropOn(Collider::makeBox({0.3f, 0.2f, 0.4f}), Quat::identity(), nullptr, {}, 0.6f);
    Vec3 wedgeCentre{};
    const Collider wedge = hullOf(wedgePoints(), &wedgeCentre);
    const Rest ramp      = dropOn(wedge, Quat::identity(), nullptr, {}, wedgeCentre.y + 0.3f);
    const Rest tumbling  = dropOn(wedge, Quat::fromAxisAngle(Vec3{1.0f, 0.2f, 0.4f}.normalized(), 1.1f), nullptr, {}, 2.0f);
    report(std::format("\n== Resting on the floor (height of the centre, deepest contact after 2 s, asleep, most points in a manifold) =="
                       "\n  capsule standing  {:.4f} m (0.75)  {:.2f} mm  {}  {}"
                       "\n  capsule lying     {:.4f} m (0.25)  {:.2f} mm  {}  {}"
                       "\n  hull of a box     {:.4f} m (box: {:.4f})  {:.2f} mm  {}  {}"
                       "\n  wedge on its base {:.4f} m ({:.4f})  {:.2f} mm  {}  {}"
                       "\n  wedge dropped turned: at {:.4f} m, {:.2f} mm, asleep {}",
                       standing.height, standing.deepest * 1000.0f, standing.asleep, standing.mostPoints,
                       lyingCap.height, lyingCap.deepest * 1000.0f, lyingCap.asleep, lyingCap.mostPoints,
                       hullBox.height, plainBox.height, hullBox.deepest * 1000.0f, hullBox.asleep, hullBox.mostPoints,
                       ramp.height, wedgeCentre.y, ramp.deepest * 1000.0f, ramp.asleep, ramp.mostPoints,
                       tumbling.height, tumbling.deepest * 1000.0f, tumbling.asleep));
    AGI_EXPECT(near(standing.height, 0.75f, 0.006f) && standing.asleep);
    AGI_EXPECT(near(lyingCap.height, 0.25f, 0.006f) && lyingCap.asleep && lyingCap.mostPoints == 2u && lyingCap.drift < 0.05f);
    AGI_EXPECT(near(hullBox.height, plainBox.height, 0.002f) && hullBox.asleep && hullBox.mostPoints == 4u);
    AGI_EXPECT(near(ramp.height, wedgeCentre.y, 0.006f) && ramp.asleep && ramp.mostPoints >= 3u);
    AGI_EXPECT(tumbling.asleep && tumbling.height < 0.7f && tumbling.height > 0.1f);
    for (const Rest& r : {standing, lyingCap, hullBox, ramp, tumbling}) AGI_EXPECT(r.deepest < 0.008f);
}

void testEveryTypeOnEveryType() {
    // Each kind of collider dropped on a static one of each kind: it must end
    // up at rest on top of it or beside it, never inside it.
    Vec3 unused{};
    const CompoundChild crossChildren[2] = {{Collider::makeBox({0.5f, 0.12f, 0.12f}), {}, Quat::identity()},
                                            {Collider::makeBox({0.12f, 0.12f, 0.5f}), {}, Quat::identity()}};
    const Collider cross = CollisionShapes::collider(CollisionShapes::createCompound(crossChildren).id);
    struct Kind {
        const char* name;
        Collider    collider;
    };
    const Kind kinds[5] = {{"sphere", Collider::makeSphere(0.3f)},
                           {"box", Collider::makeBox({0.3f, 0.25f, 0.35f})},
                           {"capsule", Collider::makeCapsule(0.2f, 0.3f)},
                           {"hull", hullOf(boxCorners({0.3f, 0.25f, 0.3f}, {}, Quat::fromAxisAngle({0, 1, 0}, 0.5f)), &unused)},
                           {"compound", cross}};
    const Kind bases[5] = {{"sphere", Collider::makeSphere(0.8f)},
                           {"box", Collider::makeBox({1.0f, 0.4f, 1.0f})},
                           {"capsule", Collider::makeCapsule(0.5f, 0.8f)},
                           {"hull", hullOf(boxCorners({1.0f, 0.4f, 1.0f}), &unused)},
                           {"compound", cross}};
    std::string table = "\n== Dropped on a static body: deepest contact after it settles (mm) ==\n  top \\ base ";
    for (const Kind& base : bases) table += std::format("{:>10}", base.name);
    for (const Kind& top : kinds) {
        table += std::format("\n  {:<11}", top.name);
        for (const Kind& base : bases) {
            PhysicsWorld world{};
            addFloor(world);
            const BodyHandle under = world.createBody(BodyType::Static, base.collider, PhysicsMaterial::stone(), {0.0f, 1.0f, 0.0f});
            const BodyHandle body  = world.createBody(BodyType::Dynamic, top.collider, PhysicsMaterial::wood(), {0.07f, 3.2f, 0.04f},
                                                      Quat::fromAxisAngle(Vec3{0.3f, 0.1f, 1.0f}.normalized(), 0.3f));
            f32 deepest = 0.0f;
            bool nan = false;
            for (int i = 0; i < 10 * 120; ++i) {
                world.stepFixed(kDt);
                if (i > 6 * 120) deepest = std::max(deepest, deepestContact(world));
                const Vec3& p = world.getBody(body)->position;
                nan |= !(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
            }
            const RigidBody& b = *world.getBody(body);
            table += std::format("{:>10.2f}", deepest * 1000.0f);
            AGI_EXPECT(!nan);
            AGI_EXPECT(deepest < 0.012f);
            AGI_EXPECT(b.position.y > 0.1f);       // on the floor or on the base, not under either
            AGI_EXPECT(b.linearVelocity.length() < 0.3f);
            // Not inside the base: its centre is outside the base's volume.
            std::vector<BodyHandle> found;
            world.overlapSphere(b.position, 0.01f, found);
            AGI_EXPECT(std::find(found.begin(), found.end(), under) == found.end());
        }
    }
    report(table);
}

void testStacksAndEdges() {
    // Five hulls stacked like crates: the stack stands and sleeps, as boxes do.
    PhysicsWorld world{};
    addFloor(world);
    const Collider crate = hullOf(boxCorners({0.4f, 0.2f, 0.3f}));
    std::vector<BodyHandle> stack;
    for (int i = 0; i < 5; ++i) {
        stack.push_back(world.createBody(BodyType::Dynamic, crate, PhysicsMaterial::wood(), {0.0f, 0.201f + 0.402f * static_cast<f32>(i), 0.0f}));
    }
    run(world, 6 * 120);
    f32 lean = 0.0f;
    bool asleep = true;
    for (const BodyHandle h : stack) {
        lean = std::max(lean, std::hypot(world.getBody(h)->position.x, world.getBody(h)->position.z));
        asleep &= world.getBody(h)->isSleeping;
    }
    const f32 top = world.getBody(stack.back())->position.y;
    report(std::format("\n== Stack of five hull crates: top at {:.4f} m (1.809 stacked exactly), leans {:.2f} mm, all asleep {} ==",
                       top, lean * 1000.0f, asleep));
    AGI_EXPECT(asleep && lean < 0.01f && near(top, 1.8f, 0.02f));

    // Two long hulls crossed, the upper one dropped edge on edge.
    PhysicsWorld cross{};
    addFloor(cross);
    const Collider beam = hullOf(boxCorners({1.0f, 0.1f, 0.1f}));
    const Quat onEdge   = Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, kPi * 0.25f);
    cross.createBody(BodyType::Static, beam, PhysicsMaterial::stone(), {0.0f, 0.5f, 0.0f}, onEdge);
    const BodyHandle upper = cross.createBody(BodyType::Dynamic, beam, PhysicsMaterial::wood(), {0.0f, 1.2f, 0.0f},
                                              Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, kPi * 0.5f) * onEdge);
    f32 lowest = 10.0f;
    bool edgeContact = false;
    for (int i = 0; i < 60; ++i) {
        cross.stepFixed(kDt);
        lowest = std::min(lowest, cross.getBody(upper)->position.y);
        for (const ContactManifold& m : cross.activeManifolds()) edgeContact |= m.pointCount == 1u;
    }
    report(std::format("== Beam dropped edge on edge across another: lowest centre {:.4f} m (touching at 0.783), an edge contact seen: {} ==",
                       lowest, edgeContact));
    AGI_EXPECT(edgeContact && lowest > 0.75f);
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------
void testQueriesAgainstOracles() {
    std::mt19937 rng(23);
    std::uniform_real_distribution<f32> uni(-1.0f, 1.0f);
    const auto randomQuat = [&] { return Quat{uni(rng), uni(rng), uni(rng), uni(rng)}.normalized(); };
    const Vec3 half{0.5f, 0.3f, 0.7f};
    RigidBody box{}, hull{};
    box.collider  = Collider::makeBox(half);
    hull.collider = hullOf(boxCorners(half));
    u32 rays = 0, rayMismatch = 0, overlapMismatch = 0, casts = 0;
    f32 worstRay = 0.0f, worstCast = 0.0f, worstClosest = 0.0f;
    for (int i = 0; i < 3000; ++i) {
        box.rotation = hull.rotation = randomQuat();
        box.position = hull.position = Vec3{uni(rng), uni(rng), uni(rng)};
        // Rays.
        const Vec3 origin = Vec3{uni(rng), uni(rng), uni(rng)} * 3.0f;
        const Vec3 dir    = (Vec3{uni(rng), uni(rng), uni(rng)} * 0.8f - origin).normalized();
        RaycastHit hb{}, hh{};
        const bool rb = Narrowphase::raycastBody(box, origin, dir, 10.0f, hb);
        const bool rh = Narrowphase::raycastBody(hull, origin, dir, 10.0f, hh);
        ++rays;
        if (rb != rh) {
            ++rayMismatch;
        } else if (rb && hb.distance > 1.0e-4f) {
            worstRay = std::max(worstRay, std::fabs(hb.distance - hh.distance));
            AGI_EXPECT(Vec3::dot(hb.normal, hh.normal) > 0.999f || std::fabs(hb.distance - hh.distance) > 1.0e-4f);
        }
        // Closest points to a segment, and the overlaps built on them.
        const Vec3 a = Vec3{uni(rng), uni(rng), uni(rng)} * 2.0f, b = a + Vec3{uni(rng), uni(rng), uni(rng)};
        const SpatialQuery::ClosestPoints cb = SpatialQuery::closestSegmentBody(box, a, b);
        const SpatialQuery::ClosestPoints ch = SpatialQuery::closestSegmentBody(hull, a, b);
        worstClosest = std::max(worstClosest, std::fabs(cb.distance - ch.distance));
        const f32 radius = 0.3f * std::fabs(uni(rng));
        const bool edgeCase = std::fabs(cb.distance - radius) < 1.0e-3f;
        if (!edgeCase) {
            overlapMismatch += SpatialQuery::overlapCapsule(box, {a, b, radius}) != SpatialQuery::overlapCapsule(hull, {a, b, radius}) ? 1u : 0u;
            overlapMismatch += SpatialQuery::overlapSphere(box, a, radius) != SpatialQuery::overlapSphere(hull, a, radius) ? 1u : 0u;
        }
        const Vec3 qHalf{0.2f + 0.3f * std::fabs(uni(rng)), 0.2f + 0.3f * std::fabs(uni(rng)), 0.2f + 0.3f * std::fabs(uni(rng))};
        const Quat qRot = randomQuat();
        RigidBody probe{};
        probe.collider = Collider::makeBox(qHalf);
        probe.position = a;
        probe.rotation = qRot;
        ContactManifold m{};
        const bool deep = Narrowphase::collide(box, probe, m);
        f32 depth = 0.0f;
        for (u32 p = 0; p < m.pointCount; ++p) depth = std::max(depth, m.points[p].penetration);
        if (deep ? depth > 0.005f : !SpatialQuery::overlapBox(box, a, qHalf * 1.02f, qRot)) { // clearly in or clearly out
            overlapMismatch += SpatialQuery::overlapBox(box, a, qHalf, qRot) != SpatialQuery::overlapBox(hull, a, qHalf, qRot) ? 1u : 0u;
        }
        // Capsule casts.
        const Capsule capsule{origin, origin + Vec3{0.0f, 0.4f, 0.0f}, 0.15f};
        ShapeCastHit sb{}, sh{};
        const bool castBox  = SpatialQuery::castCapsule(box, capsule, dir, 8.0f, sb);
        const bool castHull = SpatialQuery::castCapsule(hull, capsule, dir, 8.0f, sh);
        if (castBox && castHull) {
            ++casts;
            worstCast = std::max(worstCast, std::fabs(sb.distance - sh.distance));
        }
    }
    report(std::format("\n== A box and the hull of its corners, 3000 random poses: rays told differently {} of {} (distance differs {:.2e} m at most),"
                       " closest distance differs {:.2e} m, overlaps told differently {}, {} casts differ {:.2e} m at most ==",
                       rayMismatch, rays, worstRay, worstClosest, overlapMismatch, casts, worstCast));
    AGI_EXPECT(rayMismatch <= rays / 500u && worstRay < 1.0e-3f);
    AGI_EXPECT(worstClosest < 1.0e-3f && overlapMismatch <= 6u);
    AGI_EXPECT(casts > 300u && worstCast < 2.0e-3f);

    // A capsule by its definition: every point within its radius of its axis.
    RigidBody cap{};
    cap.collider = Collider::makeCapsule(0.3f, 0.6f);
    cap.rotation = Quat::fromAxisAngle({0.0f, 0.0f, 1.0f}, 0.4f);
    cap.position = {0.2f, 0.1f, -0.3f};
    const Vec3 axis = cap.rotation.rotate({0.0f, 0.6f, 0.0f});
    u32 wrong = 0;
    f32 worstHit = 0.0f;
    for (int i = 0; i < 3000; ++i) {
        const Vec3 p = Vec3{uni(rng), uni(rng), uni(rng)} * 2.0f;
        const Vec3 ab = axis * 2.0f, ap = p - (cap.position - axis);
        const f32 t   = std::clamp(Vec3::dot(ap, ab) / Vec3::dot(ab, ab), 0.0f, 1.0f);
        const f32 d   = (ap - ab * t).length() - 0.3f; // to the surface
        const f32 r   = 0.2f;
        if (std::fabs(d - r) > 1.0e-3f) wrong += SpatialQuery::overlapSphere(cap, p, r) != (d <= r) ? 1u : 0u;
        // A ray that hits lands on the surface.
        const Vec3 dir = (cap.position + Vec3{uni(rng), uni(rng), uni(rng)} * 0.2f - p).normalized();
        RaycastHit hit{};
        if (d > 0.05f && Narrowphase::raycastBody(cap, p, dir, 10.0f, hit)) {
            const Vec3 hp = hit.point - (cap.position - axis);
            const f32 ht  = std::clamp(Vec3::dot(hp, ab) / Vec3::dot(ab, ab), 0.0f, 1.0f);
            worstHit      = std::max(worstHit, std::fabs((hp - ab * ht).length() - 0.3f));
        } else if (d > 0.05f) {
            ++wrong; // aimed near the centre: it must hit
        }
    }
    report(std::format("== Capsule against its definition, 3000 points: {} wrong answers, ray hits off the surface by {:.2e} m at most ==", wrong, worstHit));
    AGI_EXPECT(wrong == 0u && worstHit < 1.0e-3f);
}

void testWorldQueriesMixedTypes() {
    // The world's trees over bodies of every type give what a loop over the bodies gives.
    PhysicsWorld world{};
    world.config().broadphaseMode = BroadphaseMode::DynamicTree;
    std::mt19937 rng(5);
    std::uniform_real_distribution<f32> uni(-1.0f, 1.0f);
    const Collider hull = hullOf(wedgePoints());
    const CompoundChild parts[2] = {{Collider::makeBox({0.6f, 0.1f, 0.1f}), {}, Quat::identity()},
                                    {Collider::makeSphere(0.25f), {0.6f, 0.0f, 0.0f}, Quat::identity()}};
    const Collider compound = CollisionShapes::collider(CollisionShapes::createCompound(parts).id);
    for (int i = 0; i < 300; ++i) {
        const Collider c = i % 5 == 0 ? Collider::makeSphere(0.3f) : i % 5 == 1 ? Collider::makeBox({0.3f, 0.2f, 0.4f})
                         : i % 5 == 2 ? Collider::makeCapsule(0.2f, 0.4f) : i % 5 == 3 ? hull : compound;
        world.createBody(i % 2 == 0 ? BodyType::Static : BodyType::Kinematic, c, PhysicsMaterial::wood(),
                         Vec3{uni(rng), uni(rng), uni(rng)} * 12.0f, Quat{uni(rng), uni(rng), uni(rng), uni(rng)}.normalized());
    }
    world.updateBroadphase();
    u32 checked = 0, wrong = 0;
    std::vector<BodyHandle> found;
    for (int q = 0; q < 400; ++q) {
        const Vec3 origin = Vec3{uni(rng), uni(rng), uni(rng)} * 14.0f;
        const Vec3 dir    = Vec3{uni(rng), uni(rng), uni(rng)}.normalized();
        const RaycastHit hit = world.raycast(origin, dir, 30.0f);
        f32 best = 30.0f;
        bool any = false;
        for (const RigidBody& body : world.bodies()) {
            RaycastHit h{};
            if (Narrowphase::raycastBody(body, origin, dir, best, h)) {
                best = std::min(best, h.distance);
                any  = true;
            }
        }
        ++checked;
        wrong += (hit.hit != any || (any && std::fabs(hit.distance - best) > 1.0e-4f)) ? 1u : 0u;

        const f32 radius = 0.5f + std::fabs(uni(rng));
        world.overlapSphere(origin, radius, found);
        u32 expected = 0;
        for (const RigidBody& body : world.bodies()) expected += SpatialQuery::overlapSphere(body, origin, radius) ? 1u : 0u;
        wrong += found.size() != expected ? 1u : 0u;

        const Capsule capsule{origin, origin + Vec3{0.0f, 0.8f, 0.0f}, 0.3f};
        const ShapeCastHit cast = world.capsuleCast(capsule, dir, 20.0f);
        f32 bestCast = 20.0f;
        bool anyCast = false;
        for (const RigidBody& body : world.bodies()) {
            ShapeCastHit h{};
            if (SpatialQuery::castCapsule(body, capsule, dir, bestCast, h)) {
                bestCast = std::min(bestCast, h.distance);
                anyCast  = true;
            }
        }
        wrong += (cast.hit != anyCast || (anyCast && std::fabs(cast.distance - bestCast) > 1.0e-3f)) ? 1u : 0u;
    }
    report(std::format("\n== 300 bodies of five collider types, 400 rays, sphere overlaps and capsule casts: {} answers differ from a loop over the bodies ==", wrong));
    AGI_EXPECT(checked == 400u && wrong == 0u);
}

// ---------------------------------------------------------------------------
// Character and sensors
// ---------------------------------------------------------------------------
void testCharacterOnNewColliders() {
    PhysicsWorld world{};
    addFloor(world);
    // A thick log across the way (a wall to the character: 0.5 m of round
    // wood is not a step), then a hull ramp up to a deck that is a compound.
    world.createBody(BodyType::Static, Collider::makeCapsule(0.25f, 1.5f), PhysicsMaterial::wood(), {3.0f, 0.25f, 0.0f},
                     Quat::fromAxisAngle({1.0f, 0.0f, 0.0f}, kPi * 0.5f));
    Vec3 centre{};
    const Collider ramp = hullOf(wedgePoints(), &centre);
    world.createBody(BodyType::Static, ramp, PhysicsMaterial::stone(), Vec3{6.0f, 0.0f, 0.0f} + centre);
    const CompoundChild deck[2] = {{Collider::makeBox({1.0f, 0.1f, 1.0f}), {0.0f, 0.0f, 0.0f}, Quat::identity()},
                                   {Collider::makeBox({1.0f, 0.1f, 1.0f}), {2.0f, 0.0f, 0.0f}, Quat::identity()}};
    const ShapeBuild deckShape = CollisionShapes::createCompound(deck);
    world.createBody(BodyType::Static, CollisionShapes::collider(deckShape.id), PhysicsMaterial::stone(),
                     Vec3{9.0f, 0.7f, 0.0f} + deckShape.centerOfMass);

    CharacterController character(world);
    character.teleport({0.0f, 0.0f, 0.0f});
    CharacterInput walk{};
    walk.move = {1.0f, 0.0f, 0.0f};
    // Into the log for three seconds: it stops at it.
    f32 furthest = 0.0f;
    for (int i = 0; i < 3 * 120; ++i) {
        character.update(walk, kDt);
        world.stepFixed(kDt);
        furthest = std::max(furthest, character.position().x);
    }
    const f32 touching = 3.0f - 0.25f - character.config().radius; // the two round surfaces side by side
    // Past it, up the ramp and along the deck.
    character.teleport({4.5f, 0.0f, 0.0f});
    f32 lowest = 0.0f, onRamp = -1.0f, onDeck = -1.0f;
    u32 airborne = 0;
    for (int i = 0; i < 6 * 120 && character.position().x < 11.5f; ++i) {
        character.update(walk, kDt);
        world.stepFixed(kDt);
        const Vec3 p = character.position();
        lowest = std::min(lowest, p.y);
        airborne += character.isGrounded() ? 0u : 1u;
        if (onRamp < 0.0f && p.x > 7.0f) onRamp = p.y;
        if (onDeck < 0.0f && p.x > 10.0f) onDeck = p.y;
    }
    report(std::format("\n== Character: stopped by a log (capsule) at x = {:.3f} m (surfaces touch at {:.3f}); up a ramp (hull) at {:.3f} m"
                       " (0.40 at x = 7), on a deck (compound) at {:.3f} m (0.80), lowest {:.3f} m, {} ticks off the ground ==",
                       furthest, touching, onRamp, onDeck, lowest, airborne));
    AGI_EXPECT(furthest > touching - 0.1f && furthest < touching + 0.02f); // at the log, not through it
    AGI_EXPECT(character.position().x > 11.0f);       // it got up there
    AGI_EXPECT(lowest > -0.02f);                       // never through the floor
    AGI_EXPECT(near(onRamp, 0.4f, 0.06f));             // on the hull's slope
    AGI_EXPECT(near(onDeck, 0.8f, 0.03f));             // standing on the compound
    AGI_EXPECT(airborne < 60u);
}

void testCapsuleSensor() {
    PhysicsWorld world{};
    addFloor(world);
    SensorDesc desc{};
    desc.shape    = Collider::makeCapsule(0.5f, 1.0f);
    desc.position = {0.0f, 1.5f, 0.0f};
    const SensorHandle beam = world.createSensor(desc);
    const BodyHandle inside  = world.createBody(BodyType::Dynamic, Collider::makeCapsule(0.1f, 0.2f), PhysicsMaterial::wood(), {0.3f, 2.6f, 0.0f});
    const BodyHandle outside = world.createBody(BodyType::Dynamic, hullOf(boxCorners({0.1f, 0.1f, 0.1f})), PhysicsMaterial::wood(), {0.8f, 2.6f, 0.0f});
    world.stepFixed(kDt);
    // The top of the capsule sensor is a hemisphere: 0.8 m off its axis at 2.6 m is outside, 0.3 m is inside.
    AGI_EXPECT(!beam.isNull() && world.sensorContains(beam, inside) && !world.sensorContains(beam, outside));
    SensorDesc bad{};
    bad.shape = hullOf(boxCorners({0.1f, 0.1f, 0.1f}));
    AGI_EXPECT(world.createSensor(bad).isNull());
}

// ---------------------------------------------------------------------------
// --bench
// ---------------------------------------------------------------------------
void bench() {
    using Clock = std::chrono::steady_clock;
    std::mt19937 rng(3);
    std::uniform_real_distribution<f32> uni(-1.0f, 1.0f);
    std::vector<Vec3> cloud;
    while (cloud.size() < 200u) {
        const Vec3 p{uni(rng), uni(rng), uni(rng)};
        if (p.length() > 0.2f && p.length() <= 1.0f) cloud.push_back(p / p.length() * 0.5f);
    }
    struct Case {
        const char* name;
        Collider    a;
        Collider    b;
    };
    const Collider round = hullOf(cloud);
    const Case cases[] = {{"box x box (specialized)", Collider::makeBox({0.5f, 0.5f, 0.5f}), Collider::makeBox({0.5f, 0.5f, 0.5f})},
                          {"hull(box) x hull(box)", hullOf(boxCorners({0.5f, 0.5f, 0.5f})), hullOf(boxCorners({0.5f, 0.5f, 0.5f}))},
                          {"hull(32) x hull(32)", round, round},
                          {"hull(32) x box", round, Collider::makeBox({0.5f, 0.5f, 0.5f})},
                          {"capsule x box", Collider::makeCapsule(0.3f, 0.4f), Collider::makeBox({0.5f, 0.5f, 0.5f})},
                          {"capsule x hull(32)", Collider::makeCapsule(0.3f, 0.4f), round},
                          {"capsule x capsule", Collider::makeCapsule(0.3f, 0.4f), Collider::makeCapsule(0.3f, 0.4f)},
                          {"sphere x hull(32)", Collider::makeSphere(0.4f), round}};
    if (const ConvexHull* h = CollisionShapes::hull(round)) {
        std::cout << "hull(32): " << h->vertices.size() << " vertices, " << h->faces.size() << " faces, " << h->edges.size() << " edges\n";
    }
    for (const Case& c : cases) {
        std::vector<RigidBody> as(512), bs(512);
        for (usize i = 0; i < as.size(); ++i) {
            as[i].collider = c.a;
            bs[i].collider = c.b;
            as[i].rotation = Quat{uni(rng), uni(rng), uni(rng), uni(rng)}.normalized();
            bs[i].rotation = Quat{uni(rng), uni(rng), uni(rng), uni(rng)}.normalized();
            bs[i].position = Vec3{uni(rng), uni(rng), uni(rng)}.normalized() * 0.75f; // overlapping by a few centimetres
        }
        u32 hits = 0;
        const auto t0 = Clock::now();
        constexpr int kRounds = 40;
        for (int round2 = 0; round2 < kRounds; ++round2) {
            for (usize i = 0; i < as.size(); ++i) {
                ContactManifold m{};
                hits += Narrowphase::collide(as[i], bs[i], m) ? 1u : 0u;
            }
        }
        const f64 ns = std::chrono::duration<f64, std::nano>(Clock::now() - t0).count() / (kRounds * as.size());
        std::cout << std::format("  {:<26} {:8.0f} ns per pair ({}% hit)\n", c.name, ns, 100u * hits / (kRounds * static_cast<u32>(as.size())));
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
        if (std::strcmp(argv[i], "--bench") == 0) {
            bench();
            return 0;
        }
    }
    testHullConstruction();
    testMassProperties();
    testHullAgainstBoxOracle();
    testRestingOnTheFloor();
    testEveryTypeOnEveryType();
    testStacksAndEdges();
    testQueriesAgainstOracles();
    testWorldQueriesMixedTypes();
    testCharacterOnNewColliders();
    testCapsuleSensor();

    if (g_failures != 0) {
        std::cerr << g_failures << " collider check(s) failed\n";
        return 1;
    }
    std::cout << "Collider tests passed\n";
    return 0;
}
