// AGI Elements (v0.6.2): the matter side of fire, frost, water, electricity and
// wind, over the real PhysicsWorld and CharacterController. `--report` prints
// the measurements; `--bench` times a busy update.

#include "agi/Engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::elements;
using namespace agi::arcana;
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

constexpr f32 kDt  = 1.0f / 120.0f;
constexpr f32 kNaN = std::numeric_limits<f32>::quiet_NaN();
constexpr f32 kInf = std::numeric_limits<f32>::infinity();

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

// A stone floor (too large to be an object: it is ground) and whatever a test puts on it.
struct Lab {
    PhysicsWorld world{};
    ElementWorld elements{world};
    BodyHandle   floor{};
    f32          dt{kDt};

    Lab() {
        world.config().fixedDeltaTime = kDt;
        floor = world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    }
    BodyHandle box(const Vec3& center, f32 half, const PhysicsMaterial& material, BodyType type = BodyType::Dynamic) {
        return world.createBody(type, Collider::makeBox({half, half, half}), material, center);
    }
    void tick() {
        elements.update(dt);
        world.stepFixed(dt);
    }
    void run(f32 seconds) {
        const int ticks = static_cast<int>(std::lround(seconds / dt));
        for (int i = 0; i < ticks; ++i) tick();
    }
    [[nodiscard]] ObjectView view(BodyHandle body) const { return elements.inspect(body); }
    [[nodiscard]] f32 temperature(BodyHandle body) const { return elements.inspect(body).temperature; }
    HeatSourceHandle fire(const Vec3& at, f32 seconds = 0.0f, u32 owner = 7u) {
        HeatSourceDesc desc{};
        desc.position = at;
        desc.duration = seconds;
        desc.by       = {owner, owner};
        return elements.addHeatSource(desc);
    }
    HeatSourceHandle frost(const Vec3& at, f32 seconds = 0.0f, u32 owner = 7u) {
        HeatSourceDesc desc{};
        desc.position    = at;
        desc.temperature = -150.0f;
        desc.duration    = seconds;
        desc.by          = {owner, owner};
        return elements.addHeatSource(desc);
    }
};

// ---------------------------------------------------------------------------
// The same heat, three substances (experiment C)
// ---------------------------------------------------------------------------
void testMaterialsUnderTheSameHeat() {
    Lab lab;
    // Three half-metre cubes, far enough apart not to heat one another.
    const BodyHandle wood  = lab.box({-4.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    const BodyHandle stone = lab.box({0.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::stone());
    const BodyHandle metal = lab.box({4.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::metal());
    lab.run(0.5f);
    AGI_EXPECT(lab.elements.objects().empty()); // nothing acts on them: no state is kept at all
    AGI_EXPECT(!lab.view(wood).tracked && lab.view(wood).known && lab.view(wood).substance == Substance::Wood);
    AGI_EXPECT(lab.temperature(wood) == 15.0f && lab.temperature(metal) == 15.0f);

    // The same source over each, for four seconds.
    for (const f32 x : {-4.0f, 0.0f, 4.0f}) {
        lab.fire({x, 0.6f, 0.0f}, 4.0f);
    }
    f32 woodAt = 0.0f;
    for (int i = 0; i < 480; ++i) {
        lab.tick();
        if (woodAt == 0.0f && lab.view(wood).burning) {
            woodAt = static_cast<f32>(i + 1) * kDt;
        }
    }
    const ObjectView w = lab.view(wood), s = lab.view(stone), m = lab.view(metal);
    report(std::format("same source for 4 s: wood {:.0f} C (caught at {:.2f} s), stone {:.0f} C, metal {:.1f} C", w.temperature, woodAt,
                       s.temperature, m.temperature));
    AGI_EXPECT(w.burning && woodAt > 0.3f && woodAt < 3.5f); // wood caught while the source was there
    AGI_EXPECT(!s.burning && !m.burning);                    // not everything is fuel
    AGI_EXPECT(s.temperature > 80.0f && s.temperature < 400.0f);
    AGI_EXPECT(m.temperature > 16.0f && m.temperature < 60.0f && m.temperature < 0.5f * s.temperature); // deep and heavy: slow
    AGI_EXPECT(lab.elements.heatSources().empty());          // the sources ran their time

    // The source is gone. Wood goes on burning by itself; stone cools; metal keeps what little it got for longer.
    lab.run(10.0f);
    const ObjectView w2 = lab.view(wood), s2 = lab.view(stone), m2 = lab.view(metal);
    report(std::format("10 s after the source ended: wood {:.0f} C {} fuel {:.2f}, stone {:.0f} C, metal {:.1f} C", w2.temperature,
                       w2.burning ? "burning" : "out", w2.fuel, s2.temperature, m2.temperature));
    AGI_EXPECT(w2.burning && w2.fuel < w.fuel && w2.temperature > 500.0f);
    AGI_EXPECT(s2.temperature < s.temperature - 5.0f && !s2.burning);
    AGI_EXPECT(lab.elements.stats().burning == 1u);
    // Who lit it is remembered by the fire itself.
    const ElementObject* burning = lab.elements.get(lab.elements.objectOf(wood));
    AGI_EXPECT(burning != nullptr && burning->ignitedBy.owner == 7u && burning->ignitedBy.origin == 7u);

    // A fire has an end: the fuel runs out, the body is charred and does not catch again.
    f32 burntAt = 0.0f;
    for (int i = 0; i < 120 * 240 && burntAt == 0.0f; ++i) {
        lab.tick();
        if (!lab.view(wood).burning) {
            burntAt = 14.0f + static_cast<f32>(i + 1) * kDt;
        }
    }
    report(std::format("the half-metre crate burnt out {:.0f} s after it caught", burntAt - woodAt));
    AGI_EXPECT(burntAt > 20.0f && burntAt < 200.0f && lab.view(wood).charred && lab.view(wood).fuel == 0.0f);
    lab.fire({-4.0f, 0.6f, 0.0f}, 6.0f);
    lab.run(6.5f);
    AGI_EXPECT(!lab.view(wood).burning && lab.elements.stats().burning == 0u);
    // Stone comes back to rest in minutes and its state is then dropped; the
    // deep, heavy metal is still giving back what little it took.
    const f32 metalWarm = lab.temperature(metal);
    lab.run(1500.0f);
    report(std::format("25 min later: {} records ({} active), stone {:.1f} C ({}), metal {:.1f} C", lab.elements.stats().objects,
                       lab.elements.stats().activeObjects, lab.temperature(stone), lab.view(stone).tracked ? "tracked" : "forgotten",
                       lab.temperature(metal)));
    AGI_EXPECT(!lab.view(stone).tracked && lab.temperature(stone) == 15.0f);
    AGI_EXPECT(lab.view(wood).tracked && lab.view(wood).charred && lab.temperature(wood) == 15.0f); // remembered: it is burnt
    AGI_EXPECT(lab.temperature(metal) < metalWarm && lab.temperature(metal) >= 15.0f);
    AGI_EXPECT(lab.elements.stats().activeObjects <= 1u && lab.elements.stats().objects <= 2u);
}

// ---------------------------------------------------------------------------
// Water and fire
// ---------------------------------------------------------------------------
void testWaterAndFire() {
    Lab lab;
    const BodyHandle dry = lab.box({-3.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    const BodyHandle wet = lab.box({3.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    lab.run(0.3f);
    // Soak one of them.
    const f32 placed = lab.elements.addWater({3.0f, 0.6f, 0.0f}, 0.8f, 6.0f, 0.5f);
    AGI_EXPECT(placed > 5.0f && placed <= 6.0f + 1.0e-3f);
    const ObjectView soaked = lab.view(wet);
    report(std::format("6 kg of water over a crate: {:.2f} kg on it (wetness {:.2f}), {} puddle(s)", soaked.water, soaked.wetness,
                       lab.elements.patches().size()));
    AGI_EXPECT(soaked.water > 1.0f && soaked.wetness > 0.5f && lab.elements.patches().size() == 1u);
    AGI_EXPECT(lab.view(dry).water == 0.0f);

    // The same heat on both: the dry one catches, the wet one spends the heat boiling its water.
    lab.fire({-3.0f, 0.6f, 0.0f}, 4.0f);
    lab.fire({3.0f, 0.6f, 0.0f}, 4.0f);
    lab.run(4.0f);
    const ObjectView a = lab.view(dry), b = lab.view(wet);
    report(std::format("4 s of the same fire: dry {:.0f} C {}, wet {:.0f} C {} with {:.2f} kg of water left", a.temperature,
                       a.burning ? "burning" : "not burning", b.temperature, b.burning ? "burning" : "not burning", b.water));
    AGI_EXPECT(a.burning && !b.burning && b.water < soaked.water && b.temperature < 300.0f);

    // Water puts out the one that burns: enough of it, at once.
    lab.run(6.0f); // an established fire
    AGI_EXPECT(lab.view(dry).burning && lab.view(dry).flame > 0.9f);
    lab.elements.addWater({-3.0f, 0.6f, 0.0f}, 0.8f, 8.0f, 0.5f);
    f32 outAt = -1.0f;
    for (int i = 0; i < 600 && outAt < 0.0f; ++i) {
        lab.tick();
        if (!lab.view(dry).burning) {
            outAt = static_cast<f32>(i + 1) * kDt;
        }
    }
    report(std::format("8 kg of water on the burning crate: out after {:.2f} s, fuel left {:.2f}", outAt, lab.view(dry).fuel));
    AGI_EXPECT(outAt >= 0.0f && outAt < 3.0f && lab.view(dry).fuel > 0.3f && !lab.view(dry).charred);

    // A little water on an established fire is boiled off and the fire goes on.
    const BodyHandle third = lab.box({0.0f, 0.25f, 6.0f}, 0.25f, PhysicsMaterial::wood());
    lab.fire({0.0f, 0.6f, 6.0f}, 4.0f);
    lab.run(10.0f);
    AGI_EXPECT(lab.view(third).burning);
    lab.elements.addWater({0.0f, 0.6f, 6.0f}, 0.8f, 0.2f, 0.5f);
    lab.run(3.0f);
    AGI_EXPECT(lab.view(third).burning && lab.view(third).water == 0.0f);

    // What is wet dries by itself, and the puddle on the ground stays.
    lab.run(400.0f);
    report(std::format("400 s later: wet crate {:.3f} kg of water, puddles {}", lab.view(wet).water, lab.elements.patches().size()));
    AGI_EXPECT(lab.view(wet).water == 0.0f && !lab.elements.patches().empty());
}

// ---------------------------------------------------------------------------
// Fire spreads by heat, and only so far
// ---------------------------------------------------------------------------
void testSpreadIsBounded() {
    Lab lab;
    // Four crates in a row, touching; a fifth two metres past the last.
    std::vector<BodyHandle> row;
    for (int i = 0; i < 4; ++i) {
        row.push_back(lab.box({0.52f * static_cast<f32>(i), 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood()));
    }
    const BodyHandle apart = lab.box({0.52f * 3.0f + 2.6f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    const BodyHandle stone = lab.box({0.0f, 0.25f, 0.52f}, 0.25f, PhysicsMaterial::stone()); // touching the first, and not fuel
    lab.run(0.5f);
    lab.fire({-0.3f, 0.5f, 0.0f}, 3.0f, 3u);
    std::array<f32, 4> caught{};
    u32 peak = 0;
    for (int i = 0; i < 120 * 90; ++i) {
        lab.tick();
        for (usize k = 0; k < 4; ++k) {
            if (caught[k] == 0.0f && lab.view(row[k]).burning) {
                caught[k] = static_cast<f32>(i + 1) * kDt;
            }
        }
        peak = std::max(peak, lab.elements.stats().burning);
    }
    report(std::format("row of four crates: caught at {:.1f}, {:.1f}, {:.1f}, {:.1f} s; peak {} alight; {} queries in the last tick",
                       caught[0], caught[1], caught[2], caught[3], peak, lab.elements.stats().spatialQueries));
    AGI_EXPECT(caught[0] > 0.0f && caught[1] > caught[0] && caught[2] > caught[1] && caught[3] > caught[2]);
    AGI_EXPECT(!lab.view(apart).burning && !lab.view(apart).charred); // out of reach of any flame: it never caught
    AGI_EXPECT(!lab.view(stone).burning && lab.view(stone).temperature > 40.0f); // heated by its neighbour, not set alight
    // The fire answers to whoever lit the first crate, all the way down the row.
    const ElementObject* last = lab.elements.get(lab.elements.objectOf(row[3]));
    AGI_EXPECT(last != nullptr && last->ignitedBy.owner == 3u);

    // The number of bodies alight at once is bounded.
    Lab crowded;
    crowded.elements.config().maxBurning = 3u;
    std::vector<BodyHandle> many;
    for (int i = 0; i < 8; ++i) {
        many.push_back(crowded.box({0.52f * static_cast<f32>(i), 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood()));
    }
    crowded.run(0.3f);
    for (int i = 0; i < 8; ++i) {
        crowded.fire({0.52f * static_cast<f32>(i), 0.6f, 0.0f}, 5.0f);
    }
    u32 most = 0;
    for (int i = 0; i < 600; ++i) {
        crowded.tick();
        most = std::max(most, crowded.elements.stats().burning);
    }
    report(std::format("eight crates heated with room for three fires: peak {} alight, {} ignitions refused", most,
                       crowded.elements.stats().ignitionsRefused));
    AGI_EXPECT(most == 3u && crowded.elements.stats().ignitionsRefused >= 5u && crowded.elements.stats().ignitionsRefused <= 16u);
}

// ---------------------------------------------------------------------------
// Water, cold, grip (experiment B)
// ---------------------------------------------------------------------------
void testFreezeSlideThaw() {
    Lab lab;
    const usize bodiesBefore = lab.world.bodyCount();
    // A wet floor: 2 mm of water over a disc of 1.6 m.
    const f32 radius       = 1.6f;
    const f32 kilograms    = 2.0f * math::kPi * radius * radius;
    const PatchHandle pool = lab.elements.addPatch({0.0f, 0.0f, 0.0f}, radius, kilograms, 0.6f, 15.0f);
    AGI_EXPECT(!pool.isNull() && lab.elements.patchAt({0.5f, 0.0f, 0.5f}) == pool && lab.elements.patchAt({5.0f, 0.0f, 0.0f}).isNull());
    lab.run(1.0f);
    AGI_EXPECT(!lab.elements.get(pool)->frozen() && lab.world.bodyCount() == bodiesBefore);

    // The character walks on wet stone as on dry stone.
    CharacterController walker(lab.world);
    walker.teleport({-1.0f, 0.02f, 0.0f});
    CharacterInput forward{};
    forward.move = {1.0f, 0.0f, 0.0f};
    const auto stopDistance = [&](CharacterController& c) {
        for (int i = 0; i < 90; ++i) { // up to speed
            c.update(forward, kDt);
            lab.tick();
        }
        const Vec3 from = c.position();
        const f32 speed = c.velocity().length();
        int ticks       = 0;
        while (c.velocity().length() > 0.05f && ticks < 1200) {
            c.update({}, kDt);
            lab.tick();
            ++ticks;
        }
        return std::pair<f32, f32>{(c.position() - from).length(), speed};
    };
    const auto [dryStop, drySpeed] = stopDistance(walker);
    AGI_EXPECT(walker.groundTraction() == 1.0f);

    // Cold over the water: it freezes, and the ice is a body the solver knows.
    lab.frost({0.0f, 0.3f, 0.0f}, 5.0f);
    f32 frozeAt = 0.0f;
    for (int i = 0; i < 600; ++i) {
        lab.tick();
        if (frozeAt == 0.0f && lab.elements.get(pool)->frozen()) {
            frozeAt = static_cast<f32>(i + 1) * kDt;
        }
    }
    const SurfacePatch frozen = *lab.elements.get(pool);
    report(std::format("frost over 2 mm of water: slab of ice after {:.2f} s; after 5 s {:.1f} kg ice, {:.1f} kg water, {:.1f} C", frozeAt,
                       frozen.ice, frozen.water, frozen.temperature));
    AGI_EXPECT(frozeAt > 0.2f && frozeAt < 4.5f && frozen.frozen() && lab.world.isAlive(frozen.slab));
    AGI_EXPECT(lab.world.bodyCount() == bodiesBefore + 1u + 4u); // the slab, and the walker's proxies
    // A wide sheet of ice next to it, for what follows: 12 m across.
    const PatchHandle sheet = lab.elements.addPatch({0.0f, 0.0f, 12.0f}, 6.0f, 20.0f * math::kPi * 36.0f, 0.5f, -6.0f);
    lab.run(0.2f);
    const BodyHandle sheetSlab = lab.elements.get(sheet)->slab;
    AGI_EXPECT(lab.elements.get(sheet)->frozen() && lab.world.isAlive(sheetSlab));
    AGI_EXPECT(lab.elements.patchOfSlab(frozen.slab) == pool && lab.elements.stats().frozenPatches == 2u);
    AGI_EXPECT(lab.world.getBody(frozen.slab)->material.substance == Substance::Ice);

    // The same walk on the ice: the grip is that of ice, so it starts and stops slowly.
    CharacterController skater(lab.world);
    skater.teleport({-3.5f, 0.05f, 12.0f});
    for (int i = 0; i < 30; ++i) {
        skater.update({}, kDt);
        lab.tick();
    }
    AGI_EXPECT(skater.isGrounded() && skater.groundBody() == sheetSlab);
    const auto [iceStop, iceSpeed] = stopDistance(skater);
    report(std::format("character: on stone {:.2f} m/s, stops in {:.2f} m; on ice {:.2f} m/s after the same push, stops in {:.2f} m (grip {:.2f})",
                       drySpeed, dryStop, iceSpeed, iceStop, skater.groundTraction()));
    AGI_EXPECT(skater.groundTraction() < 0.2f && iceSpeed < 0.9f * drySpeed && iceStop > 4.0f * dryStop);

    // A crate pushed across stone and the same crate pushed across the ice.
    const auto slide = [&](const Vec3& from) {
        const BodyHandle crate = lab.box(from, 0.2f, PhysicsMaterial::wood());
        lab.run(0.6f);
        lab.world.getBodyMut(crate)->applyImpulse(Vec3{1.0f, 0.0f, 0.0f} * (lab.world.getBody(crate)->mass * 3.0f));
        const f32 start = lab.world.getBody(crate)->position.x;
        lab.run(3.0f);
        const f32 travelled = lab.world.getBody(crate)->position.x - start;
        lab.world.removeBody(crate);
        return travelled;
    };
    const f32 onStone = slide({-3.5f, 0.22f, -8.0f});
    const f32 onIce   = slide({-3.5f, 0.24f, 13.5f});
    report(std::format("a 21 kg crate given 3 m/s: {:.2f} m on stone, {:.2f} m on the ice", onStone, onIce));
    AGI_EXPECT(onIce > 2.0f * onStone);

    // Heat takes the ice away again; the water is still there.
    lab.fire({0.0f, 0.3f, 0.0f}, 6.0f);
    f32 thawedAt = 0.0f;
    for (int i = 0; i < 720; ++i) {
        lab.tick();
        if (thawedAt == 0.0f && !lab.elements.get(pool)->frozen()) {
            thawedAt = static_cast<f32>(i + 1) * kDt;
        }
    }
    const SurfacePatch* thawed = lab.elements.get(pool);
    report(std::format("fire over the ice: thawed after {:.2f} s; {:.1f} kg of water left of {:.1f}", thawedAt, thawed != nullptr ? thawed->water : 0.0f,
                       kilograms));
    AGI_EXPECT(thawedAt > 0.1f && thawed != nullptr && !thawed->frozen() && thawed->slab.isNull() && thawed->water > 1.0f);
    AGI_EXPECT(lab.elements.stats().frozenPatches == 1u); // the wide sheet, untouched by that fire
    AGI_EXPECT(!lab.world.isAlive(frozen.slab));
    // Off the ice, the character has its grip back at once.
    skater.teleport({-3.5f, 0.05f, -8.0f});
    for (int i = 0; i < 30; ++i) {
        skater.update({}, kDt);
        lab.tick();
    }
    AGI_EXPECT(skater.isGrounded() && skater.groundBody() == lab.floor && skater.groundTraction() == 1.0f);
}

// ---------------------------------------------------------------------------
// Ice melts into water that stays (experiment A, first half)
// ---------------------------------------------------------------------------
void testIceMeltsIntoWater() {
    Lab lab;
    const BodyHandle block = lab.box({0.0f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::ice());
    const f32 mass         = lab.world.getBody(block)->mass;
    lab.run(1.0f);
    AGI_EXPECT(lab.elements.objects().empty() && lab.elements.patches().empty()); // a block of ice at rest stays as it is
    AGI_EXPECT(lab.view(block).substance == Substance::Ice && near(lab.view(block).ice, mass, 0.01f) && lab.view(block).temperature == 0.0f);

    lab.fire({0.0f, 0.5f, 0.0f}, 4.0f, 9u);
    lab.run(4.0f);
    const ObjectView afterOne = lab.view(block);
    const f32 poolOne         = lab.elements.patches().empty() ? 0.0f : lab.elements.patches()[0].water;
    report(std::format("a {:.0f} kg block of ice under 4 s of fire: {:.0f}% left, collider {:.3f} m, {:.1f} kg on the ground", mass,
                       100.0f * afterOne.massFraction, lab.world.getBody(block)->collider.halfExtents.x, poolOne));
    AGI_EXPECT(afterOne.massFraction < 0.95f && afterOne.massFraction > 0.05f && poolOne > 1.0f);
    AGI_EXPECT(lab.world.getBody(block)->collider.halfExtents.x < 0.2f && lab.world.getBody(block)->mass < mass);
    AGI_EXPECT(near(lab.elements.massFraction(block), afterOne.massFraction, 1.0e-6f));
    // No more heat: the melting stops, the water stays, and it is meltwater (a poor conductor).
    lab.run(20.0f);
    AGI_EXPECT(near(lab.view(block).massFraction, afterOne.massFraction, 0.02f));
    AGI_EXPECT(lab.elements.patches().size() == 1u && lab.elements.patches()[0].water > 0.7f * poolOne); // warm water: some of it steams off
    AGI_EXPECT(near(lab.elements.patches()[0].conductivity, lab.elements.config().conductivityMeltwater, 1.0e-3f));

    // Heat until nothing is left: the block is gone (parked), all of it is water.
    lab.fire({0.0f, 0.4f, 0.0f}, 0.0f, 9u);
    int ticks = 0;
    while (!lab.view(block).consumed && ticks < 120 * 60) {
        lab.tick();
        ++ticks;
    }
    f32 water = 0.0f;
    for (const SurfacePatch& patch : lab.elements.patches()) {
        water += patch.water;
    }
    report(std::format("melted away after {:.1f} more s of fire: {:.1f} kg of water on the ground, {:.1f} kg boiled or ran off",
                       static_cast<f32>(ticks) * kDt, water, mass - water));
    AGI_EXPECT(lab.view(block).consumed && lab.elements.massFraction(block) == 0.0f);
    const RaycastHit ray = lab.world.raycast({0.0f, 2.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 5.0f);
    AGI_EXPECT(ray.hit && ray.body == lab.floor); // nothing is in the way any more
    AGI_EXPECT(water > 0.2f * mass);

    // Reset: the block is whole again, where it is, and the ground is dry.
    lab.elements.reset();
    AGI_EXPECT(lab.elements.patches().empty() && lab.elements.heatSources().empty());
    AGI_EXPECT(!lab.view(block).consumed && lab.elements.massFraction(block) == 1.0f);
    AGI_EXPECT(near(lab.world.getBody(block)->mass, mass, 1.0e-3f) && near(lab.world.getBody(block)->collider.halfExtents.x, 0.2f, 1.0e-6f));
    const RaycastHit again = lab.world.raycast(lab.world.getBody(block)->position + Vec3{0.0f, 2.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 5.0f);
    AGI_EXPECT(again.hit && again.body == block);
}

// ---------------------------------------------------------------------------
// Charge goes where matter lets it
// ---------------------------------------------------------------------------
[[nodiscard]] const ElectricHit* hitOn(const ElementWorld& elements, BodyHandle body) {
    for (const ElectricHit& hit : elements.electricHits()) {
        if (hit.body == body) {
            return &hit;
        }
    }
    return nullptr;
}

void testConduction() {
    Lab lab;
    // metal - metal - metal - wood - metal, touching in a row.
    const auto place = [&](int i, const PhysicsMaterial& material) {
        return lab.box({0.42f * static_cast<f32>(i), 0.2f, 0.0f}, 0.2f, material);
    };
    const BodyHandle m0 = place(0, PhysicsMaterial::metal());
    const BodyHandle m1 = place(1, PhysicsMaterial::metal());
    const BodyHandle m2 = place(2, PhysicsMaterial::metal());
    const BodyHandle w3 = place(3, PhysicsMaterial::wood());
    const BodyHandle m4 = place(4, PhysicsMaterial::metal());
    lab.run(1.0f);

    DischargeDesc strike{};
    strike.point  = lab.world.getBody(m0)->position;
    strike.body   = m0;
    strike.charge = 100.0f;
    strike.by     = {5u, 6u};
    AGI_EXPECT(lab.elements.discharge(strike));
    AGI_EXPECT(lab.elements.electricHits().empty()); // resolved by the update, not by the call
    lab.tick();
    const ElectricHit* h0 = hitOn(lab.elements, m0);
    const ElectricHit* h1 = hitOn(lab.elements, m1);
    const ElectricHit* h2 = hitOn(lab.elements, m2);
    AGI_EXPECT(h0 != nullptr && h1 != nullptr && h2 != nullptr);
    AGI_EXPECT(hitOn(lab.elements, w3) == nullptr && hitOn(lab.elements, m4) == nullptr); // dry wood passes nothing on
    AGI_EXPECT(lab.elements.electricHits().size() == 3u && lab.elements.stats().pulses == 1u);
    if (h0 != nullptr && h1 != nullptr && h2 != nullptr) {
        report(std::format("100 into a row of metal blocks: {:.0f} -> {:.0f} -> {:.0f}; the dry crate after them: nothing", h0->level, h1->level,
                           h2->level));
        AGI_EXPECT(h0->level == 100.0f && h0->hop == 0u && near(h1->level, 70.0f, 0.01f) && h1->hop == 1u && near(h2->level, 49.0f, 0.01f));
        AGI_EXPECT(h0->pulse == h1->pulse && h1->pulse == h2->pulse && h0->by.owner == 5u && h2->by.origin == 6u);
    }
    lab.tick();
    AGI_EXPECT(lab.elements.electricHits().empty()); // the results are those of one update

    // The same crate, wet: now it conducts, as well as its water does, and the block behind it is reached.
    lab.elements.addWater(lab.world.getBody(w3)->position + Vec3{0.0f, 0.3f, 0.0f}, 0.15f, 3.0f, 0.8f);
    AGI_EXPECT(near(lab.elements.conductivityOf(*lab.elements.get(lab.elements.objectOf(w3))), 0.8f, 0.01f));
    AGI_EXPECT(lab.elements.conductivityOf(*lab.elements.get(lab.elements.objectOf(w3))) >
               lab.elements.props(Substance::Wood).electricalConductivity);
    lab.elements.discharge(strike);
    lab.tick();
    const ElectricHit* wet  = hitOn(lab.elements, w3);
    const ElectricHit* past = hitOn(lab.elements, m4);
    AGI_EXPECT(wet != nullptr && past != nullptr);
    if (wet != nullptr && past != nullptr) {
        report(std::format("with the crate soaked: it takes {:.1f}, the block behind it {:.1f}", wet->level, past->level));
        // 49 * 0.7 * 0.8 into the crate, and again into the block (by the crate, or by the puddle now under them: the same).
        AGI_EXPECT(near(wet->level, 27.44f, 0.05f) && near(past->level, 15.37f, 0.05f) && wet->hop == 3u && past->hop == 4u);
    }
    AGI_EXPECT(h0 == nullptr || lab.elements.electricHits()[0].pulse != 0u);

    // A ring: two ways to the same block. It is reached once, by the stronger way.
    Lab ring;
    const BodyHandle a = ring.box({0.0f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal());
    const BodyHandle b = ring.box({0.42f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal());
    const BodyHandle c = ring.box({0.0f, 0.2f, 0.42f}, 0.2f, PhysicsMaterial::metal());
    const BodyHandle d = ring.box({0.42f, 0.2f, 0.42f}, 0.2f, PhysicsMaterial::metal());
    ring.run(1.0f);
    strike.point = ring.world.getBody(a)->position;
    strike.body  = a;
    ring.elements.discharge(strike);
    ring.tick();
    u32 onD = 0;
    for (const ElectricHit& hit : ring.elements.electricHits()) {
        onD += hit.body == d ? 1u : 0u;
    }
    AGI_EXPECT(ring.elements.electricHits().size() == 4u && onD == 1u);
    AGI_EXPECT(hitOn(ring.elements, b) != nullptr && hitOn(ring.elements, c) != nullptr && near(hitOn(ring.elements, b)->level, 70.0f, 0.01f));
    // The corner block touches both b and c only by an edge: its level is that of two hops, or of one if it touches a.
    AGI_EXPECT(hitOn(ring.elements, d) != nullptr && hitOn(ring.elements, d)->level <= 70.0f + 0.01f);

    // A thing made of two bodies is one thing: reached once.
    Lab pair;
    const BodyHandle first  = pair.box({0.0f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal());
    const BodyHandle left   = pair.box({0.42f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::flesh(), BodyType::Static);
    const BodyHandle right  = pair.box({0.42f, 0.62f, 0.0f}, 0.2f, PhysicsMaterial::flesh(), BodyType::Static);
    const BodyHandle bridge = pair.box({0.0f, 0.62f, 0.0f}, 0.2f, PhysicsMaterial::metal(), BodyType::Static);
    BindDesc bindDesc{};
    bindDesc.reportExposure   = true;
    const ObjectHandle victim = pair.elements.bind(left, bindDesc);
    AGI_EXPECT(pair.elements.addBody(victim, right) && pair.elements.objectOf(right) == victim);
    pair.run(1.0f);
    strike.point = pair.world.getBody(first)->position;
    strike.body  = first;
    pair.elements.discharge(strike);
    pair.tick();
    u32 onVictim = 0;
    for (const ElectricHit& hit : pair.elements.electricHits()) {
        onVictim += hit.object == victim ? 1u : 0u;
    }
    report(std::format("a two-body target touched by two charged blocks: {} hit(s) on it, {} things reached", onVictim,
                       pair.elements.electricHits().size()));
    AGI_EXPECT(onVictim == 1u && hitOn(pair.elements, bridge) != nullptr);
}

void testWaterCarriesCharge() {
    // Two puddles, a block of metal standing in each; one of mineral water, one nearly pure.
    Lab lab;
    const PatchHandle mineral = lab.elements.addPatch({0.0f, 0.0f, 0.0f}, 1.5f, 2.0f * math::kPi * 2.25f, 0.8f, 15.0f);
    const PatchHandle pure    = lab.elements.addPatch({8.0f, 0.0f, 0.0f}, 1.5f, 2.0f * math::kPi * 2.25f, 0.04f, 15.0f);
    const BodyHandle inMineral = lab.box({0.9f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal());
    const BodyHandle inPure    = lab.box({8.9f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal());
    const BodyHandle outside   = lab.box({3.0f, 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal()); // on dry stone
    lab.run(1.0f);

    DischargeDesc strike{};
    strike.charge = 100.0f;
    strike.point  = {-0.6f, 0.0f, 0.0f}; // the water itself, a metre and a half from the block
    lab.elements.discharge(strike);
    strike.point = {7.4f, 0.0f, 0.0f};
    lab.elements.discharge(strike);
    strike.point = {4.0f, 0.0f, 0.0f}; // dry stone: nothing to carry it
    lab.elements.discharge(strike);
    lab.tick();
    const ElectricHit* a = hitOn(lab.elements, inMineral);
    const ElectricHit* b = hitOn(lab.elements, inPure);
    report(std::format("a pulse into a puddle 1.5 m from a metal block: mineral water delivers {:.1f}, nearly pure water {}", a != nullptr ? a->level : 0.0f,
                       b != nullptr ? std::format("{:.1f}", b->level) : std::string("nothing")));
    AGI_EXPECT(a != nullptr && near(a->level, 56.0f, 0.5f) && a->hop == 1u); // 100 * 0.7 * 0.8
    AGI_EXPECT(b == nullptr);                                               // 100 * 0.7 * 0.04 is below what a branch needs
    AGI_EXPECT(hitOn(lab.elements, outside) == nullptr && lab.elements.stats().pulses == 2u);
    u32 puddles = 0;
    for (const ElectricHit& hit : lab.elements.electricHits()) {
        puddles += !hit.patch.isNull() ? 1u : 0u;
    }
    AGI_EXPECT(puddles == 2u);

    // Frozen, the same mineral water carries next to nothing.
    lab.frost({0.0f, 0.2f, 0.0f}, 8.0f);
    lab.run(8.0f);
    AGI_EXPECT(lab.elements.get(mineral)->frozen());
    strike.point = {-0.6f, 0.05f, 0.0f};
    strike.body  = lab.elements.get(mineral)->slab; // it lands on the ice
    lab.elements.discharge(strike);
    lab.tick();
    AGI_EXPECT(hitOn(lab.elements, inMineral) == nullptr);
    (void)pure;
}

void testPulseIsBounded() {
    Lab lab;
    // Forty metal blocks in a line: far more than a pulse may reach.
    std::vector<BodyHandle> line;
    for (int i = 0; i < 40; ++i) {
        line.push_back(lab.box({0.42f * static_cast<f32>(i), 0.2f, 0.0f}, 0.2f, PhysicsMaterial::metal()));
    }
    lab.run(1.0f);
    DischargeDesc strike{};
    strike.point  = lab.world.getBody(line[0])->position;
    strike.body   = line[0];
    strike.charge = 1.0e6f; // strong enough never to fade
    lab.elements.discharge(strike);
    lab.tick();
    u32 farthest = 0;
    for (const ElectricHit& hit : lab.elements.electricHits()) {
        farthest = std::max(farthest, hit.hop);
    }
    report(std::format("a huge pulse into forty blocks in a line: {} reached, farthest {} steps away, {} queries", lab.elements.electricHits().size(),
                       farthest, lab.elements.stats().spatialQueries));
    AGI_EXPECT(farthest == lab.elements.config().pulseMaxHops && lab.elements.electricHits().size() == lab.elements.config().pulseMaxHops + 1u);

    // A sheet of blocks: the number of things reached is bounded too.
    Lab sheet;
    for (int i = 0; i < 8; ++i) {
        for (int k = 0; k < 8; ++k) {
            sheet.box({0.42f * static_cast<f32>(i), 0.2f, 0.42f * static_cast<f32>(k)}, 0.2f, PhysicsMaterial::metal(), BodyType::Static);
        }
    }
    strike.point = {0.42f * 4.0f, 0.2f, 0.42f * 4.0f};
    strike.body  = sheet.world.raycast({0.42f * 4.0f, 2.0f, 0.42f * 4.0f}, {0.0f, -1.0f, 0.0f}, 5.0f).body;
    sheet.elements.discharge(strike);
    sheet.tick();
    AGI_EXPECT(sheet.elements.electricHits().size() == sheet.elements.config().pulseMaxNodes);
    // More pulses than one update takes are refused at the call, not lost in silence.
    u32 accepted = 0;
    for (usize i = 0; i < ElementWorld::kMaxPulses + 5u; ++i) {
        accepted += sheet.elements.discharge(strike) ? 1u : 0u;
    }
    AGI_EXPECT(accepted == ElementWorld::kMaxPulses && sheet.elements.stats().pulsesRefused == 5u);
    sheet.tick();
    AGI_EXPECT(sheet.elements.stats().pulses == ElementWorld::kMaxPulses);
    AGI_EXPECT(sheet.elements.electricHits().size() == ElementWorld::kMaxPulses * sheet.elements.config().pulseMaxNodes);
}

// ---------------------------------------------------------------------------
// Wind is a force (experiment D)
// ---------------------------------------------------------------------------
void testWind() {
    Lab lab;
    // Side by side across the wind: a small crate, a crate, an iron block.
    const BodyHandle small = lab.box({2.0f, 0.15f, -1.0f}, 0.15f, PhysicsMaterial::wood());
    const BodyHandle crate = lab.box({2.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    const BodyHandle iron  = lab.box({2.0f, 0.2f, 1.0f}, 0.2f, PhysicsMaterial::metal());
    lab.run(2.0f);
    const f32 x0[3] = {lab.world.getBody(small)->position.x, lab.world.getBody(crate)->position.x, lab.world.getBody(iron)->position.x};
    const f32 masses[3] = {lab.world.getBody(small)->mass, lab.world.getBody(crate)->mass, lab.world.getBody(iron)->mass};
    WindDesc gust{};
    gust.origin    = {0.0f, 0.3f, 0.0f};
    gust.direction = {1.0f, 0.0f, 0.0f};
    gust.radius    = 1.8f;
    const WindHandle wind = lab.elements.addWind(gust);
    AGI_EXPECT(!wind.isNull() && lab.elements.windAt({1.0f, 0.3f, 0.0f}).x > 50.0f && lab.elements.windAt({1.0f, 0.3f, 6.0f}).length() == 0.0f);
    f32 peak[3]{};
    for (int i = 0; i < 360; ++i) {
        lab.tick();
        peak[0] = std::max(peak[0], lab.world.getBody(small)->linearVelocity.x);
        peak[1] = std::max(peak[1], lab.world.getBody(crate)->linearVelocity.x);
        peak[2] = std::max(peak[2], lab.world.getBody(iron)->linearVelocity.x);
    }
    const f32 moved[3] = {lab.world.getBody(small)->position.x - x0[0], lab.world.getBody(crate)->position.x - x0[1],
                          lab.world.getBody(iron)->position.x - x0[2]};
    report(std::format("one gust: {:.0f} kg crate {:.2f} m (peak {:.1f} m/s), {:.0f} kg crate {:.2f} m (peak {:.1f} m/s), {:.0f} kg of iron {:.2f} m",
                       masses[0], moved[0], peak[0], masses[1], moved[1], peak[1], masses[2], moved[2]));
    AGI_EXPECT(lab.elements.winds().empty());                      // it ran its time
    AGI_EXPECT(moved[0] > moved[1] && moved[1] > 0.15f && moved[2] < 0.05f);
    AGI_EXPECT(peak[0] < 40.0f && std::isfinite(moved[0]));        // within what the simulation can carry
    // No more wind: no more force. What is moving stops by friction, and what stopped stays.
    const f32 after = lab.world.getBody(crate)->position.x;
    lab.run(2.0f);
    AGI_EXPECT(near(lab.world.getBody(crate)->position.x, after, 0.02f));

    // The acceleration is bounded whatever the body.
    Lab light;
    PhysicsMaterial feather = PhysicsMaterial::wood();
    feather.density         = 4.0f;
    const BodyHandle sheet  = light.world.createBody(BodyType::Dynamic, Collider::makeBox({0.02f, 0.5f, 0.5f}), feather, {2.0f, 3.0f, 0.0f});
    light.world.getBodyMut(sheet)->gravityScale = 0.0f;
    gust.origin = {0.0f, 3.0f, 0.0f};
    gust.duration = 0.0f;
    light.elements.addWind(gust);
    light.tick();
    const f32 acceleration = light.world.getBody(sheet)->linearVelocity.x / kDt;
    report(std::format("a {:.2f} kg sheet across the gust: {:.1f} m/s^2 in the first tick (limit {:.0f})", light.world.getBody(sheet)->mass,
                       acceleration, light.elements.config().maxWindAcceleration));
    AGI_EXPECT(acceleration > 0.5f * light.elements.config().maxWindAcceleration && acceleration <= light.elements.config().maxWindAcceleration * 1.01f);

    // On a character: a force for whoever owns the character to apply, bounded, and not on whoever raised the wind.
    Lab people;
    ActorDesc person{};
    person.actor            = 11u;
    const ObjectHandle self = people.elements.createActor(person);
    person.actor            = 12u;
    const ObjectHandle other = people.elements.createActor(person);
    people.elements.setActorCapsule(self, Capsule::upright({2.0f, 0.9f, 0.0f}, 0.55f, 0.35f));
    people.elements.setActorCapsule(other, Capsule::upright({3.0f, 0.9f, 0.3f}, 0.55f, 0.35f));
    gust.origin   = {0.0f, 0.9f, 0.0f};
    gust.by.owner = 11u;
    people.elements.addWind(gust);
    people.tick();
    const Vec3 onOther = people.elements.actorWindForce(other);
    AGI_EXPECT(people.elements.actorWindForce(self).length() == 0.0f);
    AGI_EXPECT(onOther.x > 100.0f && onOther.x <= people.elements.config().maxActorWindAcceleration * 80.0f * 1.001f);
}

void testWindAndFire() {
    Lab lab;
    const BodyHandle young = lab.box({3.0f, 0.25f, -3.0f}, 0.25f, PhysicsMaterial::wood(), BodyType::Static);
    const BodyHandle old   = lab.box({3.0f, 0.25f, 3.0f}, 0.25f, PhysicsMaterial::wood(), BodyType::Static);
    const BodyHandle calm  = lab.box({-6.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood(), BodyType::Static);
    lab.fire({3.0f, 0.6f, 3.0f}, 3.0f);
    lab.fire({-6.0f, 0.6f, 0.0f}, 3.0f);
    lab.run(12.0f);
    AGI_EXPECT(lab.view(old).burning && lab.view(old).flame > 0.95f && lab.view(calm).burning);
    const HeatSourceHandle lighter = lab.fire({3.0f, 0.6f, -3.0f}, 0.0f);
    int guard = 0;
    while (!lab.view(young).burning && guard++ < 600) {
        lab.tick();
    }
    AGI_EXPECT(lab.view(young).burning && lab.view(young).flame < 0.5f);
    AGI_EXPECT(lab.elements.removeHeatSource(lighter) && !lab.elements.removeHeatSource(lighter));

    // A steady breeze of 12 m/s across the two on the right.
    WindDesc breeze{};
    breeze.origin    = {0.0f, 0.3f, 0.0f};
    breeze.direction = {1.0f, 0.0f, 0.0f};
    breeze.radius    = 5.0f;
    breeze.length    = 8.0f;
    breeze.speed     = 16.0f;
    breeze.duration  = 4.0f;
    lab.elements.addWind(breeze);
    const f32 fuelOld  = lab.view(old).fuel;
    const f32 fuelCalm = lab.view(calm).fuel;
    lab.run(4.0f);
    const f32 burntOld  = fuelOld - lab.view(old).fuel;
    const f32 burntCalm = fuelCalm - lab.view(calm).fuel;
    report(std::format("4 s of a 16 m/s breeze: the young flame is {}, the established fire is {} at {:.0f} C and burnt {:.2f}x as fast as in still air",
                       lab.view(young).burning ? "still alight" : "out", lab.view(old).burning ? "alight" : "out", lab.view(old).temperature,
                       burntCalm > 0.0f ? burntOld / burntCalm : 0.0f));
    AGI_EXPECT(!lab.view(young).burning && lab.view(young).fuel > 0.9f && !lab.view(young).charred); // blown out, not burnt
    AGI_EXPECT(lab.view(old).burning && burntOld > 1.2f * burntCalm);    // fed
    AGI_EXPECT(lab.view(calm).burning);

    // A gale that lasts puts out even an established fire.
    breeze.speed    = 70.0f;
    breeze.duration = 8.0f;
    lab.elements.addWind(breeze);
    lab.run(8.0f);
    AGI_EXPECT(!lab.view(old).burning && lab.view(calm).burning);
}

// ---------------------------------------------------------------------------
// Exposure: what a living body near heat or cold goes through
// ---------------------------------------------------------------------------
void testExposure() {
    Lab lab;
    ActorDesc person{};
    person.actor              = 21u;
    const ObjectHandle walker = lab.elements.createActor(person);
    lab.elements.setActorCapsule(walker, Capsule::upright({0.0f, 0.9f, 0.0f}, 0.55f, 0.35f));
    lab.run(1.0f);
    const f32 rest = lab.elements.get(walker)->temperature;
    AGI_EXPECT(rest > 33.0f && rest < 37.0f && lab.elements.exposures().empty() && lab.elements.stats().activeObjects == 0u);

    // Four seconds inside a blaze.
    lab.fire({0.0f, 0.9f, 0.0f}, 4.0f, 30u);
    f32 dose = 0.0f, hottest = 0.0f, seconds = 0.0f;
    u32 entries = 0, lastPulse = 0;
    bool ordered = true, attributed = true;
    for (int i = 0; i < 120 * 30; ++i) {
        lab.tick();
        for (const ThermalExposure& e : lab.elements.exposures()) {
            if (e.object == walker && e.kind == ExposureKind::Heat) {
                dose      += e.dose;
                seconds   += e.seconds;
                hottest    = std::max(hottest, e.temperature);
                ordered    = ordered && e.pulse > lastPulse;
                lastPulse  = e.pulse;
                attributed = attributed && e.by.owner == 30u;
                ++entries;
            }
        }
    }
    report(std::format("a person 4 s inside a blaze: skin up to {:.0f} C, {:.0f} K*s past {:.0f} C in {} entries over {:.2f} s; back at {:.1f} C",
                       hottest, dose, lab.elements.config().burnThreshold, entries, seconds, lab.elements.get(walker)->temperature));
    AGI_EXPECT(hottest > 90.0f && hottest < 400.0f && dose > 150.0f && entries >= 12u && ordered && attributed);
    AGI_EXPECT(near(lab.elements.get(walker)->temperature, rest, 2.0f) && lab.elements.stats().activeObjects == 0u);

    // Four seconds inside magical cold: the other threshold, the other attribution.
    lab.frost({0.0f, 0.9f, 0.0f}, 4.0f, 31u);
    f32 cold = 0.0f, coldest = 100.0f;
    for (int i = 0; i < 120 * 30; ++i) {
        lab.tick();
        for (const ThermalExposure& e : lab.elements.exposures()) {
            if (e.kind == ExposureKind::Cold) {
                cold   += e.dose;
                coldest = std::min(coldest, e.temperature);
                AGI_EXPECT(e.by.owner == 31u && e.object == walker);
            }
        }
    }
    report(std::format("the same person 4 s inside magical cold: skin down to {:.1f} C, {:.1f} K*s below {:.0f} C", coldest, cold,
                       lab.elements.config().chillThreshold));
    AGI_EXPECT(coldest < lab.elements.config().chillThreshold && cold > 20.0f && cold < dose);
    AGI_EXPECT(near(lab.elements.get(walker)->temperature, rest, 2.0f) && lab.elements.stats().activeObjects == 0u);

    // Standing by an ordinary fire hurts slowly, and names who lit it.
    const BodyHandle crate = lab.box({0.9f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood(), BodyType::Static);
    lab.fire({1.4f, 0.4f, 0.0f}, 3.0f, 32u);
    lab.run(12.0f);
    AGI_EXPECT(lab.view(crate).burning);
    f32 slow = 0.0f;
    bool named = true;
    for (int i = 0; i < 120 * 5; ++i) {
        lab.tick();
        for (const ThermalExposure& e : lab.elements.exposures()) {
            slow += e.kind == ExposureKind::Heat ? e.dose : 0.0f;
            named = named && e.by.owner == 32u;
        }
    }
    report(std::format("5 s standing 20 cm from a burning crate: {:.0f} K*s (skin {:.0f} C)", slow, lab.elements.get(walker)->temperature));
    AGI_EXPECT(slow > 10.0f && slow < dose && named);
}

// ---------------------------------------------------------------------------
// Bodies come and go; bad numbers are refused; bounded structures say when they are full
// ---------------------------------------------------------------------------
void testRobustness() {
    Lab lab;
    const BodyHandle crate = lab.box({0.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    lab.run(0.5f);
    ElementWorld& e = lab.elements;

    // Nothing non-finite gets in.
    HeatSourceDesc bad{};
    bad.position = {kNaN, 0.0f, 0.0f};
    AGI_EXPECT(e.addHeatSource(bad).isNull());
    bad = {};
    bad.temperature = kInf;
    AGI_EXPECT(e.addHeatSource(bad).isNull());
    bad = {};
    bad.radius = -1.0f;
    AGI_EXPECT(e.addHeatSource(bad).isNull());
    WindDesc badWind{};
    badWind.direction = {0.0f, 0.0f, 0.0f};
    AGI_EXPECT(e.addWind(badWind).isNull());
    badWind = {};
    badWind.speed = kNaN;
    AGI_EXPECT(e.addWind(badWind).isNull());
    DischargeDesc badPulse{};
    badPulse.charge = kNaN;
    AGI_EXPECT(!e.discharge(badPulse));
    badPulse.charge = -5.0f;
    AGI_EXPECT(!e.discharge(badPulse));
    AGI_EXPECT(e.addWater({0.0f, kNaN, 0.0f}, 1.0f, 1.0f, 0.5f) == 0.0f && e.addWater({0.0f, 1.0f, 0.0f}, 1.0f, kInf, 0.5f) == 0.0f);
    AGI_EXPECT(e.addPatch({0.0f, 0.0f, 0.0f}, kNaN, 1.0f, 0.5f, 15.0f).isNull());
    AGI_EXPECT(!e.exposeTo(crate, {}, kNaN, 1200.0f, 0.5f, {}) && !e.exposeTo({}, {}, 900.0f, 1200.0f, 0.5f, {}));
    AGI_EXPECT(!e.setActorCapsule({}, Capsule{}) && e.get(ObjectHandle{}) == nullptr && !e.unbind({}));
    e.update(kNaN);
    e.update(-1.0f);
    e.update(0.0f);
    lab.run(0.2f);
    AGI_EXPECT(e.objects().empty() && e.patches().empty() && e.heatSources().empty() && e.winds().empty());
    AGI_EXPECT(e.stats().pulsesRefused == 2u);

    // The stores are bounded and say so.
    u32 sources = 0;
    for (usize i = 0; i < ElementWorld::kMaxHeatSources + 8u; ++i) {
        HeatSourceDesc far{};
        far.position = {200.0f, 50.0f, 0.0f};
        sources     += e.addHeatSource(far).isNull() ? 0u : 1u;
    }
    AGI_EXPECT(sources == ElementWorld::kMaxHeatSources);
    u32 winds = 0;
    for (usize i = 0; i < ElementWorld::kMaxWinds + 4u; ++i) {
        WindDesc far{};
        far.origin = {200.0f, 50.0f, 0.0f};
        winds     += e.addWind(far).isNull() ? 0u : 1u;
    }
    AGI_EXPECT(winds == ElementWorld::kMaxWinds);
    lab.run(0.5f);
    e.reset();
    AGI_EXPECT(e.heatSources().empty() && e.winds().empty());

    // More puddles than there is room for: the water is counted as lost, nothing breaks.
    for (int i = 0; i < 80; ++i) {
        e.addWater({-28.0f + 0.7f * static_cast<f32>(i % 80), 0.3f, (i & 1) != 0 ? 20.0f : -20.0f}, 0.2f, 0.5f, 0.5f);
    }
    AGI_EXPECT(e.patches().size() <= ElementWorld::kMaxPatches);
    report(std::format("80 splashes: {} puddles, {} refused, {:.1f} kg lost", e.patches().size(), e.stats().patchesRefused, e.stats().waterLost));
    e.reset();
    AGI_EXPECT(e.patches().empty());

    // A burning body removed from the world: its state goes with it.
    lab.fire({0.0f, 0.6f, 0.0f}, 4.0f);
    lab.run(5.0f);
    AGI_EXPECT(lab.view(crate).burning && e.stats().burning == 1u);
    lab.world.removeBody(crate);
    lab.run(0.1f);
    AGI_EXPECT(e.stats().burning == 0u && e.objects().empty() && e.objectOf(crate).isNull() && !lab.view(crate).known);

    // A slot reused by a new body does not inherit the old one's state.
    const BodyHandle again = lab.box({0.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::stone());
    AGI_EXPECT(again.index != crate.index || again.generation != crate.generation);
    AGI_EXPECT(!lab.view(again).tracked && lab.view(again).substance == Substance::Stone);

    // The whole world cleared under it: clear() forgets everything without touching dead bodies.
    lab.fire({0.0f, 0.6f, 0.0f});
    const PatchHandle ice = e.addPatch({3.0f, 0.0f, 3.0f}, 1.0f, 20.0f, 0.5f, -10.0f, true);
    lab.run(0.5f);
    AGI_EXPECT(e.get(ice) != nullptr && e.get(ice)->frozen());
    lab.world.clear();
    e.clear();
    AGI_EXPECT(e.objects().empty() && e.patches().empty() && e.heatSources().empty() && e.stats().objects == 0u);
    lab.floor = lab.world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
    lab.run(0.5f);
    AGI_EXPECT(lab.world.bodyCount() == 1u);

    // Fixtures come back on reset(), as they were described.
    const PatchHandle pond = e.addPatch({0.0f, 0.0f, 0.0f}, 1.2f, 30.0f, 0.7f, -8.0f, true);
    lab.run(0.2f);
    AGI_EXPECT(e.get(pond)->frozen() && lab.world.bodyCount() == 2u);
    lab.fire({0.0f, 0.3f, 0.0f}, 0.0f);
    lab.run(30.0f);
    e.reset();
    AGI_EXPECT(e.patches().size() == 1u && lab.world.bodyCount() == 1u); // the old slab went with the old ice
    lab.run(0.2f);
    AGI_EXPECT(e.patches()[0].frozen() && near(e.patches()[0].ice, 30.0f, 0.5f) && lab.world.bodyCount() == 2u);

    // Extreme but finite numbers stay finite.
    const BodyHandle tiny = lab.world.createBody(BodyType::Dynamic, Collider::makeBox({0.01f, 0.01f, 0.01f}), PhysicsMaterial::wood(), {5.0f, 0.02f, 5.0f});
    HeatSourceDesc sun{};
    sun.position    = {5.0f, 0.1f, 5.0f};
    sun.temperature = 1.0e9f;
    sun.conductance = 1.0e12f;
    e.addHeatSource(sun);
    e.exposeTo(tiny, {}, -1.0e9f, 1.0e12f, 1.0e6f, {});
    lab.run(1.0f);
    const ObjectView v = lab.view(tiny);
    AGI_EXPECT(std::isfinite(v.temperature) && v.temperature <= 3000.0f && v.temperature >= -273.0f && std::isfinite(v.fuel));
}

// ---------------------------------------------------------------------------
// The record pool is bounded; what does not fit is counted
// ---------------------------------------------------------------------------
void testRecordPool() {
    Lab lab;
    // More small bodies under one source than the pool holds.
    const int side = 24; // 576
    for (int i = 0; i < side; ++i) {
        for (int k = 0; k < side; ++k) {
            lab.world.createBody(BodyType::Static, Collider::makeBox({0.04f, 0.04f, 0.04f}), PhysicsMaterial::stone(),
                                 {-1.2f + 0.1f * static_cast<f32>(i), 0.04f, -1.2f + 0.1f * static_cast<f32>(k)});
        }
    }
    HeatSourceDesc wide{};
    wide.position = {0.0f, 0.3f, 0.0f};
    wide.radius   = 3.0f;
    lab.elements.addHeatSource(wide);
    lab.tick();
    report(std::format("576 bodies under one source: {} records, {} refused, {} bytes held", lab.elements.stats().objects,
                       lab.elements.stats().recordsRefused, lab.elements.memoryBytes()));
    AGI_EXPECT(lab.elements.stats().objects == ElementWorld::kMaxObjects && lab.elements.stats().recordsRefused >= 64u);
    lab.elements.reset();
    AGI_EXPECT(lab.elements.objects().empty());
}

// ---------------------------------------------------------------------------
// Elemental manifestations: magic while they live, and no longer
// ---------------------------------------------------------------------------
void testElementalManifestations() {
    Lab lab;
    ArcanaWorld arcana(lab.world);
    const auto tick = [&](int ticks = 1) {
        for (int i = 0; i < ticks; ++i) {
            arcana.update(kDt);
            lab.tick();
        }
    };
    // Without matter to act on, nothing elemental is cast; everything else is as it was.
    ElementBoltDesc bolt{};
    bolt.origin    = {0.0f, 0.3f, -6.0f}; // at the height of the crate it will be sent at
    bolt.direction = {0.0f, 0.0f, 1.0f};
    WindGustDesc gust{};
    gust.origin    = {0.0f, 1.0f, -6.0f};
    AGI_EXPECT(arcana.castElementBolt(1u, bolt).isNull() && arcana.castElementZone(1u, {}).isNull() && arcana.castWindGust(1u, gust).isNull());
    AGI_EXPECT(!arcana.castEnergySlash(1u, {}).isNull());
    arcana.clear();
    arcana.setElements(&lab.elements);

    // Refused: non-finite numbers, no direction, an element that is not one, a zone of lightning.
    ElementBoltDesc bad = bolt;
    bad.direction       = {0.0f, 0.0f, 0.0f};
    AGI_EXPECT(arcana.castElementBolt(1u, bad).isNull());
    bad           = bolt;
    bad.intensity = kNaN;
    AGI_EXPECT(arcana.castElementBolt(1u, bad).isNull());
    bad         = bolt;
    bad.element = static_cast<Element>(9);
    AGI_EXPECT(arcana.castElementBolt(1u, bad).isNull());
    ElementZoneDesc badZone{};
    badZone.element = Element::Lightning;
    AGI_EXPECT(arcana.castElementZone(1u, badZone).isNull());
    badZone         = {};
    badZone.center  = {kInf, 0.0f, 0.0f};
    AGI_EXPECT(arcana.castElementZone(1u, badZone).isNull() && arcana.count() == 0u && lab.elements.heatSources().empty());

    // Default eligibility: energy is everybody's business, conjured water is not the absorber's.
    AGI_EXPECT(defaultBoltEligibility(Element::Fire) == kEligibleAll && defaultBoltEligibility(Element::Lightning) == kEligibleAll);
    AGI_EXPECT((defaultBoltEligibility(Element::Water) & kAbsorbable) == 0u && (defaultBoltEligibility(Element::Water) & kNullifiable) != 0u);

    // A bolt of fire flies, strikes a crate, and leaves a zone: the bolt is over, the zone holds a source.
    const BodyHandle crate = lab.box({0.0f, 0.25f, 0.0f}, 0.25f, PhysicsMaterial::wood());
    lab.run(0.5f);
    const ManifestationHandle flying = arcana.castElementBolt(7u, bolt);
    AGI_EXPECT(!flying.isNull() && arcana.get(flying)->eligibility == kEligibleAll && lab.elements.heatSources().empty());
    int flight = 0;
    while (arcana.isActive(flying) && flight++ < 240) {
        tick();
    }
    AGI_EXPECT(!arcana.isActive(flying) && arcana.elementContacts().size() == 1u);
    if (arcana.elementContacts().empty()) {
        return;
    }
    const ElementContact landed = arcana.elementContacts()[0];
    AGI_EXPECT(landed.element == Element::Fire && landed.body == crate && landed.kind == SlashContactKind::Body && landed.source == 7u);
    AGI_EXPECT(arcana.stats().active[static_cast<usize>(ManifestationKind::ElementZone)] == 1u && lab.elements.heatSources().size() == 1u);
    const Manifestation zone = *arcana.get(arcana.find(7u, ManifestationKind::ElementZone));
    AGI_EXPECT(zone.source == 7u && zone.owner == 7u && (zone.eligibility & kReflectable) == 0u && near(zone.duration, arcana.config().zoneDuration, 1.0e-5f));
    AGI_EXPECT(lab.elements.heatSources()[0].desc.by.owner == 7u && near(lab.elements.heatSources()[0].desc.temperature, 900.0f, 0.5f));
    report(std::format("a bolt of fire: {:.2f} s of flight, the crate at {:.0f} C from the strike alone, a zone of {:.1f} m for {:.0f} s",
                       static_cast<f32>(flight) * kDt, lab.temperature(crate), zone.radius, zone.duration));
    AGI_EXPECT(lab.temperature(crate) > 40.0f); // the strike itself gave it heat
    tick(1);
    AGI_EXPECT(arcana.elementContacts().empty()); // results are those of one update
    // The zone runs its time and takes its source with it. The crate caught meanwhile, and burns on.
    tick(static_cast<int>(4.2f / kDt));
    AGI_EXPECT(arcana.count() == 0u && lab.elements.heatSources().empty() && lab.view(crate).burning);

    // Intensity scales how far from the world's temperature a blaze is; a cold likewise.
    ElementZoneDesc strong{};
    strong.center    = {20.0f, 1.0f, 0.0f};
    strong.intensity = 1.5f;
    arcana.castElementZone(3u, strong);
    strong.element = Element::Frost;
    strong.center  = {24.0f, 1.0f, 0.0f};
    arcana.castElementZone(3u, strong);
    AGI_EXPECT(near(lab.elements.heatSources()[0].desc.temperature, 15.0f + 885.0f * 1.5f, 0.5f));
    AGI_EXPECT(near(lab.elements.heatSources()[1].desc.temperature, 15.0f - 165.0f * 1.5f, 0.5f));
    // Limits per caster: the oldest gives way, and its source goes with it.
    for (int i = 0; i < 6; ++i) {
        ElementZoneDesc more{};
        more.center = {30.0f + 4.0f * static_cast<f32>(i), 1.0f, 0.0f};
        AGI_EXPECT(!arcana.castElementZone(3u, more).isNull());
    }
    AGI_EXPECT(arcana.stats().active[static_cast<usize>(ManifestationKind::ElementZone)] == arcana.config().maxZonesPerCaster);
    AGI_EXPECT(lab.elements.heatSources().size() == arcana.config().maxZonesPerCaster);
    for (int i = 0; i < 12; ++i) {
        ElementBoltDesc up = bolt;
        up.origin          = {60.0f, 5.0f, 0.0f};
        up.direction       = {0.0f, 1.0f, 0.0f};
        arcana.castElementBolt(3u, up);
    }
    AGI_EXPECT(arcana.stats().active[static_cast<usize>(ManifestationKind::ElementBolt)] == arcana.config().maxBoltsPerCaster);
    for (int i = 0; i < 5; ++i) {
        WindGustDesc more = gust;
        more.origin       = {80.0f, 5.0f, 0.0f};
        arcana.castWindGust(3u, more);
    }
    AGI_EXPECT(arcana.stats().active[static_cast<usize>(ManifestationKind::WindGust)] == arcana.config().maxGustsPerCaster);
    AGI_EXPECT(lab.elements.winds().size() == arcana.config().maxGustsPerCaster);
    // clear(): every manifestation and everything they kept in the ElementWorld.
    arcana.clear();
    AGI_EXPECT(arcana.count() == 0u && lab.elements.heatSources().empty() && lab.elements.winds().empty());
    AGI_EXPECT(lab.view(crate).burning); // and not the fire that is already the crate's own

    // A bolt that reaches nothing: fire is simply gone; water falls where its flight ended.
    lab.elements.reset();
    ElementBoltDesc away = bolt;
    away.origin          = {-20.0f, 1.2f, -20.0f};
    away.direction       = {-1.0f, 0.0f, 0.0f};
    arcana.castElementBolt(4u, away);
    away.element = Element::Water;
    away.origin  = {14.0f, 1.2f, 20.0f}; // its 30 m end over the floor
    arcana.castElementBolt(4u, away);
    tick(static_cast<int>(1.6f / kDt));
    AGI_EXPECT(arcana.count() == 0u && lab.elements.heatSources().empty() && arcana.stats().active[static_cast<usize>(ManifestationKind::ElementZone)] == 0u);
    AGI_EXPECT(lab.elements.patches().size() == 1u);
    if (!lab.elements.patches().empty()) {
        const SurfacePatch& fallen = lab.elements.patches()[0];
        report(std::format("an orb of water that reached nothing: {:.1f} kg on the ground where its range ended ({:.1f} m away)", fallen.water,
                           14.0f - fallen.center.x));
        AGI_EXPECT(near(14.0f - fallen.center.x, arcana.config().boltRange, 0.5f) && fallen.water > 6.0f);
    }

    // Reflection: the same manifestation under another, weaker each time, and not for ever.
    lab.elements.reset();
    ElementBoltDesc slow = bolt;
    slow.element         = Element::Lightning;
    slow.origin          = {0.0f, 6.0f, -8.0f};
    const ManifestationHandle arc = arcana.castElementBolt(5u, slow);
    const u32 serial              = arcana.get(arc)->serial;
    tick(2);
    f32 intensity = 1.0f;
    for (u32 turn = 1; turn <= arcana.config().maxReflections + 1u; ++turn) {
        const Manifestation* m = arcana.get(arc);
        ArtifactSweep sweep{};
        sweep.artifact = ArtifactKind::Reflector;
        sweep.wielder  = 10u + turn;
        sweep.blade    = Capsule{m->position - Vec3{0.3f, 0.0f, 0.0f}, m->position + Vec3{0.3f, 0.0f, 0.0f}, 0.05f};
        sweep.redirect = -m->direction;
        const ArtifactOutcome outcome = arcana.sweepArtifact(sweep);
        m                             = arcana.get(arc);
        if (turn <= arcana.config().maxReflections) {
            intensity *= arcana.config().reflectRetention;
            AGI_EXPECT(outcome.reflected == 1u && m != nullptr && m->serial == serial && m->source == 5u && m->owner == 10u + turn);
            AGI_EXPECT(m != nullptr && near(m->intensity, intensity, 1.0e-5f) && m->reflections == turn);
        } else {
            AGI_EXPECT(outcome.reflected == 0u); // it can no longer be sent back
        }
        tick(1);
    }
    // Its own wielder's blade does not touch it; another's nullifier ends it.
    {
        const Manifestation* m = arcana.get(arc);
        AGI_EXPECT(m != nullptr);
        if (m != nullptr) {
            ArtifactSweep sweep{};
            sweep.artifact = ArtifactKind::Nullifier;
            sweep.wielder  = m->owner;
            sweep.blade    = Capsule{m->position - Vec3{0.3f, 0.0f, 0.0f}, m->position + Vec3{0.3f, 0.0f, 0.0f}, 0.05f};
            AGI_EXPECT(arcana.sweepArtifact(sweep).nullified == 0u && arcana.isActive(arc));
            sweep.wielder = 99u;
            AGI_EXPECT(arcana.sweepArtifact(sweep).nullified == 1u && !arcana.isActive(arc));
        }
    }
    tick(2);
    AGI_EXPECT(lab.elements.electricHits().empty() && lab.elements.stats().pulses == 0u); // nullified: no pulse was ever released

    // A bolt on a character: steel in guard lets it land; the three artifacts act on it.
    CharacterController person(lab.world);
    person.teleport({0.0f, 0.02f, 12.0f});
    ActorDesc flesh{};
    flesh.actor               = 50u;
    const ObjectHandle matter = lab.elements.createActor(flesh);
    CharacterLink link{};
    link.controller      = &person;
    link.caster          = 50u;
    link.matter          = matter;
    link.guard.active    = true;
    link.guard.direction = {0.0f, 0.0f, -1.0f};
    const auto shoot = [&](Element element, ArtifactKind artifact, f32 room) {
        link.guard.artifact   = artifact;
        link.guard.absorbRoom = room;
        ElementBoltDesc at{};
        at.element   = element;
        at.origin    = {0.0f, 1.0f, 4.0f};
        at.direction = {0.0f, 0.0f, 1.0f};
        const ManifestationHandle handle = arcana.castElementBolt(60u, at);
        ArtifactOutcome total{};
        bool landedOnIt = false;
        for (int i = 0; i < 120 && (arcana.isActive(handle) || i == 0); ++i) {
            person.update({}, kDt);
            lab.elements.setActorCapsule(matter, person.capsule());
            arcana.update(kDt, link);
            total.nullified      += arcana.guardOutcome().nullified;
            total.reflected      += arcana.guardOutcome().reflected;
            total.absorbed       += arcana.guardOutcome().absorbed;
            total.refused        += arcana.guardOutcome().refused;
            total.energyAbsorbed += arcana.guardOutcome().energyAbsorbed;
            for (const ElementContact& c : arcana.elementContacts()) {
                landedOnIt = landedOnIt || (c.kind == SlashContactKind::Character && c.character == 50u);
            }
            lab.tick();
            if (arcana.get(handle) != nullptr && arcana.get(handle)->owner == 50u) {
                break; // sent back: enough
            }
        }
        const bool sentBack = arcana.get(handle) != nullptr && arcana.get(handle)->owner == 50u;
        arcana.clear();
        return std::tuple<ArtifactOutcome, bool, bool>{total, landedOnIt, sentBack};
    };
    {
        const auto [steel, landedSteel, backSteel] = shoot(Element::Frost, ArtifactKind::None, 0.0f);
        AGI_EXPECT(landedSteel && !backSteel && steel.nullified + steel.absorbed + steel.reflected == 0u);
        const auto [nulled, landedNull, backNull] = shoot(Element::Frost, ArtifactKind::Nullifier, 0.0f);
        AGI_EXPECT(nulled.nullified == 1u && !landedNull && !backNull);
        const auto [mirrored, landedMirror, backMirror] = shoot(Element::Frost, ArtifactKind::Reflector, 0.0f);
        AGI_EXPECT(mirrored.reflected == 1u && !landedMirror && backMirror);
        const auto [taken, landedTaken, backTaken] = shoot(Element::Lightning, ArtifactKind::Absorber, 100.0f);
        AGI_EXPECT(taken.absorbed == 1u && near(taken.energyAbsorbed, arcana.config().boltEnergy, 1.0e-4f) && !landedTaken && !backTaken);
        const auto [full, landedFull, backFull] = shoot(Element::Lightning, ArtifactKind::Absorber, 5.0f);
        AGI_EXPECT(full.refused >= 1u && full.absorbed == 0u && landedFull && !backFull); // no room: it lands
        const auto [water, landedWater, backWater] = shoot(Element::Water, ArtifactKind::Absorber, 100.0f);
        AGI_EXPECT(water.absorbed == 0u && water.refused == 0u && landedWater && !backWater); // matter: not the absorber's
        AGI_EXPECT(lab.elements.get(matter)->water > 0.5f);
    }
    // The guard only counts facing the bolt.
    link.guard.direction = {0.0f, 0.0f, 1.0f};
    {
        const auto [away2, landedAway, backAway] = shoot(Element::Fire, ArtifactKind::Nullifier, 0.0f);
        AGI_EXPECT(away2.nullified == 0u && landedAway && !backAway);
    }
}

// The presentation list full, and never read: every result and every state is the same.
void testEventsDoNotMatter() {
    const auto play = [](bool readEvents, std::vector<f32>& trace, u32& dropped) {
        Lab lab;
        std::vector<BodyHandle> crates;
        for (int i = 0; i < 6; ++i) {
            crates.push_back(lab.box({0.6f * static_cast<f32>(i), 0.25f, 0.0f}, 0.25f, (i % 2) == 0 ? PhysicsMaterial::wood() : PhysicsMaterial::metal()));
        }
        ActorDesc person{};
        const ObjectHandle walker = lab.elements.createActor(person);
        lab.elements.setActorCapsule(walker, Capsule::upright({1.5f, 0.9f, 1.0f}, 0.55f, 0.35f));
        lab.elements.addPatch({1.5f, 0.0f, 0.5f}, 2.0f, 24.0f, 0.8f, 15.0f);
        lab.run(0.5f);
        for (int i = 0; i < 120 * 20; ++i) {
            if ((i % 120) == 0) {
                lab.fire({0.6f * static_cast<f32>((i / 120) % 6), 0.6f, 0.0f}, 2.5f);
                DischargeDesc strike{};
                strike.point = {1.5f, 0.0f, 0.5f};
                lab.elements.discharge(strike);
            }
            if ((i % 240) == 60) {
                lab.elements.addWater({1.5f, 0.8f, 0.0f}, 1.0f, 2.0f, 0.5f);
            }
            if (readEvents) {
                lab.elements.clearEvents();
            }
            lab.tick();
            f32 sum = 0.0f;
            for (const ThermalExposure& e : lab.elements.exposures()) {
                sum += e.dose;
            }
            for (const ElectricHit& h : lab.elements.electricHits()) {
                sum += h.level;
            }
            trace.push_back(sum);
        }
        for (const BodyHandle crate : crates) {
            const ObjectView v = lab.view(crate);
            trace.push_back(v.temperature);
            trace.push_back(v.fuel);
            trace.push_back(v.water);
        }
        dropped = lab.elements.stats().eventsDropped;
    };
    std::vector<f32> read, unread;
    u32 droppedRead = 0, droppedUnread = 0;
    play(true, read, droppedRead);
    play(false, unread, droppedUnread);
    bool same = read.size() == unread.size();
    for (usize i = 0; same && i < read.size(); ++i) {
        same = read[i] == unread[i]; // bit for bit
    }
    report(std::format("20 s with the event list read every tick and never read: {} dropped, {} values compared, {}", droppedUnread, read.size(),
                       same ? "identical" : "DIFFERENT"));
    AGI_EXPECT(droppedRead == 0u && droppedUnread > 0u && same);
}

// ---------------------------------------------------------------------------
// Steady state allocates nothing; a busy update is measured
// ---------------------------------------------------------------------------
void busyScene(Lab& lab, std::vector<BodyHandle>& crates) {
    for (int i = 0; i < 24; ++i) {
        crates.push_back(lab.box({0.6f * static_cast<f32>(i % 8), 0.25f, 0.6f * static_cast<f32>(i / 8)}, 0.25f,
                                 (i % 3) == 0 ? PhysicsMaterial::metal() : PhysicsMaterial::wood()));
    }
    lab.elements.addPatch({2.0f, 0.0f, 0.6f}, 2.5f, 30.0f, 0.7f, 15.0f, true);
    ActorDesc person{};
    const ObjectHandle walker = lab.elements.createActor(person);
    lab.elements.setActorCapsule(walker, Capsule::upright({2.0f, 0.9f, -1.0f}, 0.55f, 0.35f));
    lab.run(1.0f);
}

void volley(Lab& lab, const std::vector<BodyHandle>& crates, int i) {
    if ((i % 240) == 0) {
        lab.fire({0.6f * static_cast<f32>((i / 240) % 8), 0.6f, 0.6f}, 3.0f);
    }
    if ((i % 240) == 60) {
        lab.frost({2.0f, 0.3f, 0.6f}, 1.0f);
    }
    if ((i % 120) == 30) {
        DischargeDesc strike{};
        strike.body  = crates[static_cast<usize>(i / 120) % crates.size()];
        strike.point = lab.world.getBody(strike.body) != nullptr ? lab.world.getBody(strike.body)->position : Vec3{};
        lab.elements.discharge(strike);
    }
    if ((i % 300) == 90) {
        lab.elements.addWater({0.6f * static_cast<f32>((i / 300) % 8), 0.8f, 0.6f}, 1.0f, 4.0f, 0.6f);
    }
    if ((i % 360) == 120) {
        WindDesc gust{};
        gust.origin    = {-2.0f, 0.3f, 0.6f};
        gust.direction = {1.0f, 0.0f, 0.0f};
        gust.speed     = 25.0f;
        lab.elements.addWind(gust);
    }
    lab.elements.clearEvents();
    lab.tick();
}

void testSteadyStateAllocations() {
    Lab lab;
    std::vector<BodyHandle> crates;
    busyScene(lab, crates);
    for (int i = 0; i < 2400; ++i) {
        volley(lab, crates, i); // capacities settle
    }
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    u32 mostActive = 0, mostBurning = 0, mostQueries = 0;
    for (int i = 2400; i < 2400 + 4800; ++i) {
        volley(lab, crates, i);
        mostActive  = std::max(mostActive, lab.elements.stats().activeObjects);
        mostBurning = std::max(mostBurning, lab.elements.stats().burning);
        mostQueries = std::max(mostQueries, lab.elements.stats().spatialQueries);
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("4800 busy ticks (fire, frost, pulses, water, wind over 24 bodies): {} allocations{}; peak {} active, {} alight, {} queries per tick",
                       delta.allocations, MemoryTracker::isEnabled() ? "" : " (counter compiled out)", mostActive, mostBurning, mostQueries));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
    AGI_EXPECT(mostActive > 5u && mostBurning > 0u && mostQueries < 200u);
}

void bench() {
    Lab lab;
    std::vector<BodyHandle> crates;
    busyScene(lab, crates);
    for (int i = 0; i < 1200; ++i) {
        volley(lab, crates, i);
    }
    f64 total = 0.0, worst = 0.0;
    u64 active = 0;
    const int ticks = 12000;
    for (int i = 1200; i < 1200 + ticks; ++i) {
        if ((i % 240) == 0) lab.fire({0.6f * static_cast<f32>((i / 240) % 8), 0.6f, 0.6f}, 1.5f);
        if ((i % 240) == 60) lab.frost({2.0f, 0.3f, 0.6f}, 1.0f);
        if ((i % 300) == 90) lab.elements.addWater({0.6f * static_cast<f32>((i / 300) % 8), 0.8f, 0.6f}, 1.0f, 4.0f, 0.6f);
        lab.elements.clearEvents();
        const auto t0 = std::chrono::steady_clock::now();
        lab.elements.update(kDt);
        const f64 us = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count();
        lab.world.stepFixed(kDt);
        total  += us;
        worst   = std::max(worst, us);
        active += lab.elements.stats().activeObjects;
    }
    std::cout << std::format("elements bench: {} ticks, mean {:.2f} us per update, worst {:.1f} us, mean {:.1f} active objects, {} puddles, {} bytes held\n",
                             ticks, total / ticks, worst, static_cast<f64>(active) / ticks, lab.elements.patches().size(), lab.elements.memoryBytes());
    // An idle world: bound objects, a puddle, nothing happening.
    Lab idle;
    std::vector<BodyHandle> still;
    busyScene(idle, still);
    idle.run(5.0f);
    total = 0.0;
    for (int i = 0; i < ticks; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        idle.elements.update(kDt);
        total += std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count();
    }
    std::cout << std::format("elements bench: idle (24 bodies, 1 puddle, 1 actor, nothing active): mean {:.3f} us per update\n", total / ticks);
}

} // namespace

int main(int argc, char** argv) {
    bool runBench = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        } else if (std::strcmp(argv[i], "--bench") == 0) {
            runBench = true;
        }
    }
    if (runBench) {
        bench();
        return 0;
    }
    testMaterialsUnderTheSameHeat();
    testWaterAndFire();
    testSpreadIsBounded();
    testFreezeSlideThaw();
    testIceMeltsIntoWater();
    testConduction();
    testWaterCarriesCharge();
    testPulseIsBounded();
    testWind();
    testWindAndFire();
    testExposure();
    testRobustness();
    testRecordPool();
    testElementalManifestations();
    testEventsDoNotMatter();
    testSteadyStateAllocations();
    if (g_failures != 0) {
        std::cerr << g_failures << " elements test failure(s)\n";
        return 1;
    }
    std::cout << "All elements tests passed.\n";
    return 0;
}
