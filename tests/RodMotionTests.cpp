// v0.6.7: the physical queries a blade needs (docs/V0_6_7_BLADE_COLLISION.md,
// Q1 to Q5), against references that share nothing with them but the exact
// distance between a segment and a body.
//
//   distance   closestSegmentBody is a true distance for every collider type:
//              its two witness points are that far apart, the body is wholly
//              behind the plane through its witness and the segment wholly in
//              front of the plane through the other (Q5: what conservative
//              advancement stands on)
//   signed     separationSegmentBody: moving the capsule by what it says takes
//              it out of the body (Q2)
//   cast       castRodMotion against the motion sampled at 4000 moments:
//              never past a body, never stopped where there is nothing, for
//              boxes, spheres, capsules, hulls and compounds, standing and
//              moving (Q1)
//   thin       a wall of 1 cm and a rod turning at 60 rad/s
//   slide      a rod that slides along a wall costs a handful of evaluations
//   start      beginning inside the skin, and beginning inside a body
//   filter     static geometry or what moves and is of some categories, in
//              one query; more than one body left out (Q3)
//   world      PhysicsWorld::castRodMotion: the first of several bodies
//
// `--report` prints the measurements.

#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <string>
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

struct Rng {
    u32 state{0x2545F491u};
    f32 next() noexcept { // [0, 1)
        state = state * 1664525u + 1013904223u;
        return static_cast<f32>(state >> 8u) * (1.0f / 16777216.0f);
    }
    f32 range(f32 lo, f32 hi) noexcept { return lo + (hi - lo) * next(); }
    Vec3 unit() noexcept {
        for (;;) {
            const Vec3 v{range(-1.0f, 1.0f), range(-1.0f, 1.0f), range(-1.0f, 1.0f)};
            const f32 len2 = v.lengthSquared();
            if (len2 > 0.01f && len2 <= 1.0f) {
                return v / std::sqrt(len2);
            }
        }
    }
    Quat rotation() noexcept { return Quat::fromAxisAngle(unit(), range(-3.1f, 3.1f)); }
};

enum class Kind : u32 { Box, ThinBox, Sphere, Capsule, Hull, Compound, Count };

const char* kindName(Kind kind) noexcept {
    switch (kind) {
        case Kind::Box:      return "box";
        case Kind::ThinBox:  return "thin box";
        case Kind::Sphere:   return "sphere";
        case Kind::Capsule:  return "capsule";
        case Kind::Hull:     return "hull";
        case Kind::Compound: return "compound";
        case Kind::Count:    break;
    }
    return "?";
}

struct Shapes {
    ShapeId hull{};
    ShapeId compound{};
    Shapes() {
        const Vec3 cloud[] = {{-0.3f, -0.2f, -0.25f}, {0.35f, -0.2f, -0.2f}, {0.3f, -0.15f, 0.3f}, {-0.25f, -0.2f, 0.3f},
                              {0.0f, 0.45f, 0.05f},  {0.2f, 0.25f, -0.2f},  {-0.2f, 0.2f, 0.2f}};
        hull = CollisionShapes::createHull(cloud).id;
        CompoundChild children[3]{};
        children[0].collider = Collider::makeBox({0.3f, 0.05f, 0.3f});
        children[1].collider = Collider::makeBox({0.04f, 0.3f, 0.04f});
        children[1].position = {0.2f, 0.3f, 0.2f};
        children[2].collider = Collider::makeSphere(0.12f);
        children[2].position = {-0.2f, 0.25f, -0.1f};
        compound = CollisionShapes::createCompound(children).id;
    }
    ~Shapes() {
        CollisionShapes::destroy(hull);
        CollisionShapes::destroy(compound);
    }
};

[[nodiscard]] RigidBody makeBody(Kind kind, const Shapes& shapes, const Vec3& position, const Quat& rotation, Rng& rng) {
    RigidBody body{};
    body.type     = BodyType::Dynamic;
    body.position = position;
    body.rotation = rotation;
    switch (kind) {
        case Kind::Box:      body.collider = Collider::makeBox({rng.range(0.1f, 0.5f), rng.range(0.1f, 0.5f), rng.range(0.1f, 0.5f)}); break;
        case Kind::ThinBox:  body.collider = Collider::makeBox({rng.range(0.4f, 1.2f), rng.range(0.4f, 1.2f), 0.005f}); break;
        case Kind::Sphere:   body.collider = Collider::makeSphere(rng.range(0.1f, 0.4f)); break;
        case Kind::Capsule:  body.collider = Collider::makeCapsule(rng.range(0.08f, 0.25f), rng.range(0.1f, 0.5f)); break;
        case Kind::Hull:     body.collider = CollisionShapes::collider(shapes.hull); break;
        case Kind::Compound: body.collider = CollisionShapes::collider(shapes.compound); break;
        case Kind::Count:    break;
    }
    return body;
}

// The convex parts of a body as bodies of their own.
void partsOf(const RigidBody& body, std::vector<RigidBody>& out) {
    out.clear();
    if (const CompoundShape* compound = CollisionShapes::compound(body.collider)) {
        for (const CompoundChild& child : compound->children) {
            RigidBody part{};
            part.collider = child.collider;
            part.position = body.position + body.rotation.rotate(child.position);
            part.rotation = body.rotation * child.rotation;
            out.push_back(part);
        }
        return;
    }
    out.push_back(body);
}

// Vertices of a box or hull part in the world (empty for round parts).
void verticesOf(const RigidBody& part, std::vector<Vec3>& out) {
    out.clear();
    if (part.collider.type == ColliderType::Box) {
        const Vec3 e = part.collider.halfExtents;
        for (int i = 0; i < 8; ++i) {
            const Vec3 corner{(i & 1) ? e.x : -e.x, (i & 2) ? e.y : -e.y, (i & 4) ? e.z : -e.z};
            out.push_back(part.position + part.rotation.rotate(corner));
        }
    } else if (const ConvexHull* hull = CollisionShapes::hull(part.collider)) {
        for (const Vec3& v : hull->vertices) {
            out.push_back(part.position + part.rotation.rotate(v));
        }
    }
}

// ---------------------------------------------------------------------------
// Q5: the distance is a distance
// ---------------------------------------------------------------------------
void testDistanceIsExact(const Shapes& shapes) {
    Rng rng{};
    std::vector<RigidBody> parts;
    std::vector<Vec3> vertices;
    u32 apart = 0;
    f32 worstBehind = 0.0f, worstFront = 0.0f, worstWitness = 0.0f;
    for (u32 trial = 0; trial < 6000u; ++trial) {
        const Kind kind      = static_cast<Kind>(trial % static_cast<u32>(Kind::Count));
        const RigidBody body = makeBody(kind, shapes, {rng.range(-1.0f, 1.0f), rng.range(-1.0f, 1.0f), rng.range(-1.0f, 1.0f)}, rng.rotation(), rng);
        const Vec3 a         = Vec3{rng.range(-1.5f, 1.5f), rng.range(-1.5f, 1.5f), rng.range(-1.5f, 1.5f)};
        const Vec3 b         = (trial % 7u == 0u) ? a : a + rng.unit() * rng.range(0.05f, 1.6f);
        const SpatialQuery::ClosestPoints whole = SpatialQuery::closestSegmentBody(body, a, b);
        partsOf(body, parts);
        f32 nearest = std::numeric_limits<f32>::infinity();
        for (const RigidBody& part : parts) {
            const SpatialQuery::ClosestPoints cp = SpatialQuery::closestSegmentBody(part, a, b);
            nearest = std::min(nearest, cp.distance);
            if (!(cp.distance > 1.0e-4f) || !cp.normalValid) {
                continue; // touching or inside: no closest feature to speak of
            }
            ++apart;
            const bool round = part.collider.type == ColliderType::Sphere || part.collider.type == ColliderType::Capsule;
            // The witnesses are that far apart, along the normal.
            worstWitness = std::max(worstWitness, std::fabs((cp.onSegment - cp.onBody).length() - cp.distance));
            AGI_EXPECT(Vec3::dot(cp.onSegment - cp.onBody, cp.normal) > cp.distance - 1.0e-4f);
            // The segment is wholly in front of the plane through its witness.
            const f32 front = std::min(Vec3::dot(a - cp.onSegment, cp.normal), Vec3::dot(b - cp.onSegment, cp.normal));
            worstFront      = std::max(worstFront, -front);
            // The part is wholly behind the plane through its own.
            if (round) {
                const Vec3 half = part.collider.type == ColliderType::Capsule
                    ? part.rotation.rotate({0.0f, part.collider.capsuleHalfHeight(), 0.0f}) : Vec3::zero();
                const f32 top = std::max(Vec3::dot(part.position + half - cp.onBody, cp.normal),
                                         Vec3::dot(part.position - half - cp.onBody, cp.normal)) + part.collider.radius;
                worstBehind = std::max(worstBehind, top);
            } else {
                verticesOf(part, vertices);
                for (const Vec3& v : vertices) {
                    worstBehind = std::max(worstBehind, Vec3::dot(v - cp.onBody, cp.normal));
                }
            }
        }
        // A compound answers with its nearest child.
        AGI_EXPECT(std::fabs(whole.distance - nearest) < 1.0e-5f || (whole.distance <= 0.0f && nearest <= 0.0f));
    }
    report(std::format("  distance: {} pairs apart | witnesses off by {:.2e} m at most | body past its plane by {:.2e} m | segment behind its plane by {:.2e} m",
                       apart, worstWitness, worstBehind, worstFront));
    AGI_EXPECT(apart > 3000u);
    AGI_EXPECT(worstWitness < 2.0e-5f);
    AGI_EXPECT(worstBehind < 5.0e-5f);
    AGI_EXPECT(worstFront < 5.0e-5f);
}

// ---------------------------------------------------------------------------
// Q2: the way out
// ---------------------------------------------------------------------------
void testSignedSeparation(const Shapes& shapes) {
    Rng rng{0x1234567u};
    std::vector<RigidBody> parts;
    u32 inside = 0, apart = 0;
    f32 deepest = 0.0f;
    for (u32 trial = 0; trial < 5000u; ++trial) {
        const Kind kind      = static_cast<Kind>(trial % static_cast<u32>(Kind::Compound)); // convex ones
        const RigidBody body = makeBody(kind, shapes, {rng.range(-0.3f, 0.3f), rng.range(-0.3f, 0.3f), rng.range(-0.3f, 0.3f)}, rng.rotation(), rng);
        const f32 radius     = rng.range(0.0f, 0.09f);
        const Vec3 a         = Vec3{rng.range(-0.6f, 0.6f), rng.range(-0.6f, 0.6f), rng.range(-0.6f, 0.6f)};
        const Vec3 b         = a + rng.unit() * rng.range(0.0f, 1.2f);
        const SegmentSeparation sep = SpatialQuery::separationSegmentBody(body, a, b, radius);
        AGI_EXPECT(sep.valid);
        AGI_EXPECT(std::fabs(sep.normal.length() - 1.0f) < 1.0e-3f);
        const bool touching = SpatialQuery::overlapCapsule(body, Capsule{a, b, radius});
        if (sep.separation > 1.0e-4f) {
            ++apart;
            AGI_EXPECT(!touching);
            // Apart: it is the distance, and coming closer by that much touches.
            const Vec3 in = sep.normal * -(sep.separation + 2.0e-3f);
            AGI_EXPECT(SpatialQuery::overlapCapsule(body, Capsule{a + in, b + in, radius}));
            continue;
        }
        if (sep.separation < -1.0e-4f) {
            ++inside;
            AGI_EXPECT(touching);
            deepest = std::max(deepest, -sep.separation);
            // Moving out by what it says, and a millimetre, leaves the body.
            const Vec3 out = sep.normal * (-sep.separation + 1.0e-3f);
            AGI_EXPECT(!SpatialQuery::overlapCapsule(body, Capsule{a + out, b + out, radius}));
            // And it is not a wild overestimate: a point of the capsule was that deep along the normal.
            AGI_EXPECT(-sep.separation < 2.0f);
        }
    }
    report(std::format("  signed: {} capsules apart, {} overlapping (deepest {:.1f} cm): every one leaves the body along the normal given", apart,
                       inside, deepest * 100.0f));
    AGI_EXPECT(inside > 800u && apart > 800u);

    // A compound: the child it is deepest in.
    RigidBody compound{};
    compound.collider = CollisionShapes::collider(shapes.compound);
    const Vec3 slab = CollisionShapes::compound(compound.collider)->children[0].position; // children are kept about the centre of mass
    const SegmentSeparation in = SpatialQuery::separationSegmentBody(compound, slab - Vec3{0.2f, 0.0f, 0.0f}, slab + Vec3{0.2f, 0.0f, 0.0f}, 0.02f);
    AGI_EXPECT(in.valid && in.separation < -0.02f);
    AGI_EXPECT(std::fabs(in.normal.y) > 0.99f); // out through the slab's face
    // A shape that no longer exists.
    RigidBody gone{};
    gone.collider = CollisionShapes::collider(ShapeId{});
    AGI_EXPECT(!SpatialQuery::separationSegmentBody(gone, {}, {1.0f, 0.0f, 0.0f}, 0.1f).valid);
}

// ---------------------------------------------------------------------------
// Q1: the cast against the motion sampled
// ---------------------------------------------------------------------------
constexpr RodSection kBladeSections[2] = {{0.0f, 1.35f, 0.0369f}, {-0.238f, 0.0f, 0.0865f}};

[[nodiscard]] RigidBody bodyAt(const RigidBody& body, const BodyStart* start, f32 t) {
    if (start == nullptr) {
        return body;
    }
    RigidBody moved = body;
    moved.position  = start->position + (body.position - start->position) * t;
    moved.rotation  = Quat::slerp(start->rotation, body.rotation, t);
    return moved;
}

// The least gap between any section and the body at time t.
[[nodiscard]] f32 gapAt(const RigidBody& body, const BodyStart* start, const RodMotion& motion, std::span<const RodSection> sections, f32 t) {
    const RigidBody now = bodyAt(body, start, t);
    f32 gap             = std::numeric_limits<f32>::infinity();
    for (const RodSection& s : sections) {
        gap = std::min(gap, SpatialQuery::closestSegmentBody(now, motion.pointAt(s.from, t), motion.pointAt(s.to, t)).distance - s.radius);
    }
    return gap;
}

struct CastTally {
    u32 casts{0}, stops{0}, clear{0}, overlaps{0}, exhausted{0};
    u32 steps{0}, mostSteps{0};
    f32 worstPast{0.0f};  // how far past its limit a section got before the stop (should be nothing)
    f32 worstEarly{0.0f}; // how far from its limit a stop was reported
};

void compareWithSamples(const RigidBody& body, const BodyStart* start, const RodMotion& motion, std::span<const RodSection> sections,
                        const RodCastParams& params, CastTally& tally) {
    RodCastHit hit{};
    const bool stopped = SpatialQuery::castRodMotion(body, start, motion, sections, params, hit);
    ++tally.casts;
    tally.steps    += hit.steps;
    tally.mostSteps = std::max(tally.mostSteps, hit.steps);
    AGI_EXPECT(stopped == hit.hit);

    const f32 gap0 = gapAt(body, start, motion, sections, 0.0f);
    if (gap0 < params.overlap) {
        ++tally.overlaps;
        AGI_EXPECT(hit.hit && hit.startOverlap && hit.time == 0.0f);
        return;
    }
    AGI_EXPECT(!hit.startOverlap);
    // Each section has its own limit; the least gap may not go under the least of them.
    f32 limit = params.skin;
    {
        const RigidBody now = bodyAt(body, start, 0.0f);
        for (const RodSection& s : sections) {
            const f32 g = SpatialQuery::closestSegmentBody(now, motion.pointAt(s.from, 0.0f), motion.pointAt(s.to, 0.0f)).distance - s.radius;
            limit       = std::min(limit, g - params.creep);
        }
    }
    constexpr u32 kSamples = 4000;
    const f32 until        = hit.hit ? hit.time : params.maxTime;
    f32 least              = gap0;
    for (u32 i = 1; i <= kSamples; ++i) {
        const f32 t = until * static_cast<f32>(i) / static_cast<f32>(kSamples);
        least       = std::min(least, gapAt(body, start, motion, sections, t));
    }
    tally.worstPast = std::max(tally.worstPast, limit - least);
    if (hit.hit) {
        ++tally.stops;
        tally.exhausted += hit.exhausted ? 1u : 0u;
        AGI_EXPECT(hit.time >= 0.0f && hit.time < params.maxTime);
        AGI_EXPECT(std::fabs(hit.normal.length() - 1.0f) < 1.0e-3f);
        if (!hit.exhausted) {
            // A stop is at its limit: the section that stopped is that close, there.
            const f32 here   = gapAt(body, start, motion, sections, hit.time);
            tally.worstEarly = std::max(tally.worstEarly, here - params.skin);
            AGI_EXPECT(std::fabs(hit.gap - here) < 2.0e-4f || hit.gap > here); // the reported gap is that of the section that stopped
        }
    } else {
        ++tally.clear;
    }
}

[[nodiscard]] RodMotion randomMotion(Rng& rng, f32 maxTurn, f32 maxTravel) {
    RodMotion m{};
    m.origin0 = {rng.range(-1.2f, 1.2f), rng.range(-1.2f, 1.2f), rng.range(-1.2f, 1.2f)};
    m.origin1 = m.origin0 + rng.unit() * rng.range(0.0f, maxTravel);
    m.axis0   = rng.unit();
    const Vec3 about = Vec3::cross(m.axis0, rng.unit()).normalized();
    m.axis1   = Quat::fromAxisAngle(about, rng.range(0.0f, maxTurn)).rotate(m.axis0).normalized();
    m.near0   = rng.range(0.24f, 0.45f);
    m.near1   = rng.range(0.24f, 0.45f);
    return m;
}

void testCastAgainstSamples(const Shapes& shapes) {
    Rng rng{0xBEEF01u};
    const RodCastParams params{};
    for (const bool moving : {false, true}) {
        for (u32 k = 0; k < static_cast<u32>(Kind::Count); ++k) {
            CastTally tally{};
            for (u32 trial = 0; trial < 700u; ++trial) {
                const RodMotion motion = randomMotion(rng, trial % 3u == 0u ? 1.0f : 0.3f, trial % 5u == 0u ? 0.0f : 0.25f);
                // Somewhere the rod gets to, more often than not: by where it is late in the motion.
                const Vec3 near        = motion.pointAt(rng.range(-0.2f, 1.35f), rng.range(0.6f, 1.0f)) + rng.unit() * rng.range(0.25f, 0.9f);
                const RigidBody body   = makeBody(static_cast<Kind>(k), shapes, near, rng.rotation(), rng);
                BodyStart start{};
                start.position = body.position - rng.unit() * rng.range(0.0f, 0.12f);
                start.rotation = (Quat::fromAxisAngle(rng.unit(), rng.range(0.0f, 0.2f)) * body.rotation).normalized();
                compareWithSamples(body, moving ? &start : nullptr, motion, kBladeSections, params, tally);
            }
            report(std::format("  cast, {:<8} {}: {} casts | {} stopped, {} clear, {} began overlapping, {} out of steps | {:.1f} evaluations a cast "
                               "({} at most) | past the limit by {:.2f} mm at most | a stop within {:.2f} mm of the skin",
                               kindName(static_cast<Kind>(k)), moving ? "moving  " : "standing", tally.casts, tally.stops, tally.clear, tally.overlaps,
                               tally.exhausted, static_cast<f32>(tally.steps) / static_cast<f32>(tally.casts), tally.mostSteps,
                               std::max(tally.worstPast, 0.0f) * 1000.0f, tally.worstEarly * 1000.0f));
            // Never past a body: no sampled moment before the stop (or of the whole motion, if clear) is under the limit.
            AGI_EXPECT(tally.worstPast < 1.5e-4f);
            // Never stopped where there is nothing: a stop is within the tolerance of the skin (or, for a rod that
            // began pressing in from just outside it, within the creep it is allowed).
            AGI_EXPECT(tally.worstEarly < std::max(params.tolerance, params.creep) + 1.5e-4f);
            AGI_EXPECT(tally.stops > 60u && tally.clear > 60u);
            // Running out of steps is allowed (it is safe), and rare.
            AGI_EXPECT(tally.exhausted * 20u <= tally.casts);
        }
    }
}

// ---------------------------------------------------------------------------
// A wall of 1 cm and a fast blade
// ---------------------------------------------------------------------------
void testThinWallFastBlade() {
    RigidBody wall{};
    wall.type     = BodyType::Static;
    wall.collider = Collider::makeBox({2.0f, 2.0f, 0.005f}); // 1 cm thick
    wall.position = {0.0f, 1.4f, 1.0f};
    const RodCastParams params{};
    u32 stops = 0, mostSteps = 0;
    f32 closest = 1.0f;
    // A level cut across the wall, from every starting angle, at 60 rad/s and 120 Hz and at 30 Hz.
    for (const f32 perCast : {0.5f, 2.0f}) {
        for (u32 i = 0; i < 400u; ++i) {
            const f32 yaw0 = math::radians(-80.0f + 0.37f * static_cast<f32>(i));
            RodMotion m{};
            m.origin0 = m.origin1 = {0.0f, 1.4f, 0.0f};
            m.axis0   = {std::sin(yaw0), 0.0f, std::cos(yaw0)};
            m.axis1   = {std::sin(yaw0 + perCast), 0.0f, std::cos(yaw0 + perCast)};
            m.near0 = m.near1 = 0.45f;
            RodCastHit hit{};
            const bool stopped = SpatialQuery::castRodMotion(wall, nullptr, m, kBladeSections, params, hit);
            // The tip reaches z = 1.8 cos(yaw): past the wall's near face (0.995) for |yaw| < 56.4 degrees.
            f32 least = 1.0f;
            for (u32 s = 0; s <= 2000u; ++s) {
                const f32 t = (stopped ? hit.time : 1.0f) * static_cast<f32>(s) / 2000.0f;
                least       = std::min(least, gapAt(wall, nullptr, m, kBladeSections, t));
            }
            const f32 start = gapAt(wall, nullptr, m, kBladeSections, 0.0f);
            if (start < params.overlap) {
                AGI_EXPECT(stopped && hit.startOverlap);
                continue;
            }
            closest   = std::min(closest, least);
            stops    += stopped ? 1u : 0u;
            mostSteps = std::max(mostSteps, hit.steps);
            AGI_EXPECT(least >= std::min(params.skin, start - params.creep) - 1.0e-4f);
            AGI_EXPECT(!hit.exhausted);
        }
    }
    report(std::format("  thin: a wall of 1 cm, the blade turning 0.5 and 2 rad a cast: {} stops, never closer than {:.2f} mm, {} evaluations at most",
                       stops, closest * 1000.0f, mostSteps));
    AGI_EXPECT(stops > 100u);
    AGI_EXPECT(closest > 0.0f);
}

// ---------------------------------------------------------------------------
// Sliding, starting close, starting inside, what is not a motion
// ---------------------------------------------------------------------------
void testSlideAndStart() {
    RigidBody wall{};
    wall.type     = BodyType::Static;
    wall.collider = Collider::makeBox({3.0f, 3.0f, 0.1f});
    wall.position = {0.0f, 0.0f, 1.1f}; // near face at z = 1
    const RodCastParams params{};
    const RodSection blade[1] = {{0.0f, 1.0f, 0.04f}};

    // Along the wall, 8 mm from it: clear, and cheap (the plane bound says "never").
    RodMotion slide{};
    slide.origin0 = {-1.0f, 0.0f, 1.0f - 0.04f - 0.008f};
    slide.origin1 = {0.5f, 0.3f, 1.0f - 0.04f - 0.008f};
    slide.axis0 = slide.axis1 = {1.0f, 0.0f, 0.0f};
    RodCastHit hit{};
    AGI_EXPECT(!SpatialQuery::castRodMotion(wall, nullptr, slide, blade, params, hit));
    AGI_EXPECT(hit.steps <= 2u);
    report(std::format("  slide: 1.5 m along a wall 8 mm away: clear in {} evaluation(s)", hit.steps));

    // Turning in the wall's plane while sliding: the same.
    slide.axis1 = Vec3{0.8f, 0.6f, 0.0f};
    AGI_EXPECT(!SpatialQuery::castRodMotion(wall, nullptr, slide, blade, params, hit));
    AGI_EXPECT(hit.steps <= 3u);

    // Inside the skin (2 mm from the wall): away and along are free, in is a stop at once.
    RodMotion close{};
    close.origin0 = {-0.5f, 0.0f, 1.0f - 0.04f - 0.002f};
    close.axis0 = close.axis1 = {1.0f, 0.0f, 0.0f};
    close.origin1 = close.origin0 + Vec3{0.0f, 0.0f, -0.3f};
    AGI_EXPECT(!SpatialQuery::castRodMotion(wall, nullptr, close, blade, params, hit)); // away
    close.origin1 = close.origin0 + Vec3{0.4f, 0.2f, 0.0f};
    AGI_EXPECT(!SpatialQuery::castRodMotion(wall, nullptr, close, blade, params, hit)); // along
    close.origin1 = close.origin0 + Vec3{0.0f, 0.0f, 0.05f};
    AGI_EXPECT(SpatialQuery::castRodMotion(wall, nullptr, close, blade, params, hit));  // in
    AGI_EXPECT(!hit.startOverlap && !hit.exhausted);
    AGI_EXPECT(hit.time == 0.0f);                                // it stays exactly where it began: pressing does not wear the gap down
    AGI_EXPECT(std::fabs(hit.gap - 0.002f) < 1.0e-5f);
    AGI_EXPECT(hit.normal.z < -0.99f);                           // from the wall towards the rod
    AGI_EXPECT(std::fabs(hit.point.z - 1.0f) < 1.0e-4f);         // on the wall's face

    // Inside the wall: an overlap, and the way out.
    RodMotion inside{};
    inside.origin0 = inside.origin1 = {0.0f, 0.0f, 0.4f};
    inside.axis0 = inside.axis1 = {0.0f, 0.0f, 1.0f}; // points into the wall: tip at z = 1.4
    AGI_EXPECT(SpatialQuery::castRodMotion(wall, nullptr, inside, blade, params, hit));
    AGI_EXPECT(hit.startOverlap && hit.time == 0.0f && hit.gap < 0.0f);
    AGI_EXPECT(std::fabs(hit.normal.z) > 0.99f); // out through a face of the slab
    {
        const Vec3 out = hit.normal * (-hit.gap + 1.0e-3f);
        AGI_EXPECT(!SpatialQuery::overlapCapsule(wall, Capsule{inside.pointAt(0.0f, 0.0f) + out, inside.pointAt(1.0f, 0.0f) + out, 0.04f}));
    }

    // No motion at all: clear, one look.
    RodMotion still{};
    still.origin0 = still.origin1 = {0.0f, 0.0f, 0.0f};
    still.axis0 = still.axis1 = {1.0f, 0.0f, 0.0f};
    AGI_EXPECT(!SpatialQuery::castRodMotion(wall, nullptr, still, blade, params, hit));
    AGI_EXPECT(hit.steps == 1u && hit.time == 1.0f);

    // More of a turn than is swept, and what is not a number: "do not move".
    RodMotion wide = still;
    wide.axis1     = Vec3{-0.9f, 0.436f, 0.0f}.normalized(); // 154 degrees
    AGI_EXPECT(SpatialQuery::castRodMotion(wall, nullptr, wide, blade, params, hit));
    AGI_EXPECT(hit.exhausted && hit.time == 0.0f);
    RodMotion broken = still;
    broken.origin1.x = std::numeric_limits<f32>::quiet_NaN();
    AGI_EXPECT(SpatialQuery::castRodMotion(wall, nullptr, broken, blade, params, hit));
    AGI_EXPECT(hit.exhausted && hit.time == 0.0f);
    // No sections: nothing to stop.
    AGI_EXPECT(!SpatialQuery::castRodMotion(wall, nullptr, still, {}, params, hit));

    // A door that swings into a blade that does not move: stopped by the door's motion alone.
    RigidBody door{};
    door.type     = BodyType::Kinematic;
    door.collider = Collider::makeBox({0.6f, 1.0f, 0.02f});
    const auto doorAt = [](f32 angle, Vec3& position, Quat& rotation) {
        rotation = Quat::fromAxisAngle({0.0f, 1.0f, 0.0f}, angle);
        position = Vec3{-0.6f, 0.0f, 0.5f} + rotation.rotate({0.6f, 0.0f, 0.0f}); // hinged at x = -0.6
    };
    BodyStart was{};
    doorAt(0.0f, was.position, was.rotation);
    doorAt(0.5f, door.position, door.rotation); // swings towards -z, where the blade is
    RodMotion held{};
    held.origin0 = held.origin1 = {0.2f, 0.0f, -0.6f};
    held.axis0 = held.axis1 = {0.0f, 0.0f, 1.0f}; // tip at z = 0.4, 10 cm before the door at rest
    AGI_EXPECT(SpatialQuery::castRodMotion(door, &was, held, blade, params, hit));
    AGI_EXPECT(!hit.startOverlap && hit.time > 0.05f && hit.time < 0.95f);
    const f32 doorStop = hit.time;
    AGI_EXPECT(!SpatialQuery::castRodMotion(door, nullptr, held, blade, params, hit) || hit.startOverlap); // standing where it ended: a different question
    report(std::format("  start: a door swinging 0.5 rad into a blade held still stops it at t = {:.3f}", doorStop));
}

// ---------------------------------------------------------------------------
// Q3 and the world query
// ---------------------------------------------------------------------------
void testFiltersAndWorld() {
    PhysicsWorld world{};
    const BodyHandle wall  = world.createBody(BodyType::Static, Collider::makeBox({1.0f, 1.0f, 0.05f}), PhysicsMaterial::stone(), {0.0f, 1.0f, 6.0f});
    const BodyHandle door  = world.createBody(BodyType::Kinematic, Collider::makeBox({1.0f, 1.0f, 0.05f}), PhysicsMaterial::wood(), {0.0f, 1.0f, 4.0f});
    const BodyHandle crate = world.createBody(BodyType::Dynamic, Collider::makeBox({0.3f, 0.3f, 0.3f}), PhysicsMaterial::wood(), {0.0f, 1.0f, 2.0f});
    const BodyHandle ball  = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::wood(), {0.0f, 1.0f, 1.0f});
    world.setCollisionFilter(door, CollisionFilter{kBarrierCollisionCategory | 1u, 0xFFFFFFFFu});
    for (const BodyHandle h : {crate, ball}) {
        world.getBodyMut(h)->gravityScale = 0.0f;
    }
    const Vec3 from{0.0f, 1.0f, 0.0f};
    const Vec3 ahead{0.0f, 0.0f, 1.0f};

    // Everything: the ball first.
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, QueryFilter{}).body == ball);
    // Static geometry, or what moves and is a barrier: the door, past the ball and the crate. One query.
    QueryFilter sight{};
    sight.movingCategoryBits = kBarrierCollisionCategory;
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, sight).body == door);
    sight.ignoreBody = door;
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, sight).body == wall);
    // No moving body at all (0): only the static wall, as bodyTypes = static would give.
    QueryFilter statics{};
    statics.movingCategoryBits = 0u;
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, statics).body == wall);
    // More than one body left out.
    QueryFilter leave{};
    leave.ignoreBody    = ball;
    leave.ignoreMore[0] = crate;
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, leave).body == door);
    leave.ignoreMore[1] = door;
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, leave).body == wall);
    leave.ignoreMore[2] = wall;
    AGI_EXPECT(!world.raycast(from, ahead, 10.0f, leave).hit);
    // The same in the overlap and cast queries.
    std::vector<BodyHandle> found;
    AGI_EXPECT(world.overlapAabb(AABB{{-2.0f, 0.0f, 0.0f}, {2.0f, 2.0f, 7.0f}}, found, sight) == 1u && found[0] == wall);
    AGI_EXPECT(world.sphereCast(from, 0.1f, ahead, 10.0f, statics).body == wall);
    // A list that begins with a null handle is empty.
    QueryFilter none{};
    none.ignoreMore[1] = ball;
    AGI_EXPECT(world.raycast(from, ahead, 10.0f, none).body == ball);

    // The world query: a rod pushed along z meets the ball first, then (ball left out) the crate.
    const RodSection rod[1] = {{0.0f, 0.5f, 0.05f}};
    RodMotion push{};
    push.origin0 = {0.0f, 1.0f, -0.5f};
    push.origin1 = {0.0f, 1.0f, 5.0f};
    push.axis0 = push.axis1 = ahead;
    std::vector<BodyHandle> scratch;
    scratch.reserve(16);
    const RodCastParams params{};
    RodCastHit hit = world.castRodMotion(push, rod, params, scratch, {});
    AGI_EXPECT(hit.hit && hit.body == ball);
    // The tip (z = origin + 0.5) stops skin + radius before the ball's surface (z = 0.8).
    AGI_EXPECT(std::fabs((-0.5f + 5.5f * hit.time + 0.5f) - (0.8f - 0.05f - params.skin)) < 5.0e-4f);
    QueryFilter past{};
    past.ignoreBody = ball;
    hit = world.castRodMotion(push, rod, params, scratch, past);
    AGI_EXPECT(hit.hit && hit.body == crate && std::fabs(hit.normal.z + 1.0f) < 1.0e-3f);
    past.ignoreMore[0] = crate;
    hit = world.castRodMotion(push, rod, params, scratch, past);
    AGI_EXPECT(hit.hit && hit.body == door);
    // Turning away from everything: clear, time 1.
    RodMotion away{};
    away.origin0 = away.origin1 = {0.0f, 3.5f, 0.0f};
    away.axis0   = {0.0f, 1.0f, 0.0f};
    away.axis1   = {1.0f, 0.0f, 0.0f};
    hit = world.castRodMotion(away, rod, params, scratch, {});
    AGI_EXPECT(!hit.hit && hit.time == 1.0f && hit.steps == 0u);
    // Begun inside two bodies: the one it is deepest in.
    RodMotion through{};
    through.origin0 = through.origin1 = {0.0f, 1.0f, 0.75f};
    through.axis0 = through.axis1 = ahead; // from inside the ball's reach to the crate's heart
    const RodSection longRod[1] = {{0.0f, 1.25f, 0.05f}};
    hit = world.castRodMotion(through, longRod, params, scratch, {});
    AGI_EXPECT(hit.hit && hit.startOverlap && hit.time == 0.0f && (hit.body == crate || hit.body == ball));

    // What the cast bounds: every sampled point of the motion, and its radius.
    Rng rng{77u};
    for (u32 trial = 0; trial < 300u; ++trial) {
        const RodMotion m = randomMotion(rng, 2.0f, 1.0f);
        const AABB box    = SpatialQuery::rodMotionBounds(m, kBladeSections, 0.0f);
        for (u32 s = 0; s <= 50u; ++s) {
            const f32 t = static_cast<f32>(s) / 50.0f;
            for (const RodSection& section : kBladeSections) {
                for (const f32 along : {section.from, section.to}) {
                    const Vec3 p = m.pointAt(along, t);
                    AGI_EXPECT(p.x - section.radius >= box.min.x - 1.0e-5f && p.x + section.radius <= box.max.x + 1.0e-5f);
                    AGI_EXPECT(p.y - section.radius >= box.min.y - 1.0e-5f && p.y + section.radius <= box.max.y + 1.0e-5f);
                    AGI_EXPECT(p.z - section.radius >= box.min.z - 1.0e-5f && p.z + section.radius <= box.max.z + 1.0e-5f);
                }
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    report("\n== A rod in general motion: the queries of v0.6.7 ==");
    {
        const Shapes shapes{};
        AGI_EXPECT(!shapes.hull.isNull() && !shapes.compound.isNull());
        testDistanceIsExact(shapes);
        testSignedSeparation(shapes);
        testCastAgainstSamples(shapes);
    }
    testThinWallFastBlade();
    testSlideAndStart();
    testFiltersAndWorld();

    if (g_failures != 0) {
        std::cerr << g_failures << " rod motion check(s) failed\n";
        return 1;
    }
    std::cout << "Rod motion tests passed\n";
    return 0;
}
