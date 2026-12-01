// v0.6.2 — Elements played in the real village, without a window.
//
// The same ArcanaGame the executable runs, on `nordic_village.scene`, given
// the commands a player would give (VillageYardHarness.hpp), in the Elements
// yard north of the Runestone Circle. What is read back is the state of
// matter (ElementWorld) and of the combatants (RpgWorld): the five experiments
// of the delivery are sequences of ordinary casts, not scripted outcomes.
//
//   yard        what the scene's materials are as matter; bindings; costs
//   A           fire melts ice, the meltwater stays, a pulse that the dry
//               ground swallowed now reaches what stands in the water
//   B           water on stone, frozen by cold into ice the character and a
//               crate slide on, thawed by heat back into water
//   C           one cast of fire each on wood, stone and iron; the wood goes
//               on burning after the magic is over, until its fuel is
//               gone
//   D           one gust on four masses; a gust on a young flame and on an
//               established fire
//   E           many manifestations at once on the same things; one pulse,
//               one damage, by however many ways and from however many casters
//   antimagic   the three swords on elemental bolts, zones and gusts; what
//               was already done to matter stays done
//   rpg         resistance, vulnerability, immunity that still conducts, a
//               dummy of wood on fire, cold that slows, whose hit it is
//   lifecycle   a burning body removed, reset, reload
//   idle        ticks with nothing going on allocate nothing
//
// `--report` prints the measurements. `--bench` times the game's tick instead
// of running the tests.

#include "VillageYardHarness.hpp"

#include <chrono>

namespace {

using elements::ElectricHit;
using elements::ElementObject;
using elements::ElementWorld;
using elements::ObjectView;
using elements::SurfacePatch;
using rpg::CombatantHandle;
using rpg::DamageCause;
using rpg::DamageStatus;
using rpg::DamageType;
using rpg::Resource;
using rpg::Stat;

[[nodiscard]] const rpg::Combatant& player(const Yard& y) { return *y.game.rpg().get(y.game.player()); }
[[nodiscard]] f32 vital(const Yard& y, Resource r) { return y.game.rpg().resource(y.game.player(), r); }
[[nodiscard]] const rpg::Combatant& fixture(const Yard& y, std::string_view name) { return *y.game.rpg().get(y.target(name)->combatant); }
[[nodiscard]] f32 healthOf(const Yard& y, std::string_view name) { return fixture(y, name).resource(Resource::Health); }
[[nodiscard]] ObjectView matter(const Yard& y, std::string_view name) { return y.game.elements().inspect(y.find(name)); }
// The middle of an object of the scene. One body: where it is. Several (since
// v0.6.7C-R1 a standing stone is a plinth, a slab and a pointed top): the
// middle of them all, which is where the middle of its one box used to be.
[[nodiscard]] Vec3 centerOf(const Yard& y, std::string_view name) {
    Vec3 low{}, high{};
    u32 count = 0;
    for (const SceneBodyInfo& info : y.bodies) {
        const RigidBody* body = info.name == name ? y.world.getBody(info.body) : nullptr;
        if (body == nullptr) {
            continue;
        }
        const AABB box = body->collider.computeWorldAABB(body->position, body->rotation);
        low  = count == 0u ? box.min : Vec3{std::min(low.x, box.min.x), std::min(low.y, box.min.y), std::min(low.z, box.min.z)};
        high = count == 0u ? box.max : Vec3{std::max(high.x, box.max.x), std::max(high.y, box.max.y), std::max(high.z, box.max.z)};
        ++count;
    }
    return count == 1u ? y.body(name).position : (low + high) * 0.5f;
}
[[nodiscard]] const ElementWorld& elementsOf(const Yard& y) { return y.game.elements(); }
// Elemental manifestations alive (the yard's levitator always holds its crate: that one is not counted).
[[nodiscard]] u32 elemental(const Yard& y) {
    return y.active(ManifestationKind::ElementBolt) + y.active(ManifestationKind::ElementZone) + y.active(ManifestationKind::WindGust);
}
// States out of equilibrium when nobody has done anything: the block of iron
// that stands in the pure puddle is kept wet by it, and so is always one.
[[nodiscard]] u32 idleActive(const Yard& y) {
    u32 n = 0;
    for (const ElementObject& object : elementsOf(y).objects()) {
        n += (object.has(elements::kObjectActive) && !object.has(elements::kObjectPinned)) ? 1u : 0u;
    }
    return n;
}
[[nodiscard]] usize boundObjects(const Yard& y) {
    usize n = 0;
    for (const ElementObject& object : elementsOf(y).objects()) {
        n += object.has(elements::kObjectPinned) ? 1u : 0u;
    }
    return n;
}

// The puddle (or ice) nearest a point, within `reach`.
[[nodiscard]] const SurfacePatch* waterNear(const Yard& y, const Vec3& point, f32 reach = 1.0f) {
    const SurfacePatch* best = nullptr;
    f32 nearest              = reach;
    for (const SurfacePatch& patch : elementsOf(y).patches()) {
        const f32 d = std::hypot(patch.center.x - point.x, patch.center.z - point.z);
        if (d <= nearest) {
            nearest = d;
            best    = &patch;
        }
    }
    return best;
}

// Select an ability, look at a point, cast.
void cast(Yard& y, Ability ability, const Vec3& at) {
    y.select(ability);
    y.lookAt(at);
    y.press(&PlayerCommands::cast);
}

// Runs for `seconds`, gathering what cannot be read afterwards: the results
// of each update last one tick.
struct Gathered {
    std::vector<ElectricHit> hits;
    u32 exposures{0};
    u32 mostActive{0};
    u32 mostBurning{0};
    u32 mostQueries{0};
    f32 worstMicros{0.0f};
};
void runGathering(Yard& y, f32 seconds, Gathered& into, const PlayerCommands& held = {}) {
    const int ticks = static_cast<int>(std::lround(seconds / y.dt));
    for (int i = 0; i < ticks; ++i) {
        y.tick(held);
        const ElementWorld& e = elementsOf(y);
        for (const ElectricHit& hit : e.electricHits()) {
            into.hits.push_back(hit);
        }
        into.exposures  += static_cast<u32>(e.exposures().size());
        into.mostActive  = std::max(into.mostActive, e.stats().activeObjects);
        into.mostBurning = std::max(into.mostBurning, e.stats().burning);
        into.mostQueries = std::max(into.mostQueries, e.stats().spatialQueries);
        into.worstMicros = std::max(into.worstMicros, e.stats().updateMicros);
    }
}

[[nodiscard]] u32 hitsOn(const Gathered& g, const Yard& y, std::string_view name, u32 pulse = 0) {
    const elements::ObjectHandle object = elementsOf(y).objectOf(y.find(name));
    u32 n = 0;
    for (const ElectricHit& hit : g.hits) {
        n += (hit.object == object && !object.isNull() && (pulse == 0u || hit.pulse == pulse)) ? 1u : 0u;
    }
    return n;
}

// ---------------------------------------------------------------------------
void testYardAsMatter() {
    report("\n== The yard as matter ==");
    Yard y;
    y.run(1.0f);
    const ElementWorld& e = elementsOf(y);
    // What a thing is made of is the scene's material, not its model.
    AGI_EXPECT(matter(y, "element_wood_crate").substance == Substance::Wood);
    AGI_EXPECT(matter(y, "element_stone_block").substance == Substance::Stone);
    AGI_EXPECT(matter(y, "element_iron_block").substance == Substance::Metal);
    AGI_EXPECT(matter(y, "element_ice_block_1").substance == Substance::Ice);
    AGI_EXPECT(y.body("element_target_1").material.substance == Substance::Flesh); // a pillar that looks like stone
    AGI_EXPECT(matter(y, "element_target_5").substance == Substance::Wood);
    AGI_EXPECT(matter(y, "arcana_target_2").substance == Substance::Flesh);        // a stone fixture with health stands for a creature
    AGI_EXPECT(y.body("arcana_target_2").material.substance == Substance::Stone);  // its body is still stone to the physics
    AGI_EXPECT(matter(y, "arcane_altar").substance == Substance::Stone && !matter(y, "arcane_altar").tracked);
    // Nothing is out of equilibrium: only the combatants are known, and nothing is stepped.
    const usize combatants = y.game.rpg().count();
    report(std::format("at rest: {} matter records for {} combatants, {} active, {} puddles and ice ({} frozen), {} bytes held",
                       e.objects().size(), combatants, e.stats().activeObjects, e.patches().size(), e.stats().frozenPatches, e.memoryBytes()));
    AGI_EXPECT(boundObjects(y) == combatants && e.stats().burning == 0u);
    // The one state that is not a combatant's: the iron standing in the pure puddle, wet, and nothing else.
    AGI_EXPECT(e.objects().size() == combatants + 1u && e.stats().activeObjects == 1u && matter(y, "element_conductor_2").water > 0.0f);
    AGI_EXPECT(e.patches().size() == 3u && e.stats().frozenPatches == 1u && e.heatSources().empty() && e.winds().empty());
    // Each combatant's matter answers to that combatant's own number.
    for (const ElementObject& object : e.objects()) {
        if (object.has(elements::kObjectPinned)) {
            AGI_EXPECT(object.actor != 0u && !y.game.rpg().findByActor(object.actor).isNull() && object.has(elements::kObjectReports));
        }
    }
    const ElementObject* self = e.get(y.game.playerMatter());
    AGI_EXPECT(self != nullptr && self->has(elements::kObjectActor) && self->actor == y.game.playerCaster());
    AGI_EXPECT(near(self->position, y.character->center(), 0.05f) && self->temperature > 33.0f && self->temperature < 37.0f);
    // The two puddles hold different water; the rink is ice, and a body.
    const SurfacePatch* mineral = waterNear(y, {46.0f, 2.4f, 32.0f});
    const SurfacePatch* pure    = waterNear(y, {51.5f, 2.4f, 32.0f});
    const SurfacePatch* rink    = waterNear(y, {53.2f, 2.4f, 27.6f});
    AGI_EXPECT(mineral != nullptr && pure != nullptr && rink != nullptr);
    AGI_EXPECT(near(mineral->conductivity, 0.8f, 1.0e-4f) && near(pure->conductivity, 0.04f, 1.0e-4f) && !mineral->frozen() && !pure->frozen());
    AGI_EXPECT(rink->frozen() && y.world.isAlive(rink->slab) && y.world.getBody(rink->slab)->material.substance == Substance::Ice);
    // The crates on the rink rest on the ice, not on the stone under it.
    AGI_EXPECT(y.body("element_slider_2").position.y > y.body("element_wind_crate").position.y + 0.01f);

    // Elemental casts cost mana, once, and are refused whole.
    y.stand(kElementsYard);
    const CombatRules& rules = y.game.config().rules;
    f32 mana                 = vital(y, Resource::Mana);
    cast(y, Ability::Fire, kElementsYard + Vec3{8.0f, 6.0f, 0.0f}); // into the sky
    AGI_EXPECT(near(mana - vital(y, Resource::Mana), rules.fireMana, 0.1f) && y.active(ManifestationKind::ElementBolt) == 1u);
    const Manifestation* bolt = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::ElementBolt));
    AGI_EXPECT(bolt != nullptr && bolt->element == Element::Fire && bolt->intensity == y.game.rpg().stat(y.game.player(), Stat::ArcanePower));
    y.run(1.5f); // out of range in the air: gone, and nothing is left of it
    AGI_EXPECT(y.active(ManifestationKind::ElementBolt) == 0u && y.active(ManifestationKind::ElementZone) == 0u);
    y.press(&PlayerCommands::benchDrain);
    mana = vital(y, Resource::Mana);
    for (const Ability ability : {Ability::Fire, Ability::Frost, Ability::Lightning, Ability::Water, Ability::Wind}) {
        cast(y, ability, kElementsYard + Vec3{8.0f, 6.0f, 0.0f});
        AGI_EXPECT(elemental(y) == 0u && vital(y, Resource::Mana) <= mana + 0.2f && y.game.refusalAge(Resource::Mana) < 0.05f);
    }
    // The key that goes straight to the elements, and round them.
    y.select(Ability::Telekinesis);
    y.press(&PlayerCommands::nextElement);
    AGI_EXPECT(y.game.ability() == Ability::Fire);
    for (const Ability expected : {Ability::Frost, Ability::Lightning, Ability::Water, Ability::Wind, Ability::Fire}) {
        y.press(&PlayerCommands::nextElement);
        AGI_EXPECT(y.game.ability() == expected);
    }
}

// ---------------------------------------------------------------------------
// Experiment A: fire, ice, water, electricity
// ---------------------------------------------------------------------------
void testFireIceWaterLightning() {
    report("\n== A: fire melts ice, the water stays, charge follows the water ==");
    Yard y;
    y.stand({44.0f, 2.45f, 27.0f});
    const Vec3 ground{47.9f, 2.41f, 27.5f}; // the stone between the ice, the iron and the target
    const f32 before  = healthOf(y, "element_target_1");
    const f32 iceMass = y.body("element_ice_block_1").mass;

    // 1. A pulse into dry stone: nothing carries it, nobody is hurt.
    Gathered dry;
    cast(y, Ability::Lightning, ground);
    runGathering(y, 1.0f, dry);
    AGI_EXPECT(hitsOn(dry, y, "element_target_1") == 0u && healthOf(y, "element_target_1") == before);
    AGI_EXPECT(elementsOf(y).patches().size() == 3u);
    report(std::format("a pulse into the dry stone 0.7 m from the target: {} thing(s) reached, target {:.1f}/{:.0f}", dry.hits.size(),
                       healthOf(y, "element_target_1"), before));

    // 2. Fire on the ice, three casts. The block shrinks; its water gathers under it.
    f32 left[3]{};
    for (int i = 0; i < 3; ++i) {
        y.rest();
        cast(y, Ability::Fire, centerOf(y, "element_ice_block_1"));
        y.run(5.0f);
        left[i] = matter(y, "element_ice_block_1").massFraction;
    }
    const SurfacePatch* pool = waterNear(y, {47.0f, 2.4f, 27.0f}, 1.0f);
    AGI_EXPECT(pool != nullptr);
    if (pool == nullptr) {
        return;
    }
    report(std::format("three casts of fire on a {:.0f} kg block of ice: {:.0f}%, {:.0f}%, {:.0f}% left; puddle of {:.1f} kg, radius {:.2f} m, {:.0f} C, conductivity {:.2f}",
                       iceMass, 100.0f * left[0], 100.0f * left[1], 100.0f * left[2], pool->water, pool->radius, pool->temperature, pool->conductivity));
    AGI_EXPECT(left[0] < 0.95f && left[1] < left[0] && left[2] < left[1] && left[2] < 0.6f);
    AGI_EXPECT(pool->water > 12.0f && pool->radius > 1.5f && !pool->frozen());
    AGI_EXPECT(near(pool->conductivity, elementsOf(y).config().conductivityMeltwater, 0.02f)); // meltwater: a poor conductor
    AGI_EXPECT(y.body("element_ice_block_1").mass < iceMass);                                  // the body itself is smaller

    // 3. The magic is long over; the water is still there, and so is what was melted.
    y.run(6.0f);
    AGI_EXPECT(y.active(ManifestationKind::ElementZone) == 0u && y.active(ManifestationKind::ElementBolt) == 0u);
    AGI_EXPECT(elementsOf(y).heatSources().empty());
    pool = waterNear(y, {47.0f, 2.4f, 27.0f}, 1.0f);
    AGI_EXPECT(pool != nullptr && pool->water > 10.0f && near(matter(y, "element_ice_block_1").massFraction, left[2], 0.02f));
    AGI_EXPECT(healthOf(y, "element_target_1") == before); // the fire was not on it

    // 4. The same pulse into the same spot, now under water: the charge
    // reaches the iron and the target, as much of it as meltwater lets through.
    y.rest();
    Gathered wet;
    cast(y, Ability::Lightning, ground);
    runGathering(y, 1.0f, wet);
    const f32 charge   = y.game.arcana().config().lightningCharge * y.game.rpg().stat(y.game.player(), Stat::ArcanePower);
    const f32 expected = charge * elementsOf(y).config().pulseHopRetention * elementsOf(y).config().conductivityMeltwater *
                         y.game.config().rules.electricDamagePerCharge;
    const f32 lost = before - healthOf(y, "element_target_1");
    report(std::format("the same pulse with the ground wet: {} things reached; target lost {:.2f} (meltwater passes {:.0f}% : expected {:.2f})",
                       wet.hits.size(), lost, 100.0f * elementsOf(y).config().conductivityMeltwater, expected));
    AGI_EXPECT(hitsOn(wet, y, "element_target_1") == 1u && near(lost, expected, 0.05f));
    bool reachedIron = false;
    for (const ElectricHit& hit : wet.hits) {
        reachedIron = reachedIron || hit.body == y.find("element_conductor_1");
    }
    AGI_EXPECT(reachedIron);
    const rpg::Combatant& target = fixture(y, "element_target_1");
    AGI_EXPECT(target.lastDamage.type == DamageType::Electric && target.lastDamage.cause == static_cast<u8>(DamageCause::Discharge));
    AGI_EXPECT(target.lastDamage.instigator == y.game.player() && target.lastDamage.origin == y.game.player());
}

// ---------------------------------------------------------------------------
// Experiment B: water, cold, grip, heat
// ---------------------------------------------------------------------------
void testWetFrozenSlipperyThawed() {
    report("\n== B: a wet floor frozen, slid on, and thawed ==");
    Yard y;
    const Vec3 from{42.5f, 2.45f, 25.7f};
    const Vec3 spot{45.6f, 2.41f, 25.7f}; // open stone: nothing within reach of a splash
    y.stand(from);
    const usize bodies = y.world.bodyCount();

    // How the character stops on this stone, dry.
    const auto walkAndStop = [&](const Vec3& start) {
        y.character->teleport(start);
        y.run(0.3f);
        CharacterInput forward{};
        forward.move = {1.0f, 0.0f, 0.0f};
        y.run(0.5f, {}, forward);
        const f32 speed = y.character->velocity().length();
        const Vec3 at   = y.character->position();
        int ticks       = 0;
        while (y.character->velocity().length() > 0.05f && ticks++ < 1200) {
            y.tick();
        }
        return std::pair<f32, f32>{speed, (y.character->position() - at).length()};
    };
    const auto [drySpeed, dryStop] = walkAndStop(spot - Vec3{0.9f, -0.04f, 0.0f});

    // 1. Water on the stone.
    y.stand(from);
    cast(y, Ability::Water, spot);
    y.run(1.0f);
    const SurfacePatch* pool = waterNear(y, spot, 0.6f);
    AGI_EXPECT(pool != nullptr && !pool->frozen() && pool->water > 6.0f);
    if (pool == nullptr) {
        for (const SurfacePatch& p : elementsOf(y).patches()) {
            report(std::format("  (no puddle at the spot) water at ({:.2f}, {:.2f}, {:.2f}): {:.1f} kg, radius {:.2f}", p.center.x, p.center.y, p.center.z,
                               p.water, p.radius));
        }
        report(std::format("  mana {:.0f}, ability {}, lost {:.1f} kg, message: {}", vital(y, Resource::Mana), abilityName(y.game.ability()),
                           elementsOf(y).stats().waterLost, y.game.message()));
        return;
    }
    report(std::format("an orb of water on the stone: a puddle of {:.1f} kg, radius {:.2f} m, {:.1f} mm deep", pool->water, pool->radius,
                       pool->water / pool->area()));
    const auto [wetSpeed, wetStop] = walkAndStop(spot - Vec3{0.9f, -0.04f, 0.0f});
    AGI_EXPECT(near(wetStop, dryStop, 0.05f) && y.world.bodyCount() == bodies); // wet stone is still stone to the feet

    // 2. Cold over it: it freezes, and the ice is a body of ice.
    y.stand(from);
    y.rest();
    cast(y, Ability::Frost, spot);
    f32 frozeAt = -1.0f;
    for (int i = 0; i < 600; ++i) {
        y.tick();
        const SurfacePatch* p = waterNear(y, spot, 0.6f);
        if (frozeAt < 0.0f && p != nullptr && p->frozen()) {
            frozeAt = static_cast<f32>(i + 1) * kDt;
        }
    }
    pool = waterNear(y, spot, 0.6f);
    AGI_EXPECT(pool != nullptr && pool->frozen() && frozeAt > 0.0f && frozeAt < 4.5f);
    if (pool == nullptr || !pool->frozen()) {
        return;
    }
    const BodyHandle slab = pool->slab;
    report(std::format("one cast of frost: ice after {:.2f} s; {:.1f} kg frozen, {:.1f} kg still liquid, {:.1f} C", frozeAt, pool->ice, pool->water,
                       pool->temperature));
    AGI_EXPECT(y.world.isAlive(slab) && y.world.bodyCount() == bodies + 1u && y.active(ManifestationKind::ElementZone) == 0u);

    // 3. The character on it: the grip of ice.
    y.character->teleport(pool->center + Vec3{-0.6f, 0.05f, 0.0f});
    y.run(0.3f);
    AGI_EXPECT(y.character->isGrounded() && y.character->groundBody() == slab);
    const auto [iceSpeed, iceStop] = walkAndStop(pool->center + Vec3{-0.7f, 0.05f, 0.0f});
    report(std::format("character after 0.5 s of walking: dry stone {:.2f} m/s, stops in {:.2f} m; wet stone {:.2f} m/s, {:.2f} m; ice {:.2f} m/s, stops in {:.2f} m",
                       drySpeed, dryStop, wetSpeed, wetStop, iceSpeed, iceStop));
    AGI_EXPECT(iceSpeed < 0.75f * drySpeed && iceStop > 2.0f * dryStop);

    // A crate given the same speed on the stone and on the scene's rink.
    const auto slide = [&](std::string_view name) {
        const BodyHandle crate = y.find(name);
        y.world.getBodyMut(crate)->applyImpulse(Vec3{0.0f, 0.0f, 1.0f} * (y.world.getBody(crate)->mass * 2.5f));
        const Vec3 start = y.world.getBody(crate)->position;
        y.run(2.5f);
        return (y.world.getBody(crate)->position - start).length();
    };
    const f32 onStone = slide("element_wind_crate");
    const f32 onIce   = slide("element_slider_2");
    report(std::format("a crate given 2.5 m/s: {:.2f} m on stone, {:.2f} m on the rink", onStone, onIce));
    AGI_EXPECT(onIce > 2.5f * onStone);

    // 4. Heat: the ice is gone, the water is not.
    y.stand(from);
    y.rest();
    cast(y, Ability::Fire, spot);
    y.run(5.0f);
    pool = waterNear(y, spot, 0.6f);
    AGI_EXPECT(pool != nullptr && !pool->frozen() && pool->slab.isNull() && pool->water > 2.0f);
    AGI_EXPECT(!y.world.isAlive(slab) && y.world.bodyCount() == bodies);
    report(std::format("one cast of fire: thawed, {:.1f} kg of water left at {:.0f} C", pool != nullptr ? pool->water : 0.0f,
                       pool != nullptr ? pool->temperature : 0.0f));
    y.run(8.0f); // the puddle cools
    y.character->teleport(spot + Vec3{-0.6f, 0.05f, 0.0f});
    y.run(0.3f);
    AGI_EXPECT(y.character->isGrounded() && y.character->groundTraction() == 1.0f);
}

// ---------------------------------------------------------------------------
// Experiment C: materials and combustion
// ---------------------------------------------------------------------------
void testOneFireThreeMaterials() {
    report("\n== C: the same cast on wood, stone and iron ==");
    Yard y;
    const char* names[3] = {"element_wood_crate", "element_stone_block", "element_iron_block"};
    f32 peak[3]{};
    f32 caughtAt = -1.0f;
    for (int k = 0; k < 3; ++k) {
        const Vec3 at = centerOf(y, names[k]);
        y.stand({at.x, 2.45f, at.z - 3.0f});
        y.rest();
        cast(y, Ability::Fire, at);
        for (int i = 0; i < 600; ++i) { // the zone lasts four seconds
            y.tick();
            peak[k] = std::max(peak[k], matter(y, names[k]).temperature);
            if (k == 0 && caughtAt < 0.0f && matter(y, names[0]).burning) {
                caughtAt = static_cast<f32>(i + 1) * kDt;
            }
        }
    }
    report(std::format("one cast of fire each: wood up to {:.0f} C (caught after {:.2f} s), stone up to {:.0f} C, iron up to {:.1f} C", peak[0],
                       caughtAt, peak[1], peak[2]));
    const ObjectView wood = matter(y, names[0]), stone = matter(y, names[1]), iron = matter(y, names[2]);
    AGI_EXPECT(caughtAt > 0.0f && wood.burning);                                    // wood caught
    AGI_EXPECT(!stone.burning && !stone.charred && peak[1] > 80.0f);                // stone only got hot
    AGI_EXPECT(!iron.burning && peak[2] > 16.0f && peak[2] < 0.4f * peak[1]);       // iron barely warmed
    AGI_EXPECT(stone.props->flammability == 0.0f && iron.props->flammability == 0.0f && wood.props->flammability > 0.0f);

    // The magic ended ten seconds ago and more. The wood burns on.
    AGI_EXPECT(elemental(y) == 0u && elementsOf(y).heatSources().empty());
    AGI_EXPECT(wood.burning && wood.fuel < 1.0f && elementsOf(y).stats().burning == 1u);
    f32 outAt = -1.0f;
    for (int i = 0; i < 120 * 150 && outAt < 0.0f; ++i) {
        y.tick();
        if (!matter(y, names[0]).burning) {
            outAt = 10.0f + static_cast<f32>(i + 1) * kDt;
        }
    }
    report(std::format("the crate burnt for about {:.0f} s with no magic on it, then was out of fuel", outAt));
    AGI_EXPECT(outAt > 20.0f && matter(y, names[0]).charred && matter(y, names[0]).fuel == 0.0f);
    AGI_EXPECT(elementsOf(y).stats().burning == 0u);
    // Nobody stood near: nobody was hurt.
    AGI_EXPECT(healthOf(y, "element_target_2") == 100.0f && vital(y, Resource::Health) == 100.0f);
}

// ---------------------------------------------------------------------------
// Experiment D: wind
// ---------------------------------------------------------------------------
void testGust() {
    report("\n== D: one gust, four masses; wind and fire ==");
    Yard y;
    y.stand({42.0f, 2.45f, 37.6f});
    const char* names[4] = {"element_wind_light", "element_wind_crate", "element_wind_barrel", "element_wind_iron"};
    Vec3 start[4];
    f32 peak[4]{};
    for (int k = 0; k < 4; ++k) {
        start[k] = centerOf(y, names[k]);
    }
    cast(y, Ability::Wind, {46.0f, 2.65f, 37.6f});
    AGI_EXPECT(y.active(ManifestationKind::WindGust) == 1u && elementsOf(y).winds().size() == 1u);
    for (int i = 0; i < 480; ++i) {
        y.tick();
        for (int k = 0; k < 4; ++k) {
            peak[k] = std::max(peak[k], y.body(names[k]).linearVelocity.length());
        }
    }
    f32 moved[4];
    for (int k = 0; k < 4; ++k) {
        moved[k] = (centerOf(y, names[k]) - start[k]).length();
    }
    report(std::format("one gust: {:.0f} kg {:.2f} m (peak {:.1f} m/s) | {:.0f} kg {:.2f} m ({:.1f} m/s) | {:.0f} kg {:.2f} m ({:.1f} m/s) | {:.0f} kg of iron {:.3f} m",
                       y.body(names[0]).mass, moved[0], peak[0], y.body(names[1]).mass, moved[1], peak[1], y.body(names[2]).mass, moved[2], peak[2],
                       y.body(names[3]).mass, moved[3]));
    AGI_EXPECT(moved[0] > moved[1] && moved[1] > moved[2] && moved[1] > 0.1f && moved[3] < 0.05f);
    AGI_EXPECT(peak[0] < 40.0f && y.active(ManifestationKind::WindGust) == 0u && elementsOf(y).winds().empty());
    AGI_EXPECT(vital(y, Resource::Health) == 100.0f); // whoever raises the wind is not thrown by it

    // Wind and fire. The firewood is static: the fire cannot be blown away, only blown on.
    y.press(&PlayerCommands::resetExperiment);
    y.stand({48.0f, 2.45f, 37.65f});
    cast(y, Ability::Fire, centerOf(y, "element_firewood_1"));
    y.run(12.0f);
    AGI_EXPECT(matter(y, "element_firewood_1").burning && matter(y, "element_firewood_1").flame > 0.95f);
    // A second fire, just caught: the magic that lit it is ended at once (H), the flame is its own.
    y.rest();
    cast(y, Ability::Fire, centerOf(y, "element_firewood_2"));
    int guard = 0;
    while (!matter(y, "element_firewood_2").burning && guard++ < 600) {
        y.tick();
    }
    y.press(&PlayerCommands::endEffect);
    AGI_EXPECT(elemental(y) == 0u && matter(y, "element_firewood_2").burning && matter(y, "element_firewood_2").flame < 0.5f);
    const f32 youngFuel = matter(y, "element_firewood_2").fuel;
    const f32 oldFuel   = matter(y, "element_firewood_1").fuel;
    y.rest();
    cast(y, Ability::Wind, {51.0f, 2.7f, 37.65f});
    y.run(1.5f);
    const ObjectView young = matter(y, "element_firewood_2"), old = matter(y, "element_firewood_1");
    report(std::format("a gust over two fires: the one just caught is {} (fuel {:.2f}), the established one is {} at {:.0f} C (burnt {:.3f} of its fuel in 1.5 s)",
                       young.burning ? "still alight" : "out", young.fuel, old.burning ? "alight" : "out", old.temperature, oldFuel - old.fuel));
    AGI_EXPECT(!young.burning && !young.charred && near(young.fuel, youngFuel, 0.02f)); // blown out with its fuel intact
    AGI_EXPECT(old.burning && old.fuel < oldFuel);                                      // the wind did not put it out
}

// ---------------------------------------------------------------------------
// Experiment E: many manifestations at once; one pulse, one damage
// ---------------------------------------------------------------------------
void testCombinedAndNoDuplicates() {
    report("\n== E: everything at once, and nothing counted twice ==");
    Yard y;
    y.stand({42.6f, 2.45f, 32.0f}); // west of the mineral pool, outside it
    const CombatRules& rules          = y.game.config().rules;
    const elements::ElementConfig& ec = elementsOf(y).config();
    const f32 flesh                   = elementsOf(y).props(Substance::Flesh).electricalConductivity;
    const Vec3 water{46.2f, 2.41f, 31.3f}; // open water of the mineral pool

    // (a) One pulse into the pool: each of the two targets standing in it is reached once.
    Gathered one;
    cast(y, Ability::Lightning, water);
    runGathering(y, 1.0f, one);
    const f32 perPulse = 100.0f * ec.pulseHopRetention * std::min(0.8f, flesh) * rules.electricDamagePerCharge;
    report(std::format("one pulse into mineral water: {} things reached; common target lost {:.2f} (expected {:.2f}); the immune one lost {:.2f} and was reached {} time(s)",
                       one.hits.size(), 100.0f - healthOf(y, "element_target_6"), perPulse, 100.0f - healthOf(y, "element_target_4"),
                       hitsOn(one, y, "element_target_4")));
    AGI_EXPECT(hitsOn(one, y, "element_target_6") == 1u && hitsOn(one, y, "element_target_4") == 1u);
    AGI_EXPECT(near(100.0f - healthOf(y, "element_target_6"), perPulse, 0.02f));
    // Immune to the damage, not to the physics: the charge reached it all the same.
    AGI_EXPECT(healthOf(y, "element_target_4") == 100.0f && y.target("element_target_4")->lastStatus == DamageStatus::Immune);

    // (b) The immune target struck directly: it takes nothing, and passes the charge on through the water.
    y.rest();
    const f32 sixBefore = healthOf(y, "element_target_6");
    Gathered through;
    cast(y, Ability::Lightning, centerOf(y, "element_target_4") + Vec3{0.0f, 0.4f, 0.0f});
    runGathering(y, 1.0f, through);
    const f32 relayed = 100.0f * ec.pulseHopRetention * std::min(flesh, 0.8f) * ec.pulseHopRetention * std::min(0.8f, flesh) * rules.electricDamagePerCharge;
    report(std::format("the immune target struck directly: it lost {:.2f}; the common target beside it, through the water, lost {:.2f} (expected {:.2f})",
                       100.0f - healthOf(y, "element_target_4"), sixBefore - healthOf(y, "element_target_6"), relayed));
    AGI_EXPECT(healthOf(y, "element_target_4") == 100.0f && near(sixBefore - healthOf(y, "element_target_6"), relayed, 0.02f));
    AGI_EXPECT(hitsOn(through, y, "element_target_6") == 1u);

    // (c) Ten casters, ten pulses landing in the same tick: ten damages, each once.
    y.press(&PlayerCommands::resetExperiment);
    for (int i = 0; i < 10; ++i) {
        ElementBoltDesc bolt{};
        bolt.element   = Element::Lightning;
        bolt.origin    = {46.2f, 4.4f, 31.3f};
        bolt.direction = {0.0f, -1.0f, 0.0f};
        AGI_EXPECT(!y.game.arcana().castElementBolt(y.game.rpg().issueActor(), bolt).isNull());
    }
    Gathered ten;
    runGathering(y, 1.0f, ten);
    u32 pulses = 0;
    {
        std::vector<u32> seen;
        for (const ElectricHit& hit : ten.hits) {
            if (std::find(seen.begin(), seen.end(), hit.pulse) == seen.end()) {
                seen.push_back(hit.pulse);
            }
        }
        pulses = static_cast<u32>(seen.size());
        // Within each pulse, nothing is reached twice.
        for (const u32 pulse : seen) {
            AGI_EXPECT(hitsOn(ten, y, "element_target_6", pulse) == 1u && hitsOn(ten, y, "element_target_4", pulse) == 1u);
        }
    }
    report(std::format("ten casters, ten pulses in one tick: {} pulses, {} hits; common target lost {:.2f} (10 x {:.3f} = {:.2f}); {} answered hits kept outside its slots",
                       pulses, ten.hits.size(), 100.0f - healthOf(y, "element_target_6"), perPulse, 10.0f * perPulse, y.game.rpg().overflowHitCount()));
    AGI_EXPECT(pulses == 10u && near(100.0f - healthOf(y, "element_target_6"), 10.0f * perPulse, 0.05f));
    AGI_EXPECT(healthOf(y, "element_target_4") == 100.0f && elementsOf(y).stats().pulsesRefused == 0u);

    // (d) Everything at once over the pool and its targets: fire and frost on the same
    // place, water, wind across, pulses twice a second. Nothing blows up, nothing is refused,
    // health only falls, and each pulse still counts once.
    y.press(&PlayerCommands::resetExperiment);
    y.stand({42.6f, 2.45f, 32.0f});
    Gathered storm;
    const Vec3 between{46.1f, 2.41f, 32.5f}; // the water between the two targets: both stand within what lands there
    const Ability order[] = {Ability::Fire, Ability::Frost, Ability::Water, Ability::Lightning, Ability::Wind, Ability::Lightning,
                             Ability::Fire, Ability::Lightning, Ability::Frost, Ability::Lightning, Ability::Water, Ability::Lightning};
    f32 lowest6 = 100.0f;
    bool monotonic = true, finite = true;
    for (const Ability ability : order) {
        y.rest();
        cast(y, ability, ability == Ability::Wind ? Vec3{46.2f, 2.9f, 32.3f} : between);
        runGathering(y, 0.5f, storm);
        const f32 h = healthOf(y, "element_target_6");
        monotonic   = monotonic && h <= lowest6 + 1.0e-4f; // nothing heals
        lowest6     = std::min(lowest6, h);
        for (const ElementObject& object : elementsOf(y).objects()) {
            finite = finite && std::isfinite(object.temperature) && std::isfinite(object.water) && object.temperature > -274.0f && object.temperature < 3001.0f;
        }
    }
    runGathering(y, 8.0f, storm);
    {
        std::vector<u32> seen;
        bool once = true;
        for (const ElectricHit& hit : storm.hits) {
            if (std::find(seen.begin(), seen.end(), hit.pulse) == seen.end()) {
                seen.push_back(hit.pulse);
            }
        }
        for (const u32 pulse : seen) {
            once = once && hitsOn(storm, y, "element_target_6", pulse) <= 1u && hitsOn(storm, y, "element_target_4", pulse) <= 1u;
        }
        AGI_EXPECT(once && seen.size() == 5u);
    }
    const elements::ElementStats& stats = elementsOf(y).stats();
    report(std::format("twelve casts in six seconds on one spot: peak {} active states, {} alight, {} queries in a tick, worst update {:.0f} us; common target {:.1f}/100, immune target {:.1f}/100; refused: {} records, {} pulses, {} puddles",
                       storm.mostActive, storm.mostBurning, storm.mostQueries, storm.worstMicros, healthOf(y, "element_target_6"),
                       healthOf(y, "element_target_4"), stats.recordsRefused, stats.pulsesRefused, stats.patchesRefused));
    AGI_EXPECT(monotonic && finite && elemental(y) == 0u);
    AGI_EXPECT(stats.recordsRefused == 0u && stats.pulsesRefused == 0u && stats.patchesRefused == 0u && stats.eventsDropped == 0u);
    AGI_EXPECT(storm.mostActive < 40u && storm.mostQueries < 60u);
    AGI_EXPECT(healthOf(y, "element_target_6") < 100.0f);
    // The immune target took fire and frost like anybody (it is immune to electric damage only).
    AGI_EXPECT(healthOf(y, "element_target_4") < 100.0f);
}

// ---------------------------------------------------------------------------
// The three swords
// ---------------------------------------------------------------------------
[[nodiscard]] const Emitter& openEmitter(const Yard& y) {
    for (const Emitter& e : y.game.emitters()) {
        if (!e.sealed) {
            return e;
        }
    }
    return y.game.emitters()[0];
}
[[nodiscard]] const Emitter& sealedEmitter(const Yard& y) {
    for (const Emitter& e : y.game.emitters()) {
        if (e.sealed) {
            return e;
        }
    }
    return y.game.emitters()[0];
}

void setEmitters(Yard& y, EmitterMode mode) {
    for (u32 i = 0; i < kEmitterModeCount && y.game.emitterMode() != mode; ++i) {
        y.press(&PlayerCommands::benchNextEmitterMode);
    }
}

// Waits for the emitter's next shot and for that shot to be over.
bool takeShot(Yard& y, const Emitter& emitter, const PlayerCommands& held = {}) {
    const u32 fired = emitter.fired;
    for (int i = 0; i < 120 * 6 && emitter.fired == fired; ++i) {
        y.tick(held);
    }
    if (emitter.fired == fired) {
        return false;
    }
    for (int i = 0; i < 120 * 2 && y.active(ManifestationKind::ElementBolt) > 0u; ++i) {
        y.tick(held);
    }
    return y.active(ManifestationKind::ElementBolt) == 0u;
}

void testSwordsOnBolts() {
    report("\n== Antimagic: the three swords on elemental bolts ==");
    PlayerCommands guard{};
    guard.guardHeld = true;
    const auto inLane = [](Yard& y, const Emitter*& emitter, EmitterMode mode) {
        y.run(1.0f);
        setEmitters(y, mode);
        y.character->teleport(kInTheLane);
        y.tick();
        emitter = &openEmitter(y);
        y.lookAt(emitter->muzzle);
    };

    // Unguarded, a bolt of fire lands: the player is heated, and hurt by the heat. Whose heat is known.
    {
        Yard y;
        const Emitter* emitter = nullptr;
        inLane(y, emitter, EmitterMode::Fire);
        AGI_EXPECT(takeShot(y, *emitter));
        y.run(2.0f);                         // two seconds standing in the blaze it left
        y.character->teleport(kByTheCrates); // then out of the lane, before the next shot
        y.run(14.0f);
        const f32 lost = 100.0f - vital(y, Resource::Health);
        report(std::format("a bolt of fire taken unguarded and two seconds in its blaze: {:.1f} health lost to heat", lost));
        AGI_EXPECT(lost > 1.0f && lost < 60.0f && y.game.lastTaken().type == DamageType::Fire && y.game.lastTaken().cause == DamageCause::Exposure);
        AGI_EXPECT(player(y).lastDamage.instigator == emitter->combatant && player(y).lastDamage.origin == emitter->combatant);
        // Plain steel in guard stops none of it: a blade parries a cut, not heat.
        Yard steel;
        inLane(steel, emitter, EmitterMode::Fire);
        const f32 stamina = vital(steel, Resource::Stamina);
        AGI_EXPECT(takeShot(steel, *emitter, guard));
        steel.run(2.0f, guard);
        steel.character->teleport(kByTheCrates);
        steel.run(14.0f);
        AGI_EXPECT(near(100.0f - vital(steel, Resource::Health), lost, 0.5f) && steel.game.lastTaken().blocked == 0.0f);
        AGI_EXPECT(vital(steel, Resource::Stamina) >= stamina - 0.01f);
    }
    // Nullifier in guard: the bolt ends there. No blaze, no heat, no damage.
    {
        Yard y;
        const Emitter* emitter = nullptr;
        inLane(y, emitter, EmitterMode::Fire);
        y.select(Sword::Nullifier);
        for (int shot = 0; shot < 3; ++shot) {
            AGI_EXPECT(takeShot(y, *emitter, guard));
        }
        y.run(2.0f, guard);
        AGI_EXPECT(vital(y, Resource::Health) == 100.0f && y.active(ManifestationKind::ElementZone) == 0u);
        AGI_EXPECT(elementsOf(y).heatSources().empty() && idleActive(y) == 1u); // the iron in the puddle, as always
        report(std::format("nullifier in guard against three bolts of fire: health {:.0f}, no blaze, no state of matter disturbed", vital(y, Resource::Health)));
    }
    // Reflector in guard: the same bolt goes back. Its blaze is on the emitter, on the player's account, cast by the emitter.
    {
        Yard y;
        const Emitter* emitter = nullptr;
        inLane(y, emitter, EmitterMode::Fire);
        y.select(Sword::Reflector);
        AGI_EXPECT(takeShot(y, *emitter, guard));
        y.character->teleport(kByTheCrates); // away, so that only the returned bolt is in play
        y.run(8.0f);
        const rpg::Combatant* stone = y.game.rpg().get(emitter->combatant);
        report(std::format("reflector in guard: the bolt of fire went back; emitter {:.1f}/{:.0f}, player {:.0f}/100", stone->resource(Resource::Health),
                           y.game.config().rules.emitterHealth, vital(y, Resource::Health)));
        AGI_EXPECT(stone->resource(Resource::Health) < y.game.config().rules.emitterHealth && vital(y, Resource::Health) == 100.0f);
        AGI_EXPECT(stone->lastDamage.type == DamageType::Fire && stone->lastDamage.instigator == y.game.player() &&
                   stone->lastDamage.origin == emitter->combatant);
        AGI_EXPECT(player(y).damageDealt > 0.0f && y.target(emitter->name)->lastBy == "projétil de fogo refletido");
    }
    // Absorber in guard: each bolt is taken whole, while there is room for it; then they land.
    {
        Yard y;
        const Emitter* emitter = nullptr;
        inLane(y, emitter, EmitterMode::Lightning);
        y.select(Sword::Absorber);
        const f32 each = y.game.arcana().config().boltEnergy;
        f32 charge[6]{};
        for (int shot = 0; shot < 6; ++shot) {
            AGI_EXPECT(takeShot(y, *emitter, guard));
            charge[shot] = y.game.charge();
        }
        report(std::format("absorber in guard against six lightning bolts: charge {:.0f}, {:.0f}, {:.0f}, {:.0f}, {:.0f}, {:.0f} of {:.0f}; health {:.1f}",
                           charge[0], charge[1], charge[2], charge[3], charge[4], charge[5], y.game.config().absorberCapacity,
                           vital(y, Resource::Health)));
        AGI_EXPECT(near(charge[0], each, 1.0e-3f) && near(charge[4], 5.0f * each, 1.0e-3f) && near(charge[5], 5.0f * each, 1.0e-3f));
        // Five fitted; the sixth did not, and struck: electric damage, once.
        AGI_EXPECT(near(100.0f - vital(y, Resource::Health), 100.0f * y.game.config().rules.electricDamagePerCharge, 0.6f));
        AGI_EXPECT(y.game.lastTaken().type == DamageType::Electric || y.game.lastTaken().type == DamageType::Fire);
    }
    // Water is matter: the absorber does not take it, the nullifier makes it fall, the reflector sends it back.
    {
        Yard y;
        const Emitter* emitter = nullptr;
        inLane(y, emitter, EmitterMode::Water);
        y.select(Sword::Absorber);
        AGI_EXPECT(takeShot(y, *emitter, guard));
        const ElementObject* self = elementsOf(y).get(y.game.playerMatter());
        AGI_EXPECT(y.game.charge() == 0.0f && self->water > 0.2f); // not absorbed: the player is wet
        const f32 wetAfterAbsorber = self->water;
        y.select(Sword::Nullifier);
        const usize puddles = elementsOf(y).patches().size();
        y.run(30.0f); // dry off a little; shots keep coming, unguarded
        y.press(&PlayerCommands::resetExperiment);
        y.character->teleport(kInTheLane);
        y.tick();
        y.lookAt(emitter->muzzle);
        AGI_EXPECT(takeShot(y, *emitter, guard));
        self = elementsOf(y).get(y.game.playerMatter());
        // Nullified at the blade: the magic that held it ended and the water fell where it was, at the player's feet.
        const SurfacePatch* spilled = waterNear(y, y.character->position(), 2.5f);
        report(std::format("an orb of water: absorber does not take it (player {:.2f} kg wet, charge 0); nullified, it falls where it was ({} puddle(s), {:.1f} kg)",
                           wetAfterAbsorber, elementsOf(y).patches().size(), spilled != nullptr ? spilled->water : 0.0f));
        AGI_EXPECT(spilled != nullptr && spilled->water > 1.0f);
        (void)puddles;
    }
    // A sealed emitter's bolts: only the nullifier ends them.
    {
        Yard y;
        y.run(1.0f);
        setEmitters(y, EmitterMode::Frost);
        y.character->teleport(kInTheSealedLane);
        y.tick();
        const Emitter& sealed = sealedEmitter(y);
        y.lookAt(sealed.muzzle);
        y.select(Sword::Reflector);
        AGI_EXPECT(takeShot(y, sealed, guard));
        y.run(1.0f, guard);
        AGI_EXPECT(y.active(ManifestationKind::ElementZone) == 1u); // it landed: a cold where the player stands
        y.select(Sword::Nullifier);
        y.character->teleport(kInTheSealedLane + Vec3{0.0f, 0.0f, 3.0f});
        y.run(6.0f);
        const u32 zonesBefore = y.game.arcana().stats().castTotal;
        y.lookAt(sealed.muzzle);
        AGI_EXPECT(takeShot(y, sealed, guard));
        AGI_EXPECT(y.active(ManifestationKind::ElementZone) == 0u && y.game.arcana().stats().castTotal == zonesBefore + 1u); // the bolt only
    }
}

// What a sword does to a manifestation, and what it does not do to matter.
void testSwordsLeaveMatterAlone() {
    report("\n== Antimagic: ending the magic does not undo the matter ==");
    Yard y;
    ArcanaWorld& arcana = y.game.arcana();
    const CasterId me   = y.game.playerCaster();
    const auto blade = [&](ArtifactKind kind, const Vec3& through, f32 room = 0.0f) {
        ArtifactSweep sweep{};
        sweep.artifact   = kind;
        sweep.wielder    = me;
        sweep.blade      = Capsule{through - Vec3{0.4f, 0.0f, 0.0f}, through + Vec3{0.4f, 0.0f, 0.0f}, 0.05f};
        sweep.redirect   = {0.0f, 0.0f, 1.0f};
        sweep.absorbRoom = room;
        return arcana.sweepArtifact(sweep);
    };

    // 1. Fire lit by a zone; the zone nullified. The crate burns on, and what was heated is still hot.
    const Vec3 crate = centerOf(y, "element_wood_crate");
    y.stand({crate.x, 2.45f, crate.z - 3.0f});
    cast(y, Ability::Fire, crate);
    int guard = 0;
    while (!matter(y, "element_wood_crate").burning && guard++ < 600) {
        y.tick();
    }
    AGI_EXPECT(matter(y, "element_wood_crate").burning && y.active(ManifestationKind::ElementZone) == 1u);
    const Manifestation zone = *arcana.get(arcana.find(me, ManifestationKind::ElementZone));
    const f32 hot            = matter(y, "element_wood_crate").temperature;
    // The reflector does nothing to a place.
    AGI_EXPECT(blade(ArtifactKind::Reflector, zone.center).reflected == 0u && y.active(ManifestationKind::ElementZone) == 1u);
    // The nullifier that only brushes its edge does nothing either: the core is what holds it.
    AGI_EXPECT(blade(ArtifactKind::Nullifier, zone.center + Vec3{0.0f, 0.0f, -(zone.radius - 0.1f)}).nullified == 0u);
    const ArtifactOutcome ended = blade(ArtifactKind::Nullifier, zone.center);
    AGI_EXPECT(ended.nullified == 1u && y.active(ManifestationKind::ElementZone) == 0u && elementsOf(y).heatSources().empty());
    y.tick();
    AGI_EXPECT(matter(y, "element_wood_crate").burning && matter(y, "element_wood_crate").temperature > hot - 30.0f);
    y.run(5.0f);
    report(std::format("the zone that lit the crate nullified: the crate is {} 5 s later at {:.0f} C (it was {:.0f} C when the magic ended)",
                       matter(y, "element_wood_crate").burning ? "still burning" : "out", matter(y, "element_wood_crate").temperature, hot));
    AGI_EXPECT(matter(y, "element_wood_crate").burning && matter(y, "element_wood_crate").flame > 0.9f);
    // A nullifying blade through the burning crate itself: ordinary fire is not a manifestation.
    AGI_EXPECT(blade(ArtifactKind::Nullifier, crate).nullified == 0u);
    y.tick();
    AGI_EXPECT(matter(y, "element_wood_crate").burning);

    // 2. Ice melted by a zone; the zone nullified. The water is not ice again, the block is not whole again.
    const Vec3 ice = centerOf(y, "element_ice_block_1");
    y.stand({ice.x - 3.0f, 2.45f, ice.z});
    y.rest();
    cast(y, Ability::Fire, ice);
    y.run(2.5f);
    const f32 left  = matter(y, "element_ice_block_1").massFraction;
    const SurfacePatch* pool = waterNear(y, ice, 1.0f);
    AGI_EXPECT(left < 0.98f && pool != nullptr && pool->water > 1.0f && y.active(ManifestationKind::ElementZone) == 1u);
    const f32 poolWater = pool != nullptr ? pool->water : 0.0f;
    AGI_EXPECT(blade(ArtifactKind::Nullifier, arcana.get(arcana.find(me, ManifestationKind::ElementZone))->center).nullified == 1u);
    y.run(3.0f);
    pool = waterNear(y, ice, 1.0f);
    report(std::format("the zone that was melting the ice nullified: {:.0f}% of the block left (was {:.0f}%), puddle {:.1f} kg (was {:.1f}), not frozen",
                       100.0f * matter(y, "element_ice_block_1").massFraction, 100.0f * left, pool != nullptr ? pool->water : 0.0f, poolWater));
    AGI_EXPECT(near(matter(y, "element_ice_block_1").massFraction, left, 0.02f) && pool != nullptr && !pool->frozen() && pool->water > 0.8f * poolWater);

    // 3. The absorber takes a zone's energy, while it fits, and the zone ends; a zone that does not fit goes on.
    y.stand(kElementsYard);
    ElementZoneDesc cold{};
    cold.element = Element::Frost;
    cold.center  = kElementsYard + Vec3{6.0f, 0.8f, -8.0f};
    const ManifestationHandle first = arcana.castElementZone(me, cold);
    AGI_EXPECT(!first.isNull() && elementsOf(y).heatSources().size() == 1u);
    AGI_EXPECT(blade(ArtifactKind::Absorber, cold.center, 5.0f).refused == 1u && arcana.isActive(first));
    const ArtifactOutcome taken = blade(ArtifactKind::Absorber, cold.center, 100.0f);
    AGI_EXPECT(taken.absorbed == 1u && near(taken.energyAbsorbed, arcana.config().zoneEnergy, 1.0e-4f) && !arcana.isActive(first));
    AGI_EXPECT(elementsOf(y).heatSources().empty());

    // 4. A gust: another's is nullified or absorbed by a blade inside its column; one's own is not touched;
    //    nothing reflects it. What it already pushed keeps moving.
    y.press(&PlayerCommands::resetExperiment);
    const CasterId other = y.game.rpg().issueActor();
    WindGustDesc gust{};
    gust.origin    = {42.0f, 2.9f, 37.6f};
    gust.direction = {1.0f, 0.0f, 0.0f};
    const ManifestationHandle mine = arcana.castWindGust(me, gust);
    AGI_EXPECT(!mine.isNull() && blade(ArtifactKind::Nullifier, gust.origin + Vec3{2.0f, 0.0f, 0.0f}).nullified == 0u && arcana.isActive(mine));
    arcana.end(mine, EndReason::Released);
    const ManifestationHandle theirs = arcana.castWindGust(other, gust);
    y.run(0.25f);
    const f32 speed = y.body("element_wind_light").linearVelocity.length();
    AGI_EXPECT(speed > 0.5f && arcana.isActive(theirs) && elementsOf(y).winds().size() == 1u);
    AGI_EXPECT(blade(ArtifactKind::Reflector, gust.origin + Vec3{2.0f, 0.0f, 0.0f}).reflected == 0u && arcana.isActive(theirs));
    AGI_EXPECT(blade(ArtifactKind::Nullifier, gust.origin + Vec3{2.0f, 0.0f, 0.0f}).nullified == 1u && !arcana.isActive(theirs));
    AGI_EXPECT(elementsOf(y).winds().empty());
    y.tick();
    const f32 after = y.body("element_wind_light").linearVelocity.length();
    report(std::format("a gust nullified after 0.25 s: the small crate was moving at {:.2f} m/s and still moves at {:.2f} m/s a tick later (no force any more)",
                       speed, after));
    AGI_EXPECT(after > 0.6f * speed); // the momentum is the crate's now
    y.run(3.0f);
    AGI_EXPECT(y.body("element_wind_light").linearVelocity.length() < 0.2f);
}

// ---------------------------------------------------------------------------
// The RPG core decides what it costs
// ---------------------------------------------------------------------------
void testResistanceImmunityAndEffects() {
    report("\n== RPG: the same physics, different answers ==");
    // The same blaze on a common target and on a fireproof one.
    const auto burn = [](std::string_view name, f32& hottest) {
        Yard y;
        const Vec3 at = centerOf(y, name);
        y.stand({at.x - 3.0f, 2.45f, at.z});
        ElementZoneDesc blaze{};
        blaze.center = at + Vec3{-0.3f, 0.3f, 0.0f};
        y.game.arcana().castElementZone(y.game.playerCaster(), blaze);
        hottest = 0.0f;
        for (int i = 0; i < 120 * 16; ++i) {
            y.tick();
            hottest = std::max(hottest, matter(y, name).temperature);
        }
        return 100.0f - healthOf(y, name);
    };
    f32 hotCommon = 0.0f, hotProof = 0.0f;
    const f32 common    = burn("element_target_1", hotCommon);
    const f32 fireproof = burn("element_target_2", hotProof);
    report(std::format("the same blaze for 4 s: common target up to {:.0f} C, lost {:.1f}; fireproof target up to {:.0f} C, lost {:.1f}", hotCommon,
                       common, hotProof, fireproof));
    AGI_EXPECT(common > 10.0f && near(hotProof, hotCommon, 3.0f));         // heated alike: resistance is not insulation
    AGI_EXPECT(near(fireproof, common * 0.4f, 0.05f * common));           // and hurt 40% as much

    // The same cold on a common target and on one weak to frost; the cold slows.
    const auto chill = [](std::string_view name, f32& slowest) {
        Yard y;
        const Vec3 at = centerOf(y, name);
        y.stand({at.x - 3.0f, 2.45f, at.z + 1.5f});
        ElementZoneDesc cold{};
        cold.element = Element::Frost;
        cold.center  = at + Vec3{-0.3f, 0.3f, 0.0f};
        y.game.arcana().castElementZone(y.game.playerCaster(), cold);
        slowest = 1.0f;
        for (int i = 0; i < 120 * 14; ++i) {
            y.tick();
            slowest = std::min(slowest, y.game.rpg().stat(y.target(name)->combatant, Stat::MoveSpeed));
        }
        AGI_EXPECT(y.game.rpg().stat(y.target(name)->combatant, Stat::MoveSpeed) == 1.0f); // warm again: the effect is gone
        AGI_EXPECT(fixture(y, name).lastDamage.type == DamageType::Frost);
        return 100.0f - healthOf(y, name);
    };
    f32 slowCommon = 1.0f, slowWeak = 1.0f;
    const f32 cold     = chill("element_target_6", slowCommon);
    const f32 coldWeak = chill("element_target_3", slowWeak);
    report(std::format("the same cold for 4 s: common target lost {:.1f} (speed down to x{:.2f}); weak to frost lost {:.1f}", cold, slowCommon, coldWeak));
    AGI_EXPECT(cold > 5.0f && near(coldWeak, cold * 1.5f, 0.08f * cold) && slowCommon < 0.8f && slowCommon >= 0.5f);

    // A dummy of wood: it catches, and its own fire goes on hurting it after the magic.
    {
        Yard y;
        const Vec3 at = centerOf(y, "element_target_5");
        y.stand({at.x - 3.0f, 2.45f, at.z});
        cast(y, Ability::Fire, at + Vec3{0.0f, 0.3f, 0.0f});
        y.run(6.0f);
        AGI_EXPECT(matter(y, "element_target_5").burning && elemental(y) == 0u);
        const f32 atEnd = healthOf(y, "element_target_5");
        y.run(6.0f);
        report(std::format("the wooden dummy: {:.1f}/100 when the magic ended, {:.1f}/100 six seconds later, burning by itself ({})", atEnd,
                           healthOf(y, "element_target_5"), fixture(y, "element_target_5").alive ? "alive" : "defeated"));
        AGI_EXPECT(healthOf(y, "element_target_5") < atEnd);
        // The fire is the player's doing: lit by the player's magic.
        AGI_EXPECT(fixture(y, "element_target_5").lastDamage.instigator == y.game.player());
        // Dry wood passes no charge: a pulse into it stays in it.
        Yard dry;
        Gathered pulse;
        const Vec3 dummy = centerOf(dry, "element_target_5");
        dry.stand({dummy.x - 3.0f, 2.45f, dummy.z});
        cast(dry, Ability::Lightning, dummy + Vec3{0.0f, 0.3f, 0.0f});
        runGathering(dry, 1.0f, pulse);
        AGI_EXPECT(pulse.hits.size() == 1u && near(100.0f - healthOf(dry, "element_target_5"), 25.0f, 2.5f));
    }

    // Cold on the player: slower, by an effect that is a consequence and not magic.
    {
        Yard y;
        y.stand(kElementsYard);
        ElementZoneDesc coldZone{};
        coldZone.element = Element::Frost;
        coldZone.center  = y.character->center();
        y.game.arcana().castElementZone(y.game.rpg().issueActor(), coldZone);
        y.run(3.0f);
        const f32 slowed = y.character->modifiers().speedScale;
        AGI_EXPECT(slowed < 0.8f && vital(y, Resource::Health) < 100.0f && y.game.lastTaken().type == DamageType::Frost);
        // The nullifying blade raised in guard strips what is magical on its wielder: the chill is not.
        y.select(Sword::Nullifier);
        PlayerCommands guard{};
        guard.guardHeld = true;
        y.run(0.2f, guard);
        report(std::format("the player 3 s inside a cold: speed x{:.2f}, health {:.1f}; the nullifier in guard leaves the chill (x{:.2f})", slowed,
                           vital(y, Resource::Health), y.character->modifiers().speedScale));
        AGI_EXPECT(y.character->modifiers().speedScale < 0.9f);
        y.character->teleport(kByTheCrates);
        y.run(10.0f);
        AGI_EXPECT(y.character->modifiers().speedScale == 1.0f);
    }

    // The caster's power is in the manifestation, once.
    {
        Yard y;
        y.press(&PlayerCommands::benchNextBuild);
        y.press(&PlayerCommands::benchNextBuild); // the arcane set of attributes
        const f32 power = y.game.rpg().stat(y.game.player(), Stat::ArcanePower);
        y.stand(kElementsYard);
        cast(y, Ability::Fire, kElementsYard + Vec3{8.0f, 6.0f, 0.0f});
        const Manifestation* bolt = y.game.arcana().get(y.game.arcana().find(y.game.playerCaster(), ManifestationKind::ElementBolt));
        AGI_EXPECT(power > 1.1f && bolt != nullptr && bolt->intensity == power && bolt->castIntensity == power);
    }
}

// ---------------------------------------------------------------------------
void testLifecycle() {
    report("\n== Removal, reset, reload ==");
    Yard y;
    // Set things going: a fire, a melting block, a frozen puddle, a wet target, a gust, a pulse.
    const Vec3 crate = centerOf(y, "element_pile_2");
    y.stand({crate.x - 3.0f, 2.45f, crate.z});
    cast(y, Ability::Fire, crate);
    y.run(6.0f);
    y.rest();
    const Vec3 ice = centerOf(y, "element_ice_block_1");
    y.stand({ice.x - 3.0f, 2.45f, ice.z});
    cast(y, Ability::Fire, ice);
    y.run(5.0f);
    y.rest();
    y.stand({42.6f, 2.45f, 32.0f});
    cast(y, Ability::Frost, {46.0f, 2.41f, 32.0f});
    y.run(1.0f);
    cast(y, Ability::Water, centerOf(y, "element_target_6") + Vec3{0.0f, 0.4f, 0.0f});
    y.run(0.5f);
    cast(y, Ability::Wind, {46.0f, 2.7f, 32.0f});
    y.run(0.2f);
    const elements::ElementStats before = elementsOf(y).stats();
    report(std::format("in the middle of it: {} active states, {} alight, {} puddles ({} frozen), {} sources, {} winds, {} manifestations", before.activeObjects,
                       before.burning, before.patches, before.frozenPatches, before.heatSources, before.winds, y.game.arcana().count()));
    AGI_EXPECT(before.burning >= 1u && before.activeObjects > 3u && before.patches > 3u && matter(y, "element_ice_block_1").massFraction < 1.0f);

    // A burning body removed from the world: its state goes with it, nothing dangles.
    const BodyHandle burning = y.find("element_pile_2");
    AGI_EXPECT(matter(y, "element_pile_2").burning);
    y.world.removeBody(burning);
    y.run(0.5f);
    AGI_EXPECT(elementsOf(y).objectOf(burning).isNull() && !elementsOf(y).inspect(burning).known);
    AGI_EXPECT(elementsOf(y).stats().burning == before.burning - 1u || elementsOf(y).stats().burning >= 1u); // its neighbours may have caught since

    // Reset: matter at rest, the scene's water as placed, the block whole and where it was.
    const usize bodies = y.world.bodyCount();
    y.press(&PlayerCommands::resetExperiment);
    const ElementWorld& e = elementsOf(y);
    AGI_EXPECT(e.stats().burning == 0u && e.heatSources().empty() && e.winds().empty() && elemental(y) == 0u);
    AGI_EXPECT(e.patches().size() == 3u && e.objects().size() == y.game.rpg().count() && boundObjects(y) == y.game.rpg().count());
    AGI_EXPECT(matter(y, "element_ice_block_1").massFraction == 1.0f && near(y.body("element_ice_block_1").position, ice, 0.05f));
    AGI_EXPECT(!matter(y, "element_pile_1").burning && !matter(y, "element_pile_1").charred && !matter(y, "element_pile_1").tracked);
    for (const ElementObject& object : e.objects()) {
        AGI_EXPECT(!object.has(elements::kObjectActive) && object.water == 0.0f && !object.burning());
    }
    y.run(0.5f);
    AGI_EXPECT(e.stats().frozenPatches == 1u && e.stats().activeObjects == 1u && idleActive(y) == 1u);
    AGI_EXPECT(y.world.bodyCount() <= bodies); // no slab was left behind (the thawed puddle's is gone, the rink's is back)
    AGI_EXPECT(healthOf(y, "element_target_6") == 100.0f && vital(y, Resource::Health) == 100.0f);

    // Reload: the whole world again. Nothing of the old one is referred to.
    cast(y, Ability::Fire, centerOf(y, "element_target_6"));
    y.run(1.0f);
    y.load();
    y.run(0.5f);
    AGI_EXPECT(idleActive(y) == 1u && elementsOf(y).stats().burning == 0u && elementsOf(y).heatSources().empty());
    AGI_EXPECT(elementsOf(y).patches().size() == 3u && boundObjects(y) == y.game.rpg().count());
    AGI_EXPECT(elemental(y) == 0u && !y.find("element_pile_2").isNull() && !matter(y, "element_pile_2").tracked);
    AGI_EXPECT(elementsOf(y).get(y.game.playerMatter()) != nullptr);
    // And it all still works after the reload.
    y.stand({crate.x - 3.0f, 2.45f, crate.z});
    cast(y, Ability::Fire, centerOf(y, "element_pile_2"));
    y.run(5.0f);
    AGI_EXPECT(matter(y, "element_pile_2").burning);
}

// ---------------------------------------------------------------------------
void testIdleTicksAllocateNothing() {
    report("\n== Idle and busy ticks ==");
    Yard y;
    y.stand(kElementsYard);
    y.run(3.0f);
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    y.run(20.0f);
    const CpuMemoryDelta idle = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("2400 idle ticks in the Elements yard: {} allocations{}", idle.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(idle.allocations == 0u);
    }
}

void bench() {
    Yard y;
    y.stand(kElementsYard);
    y.run(3.0f);
    const auto timeTicks = [&](int ticks, f64& elementsUs) {
        elementsUs    = 0.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < ticks; ++i) {
            y.game.tick({}, y.aim(), *y.character, y.dt);
            elementsUs += static_cast<f64>(elementsOf(y).stats().updateMicros);
            y.character->update({}, y.dt);
            y.world.stepFixed(y.dt);
        }
        elementsUs /= ticks;
        return std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count() / ticks;
    };
    f64 elementsIdle = 0.0;
    const f64 idle   = timeTicks(24000, elementsIdle);
    std::cout << std::format("elements village bench: idle tick (game + character + physics) {:.2f} us, of which ElementWorld::update {:.3f} us ({} records, {} puddles, 0 active)\n",
                             idle, elementsIdle, elementsOf(y).objects().size(), elementsOf(y).patches().size());
    // Busy: the pile alight, a block melting, a frozen puddle, pulses and gusts.
    const Vec3 crate = centerOf(y, "element_pile_2");
    y.stand({crate.x - 3.0f, 2.45f, crate.z});
    cast(y, Ability::Fire, crate);
    y.run(12.0f);
    f64 elementsBusy = 0.0;
    u32 active = 0, burning = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const int ticks = 2400;
    for (int i = 0; i < ticks; ++i) {
        if ((i % 240) == 0) {
            y.rest();
            cast(y, (i / 240) % 2 == 0 ? Ability::Lightning : Ability::Wind, crate);
        }
        y.tick();
        elementsBusy += static_cast<f64>(elementsOf(y).stats().updateMicros);
        active  = std::max(active, elementsOf(y).stats().activeObjects);
        burning = std::max(burning, elementsOf(y).stats().burning);
    }
    const f64 busy = std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count() / ticks;
    std::cout << std::format("elements village bench: busy tick (pile alight, pulses and gusts) {:.2f} us, of which ElementWorld::update {:.2f} us (peak {} active, {} alight)\n",
                             busy, elementsBusy / ticks, active, burning);
}

} // namespace

int main(int argc, char** argv) {
    bool runBench = false;
    std::string only; // --only NAME: one group (yard, A, B, C, D, E, swords, matter, rpg, lifecycle, idle)
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        } else if (std::strcmp(argv[i], "--bench") == 0) {
            runBench = true;
        } else if (std::strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            only = argv[++i];
        }
    }
    if (runBench) {
        bench();
        return 0;
    }
    struct Test {
        const char* name;
        void (*run)();
    };
    const Test tests[] = {{"yard", testYardAsMatter},        {"A", testFireIceWaterLightning},     {"B", testWetFrozenSlipperyThawed},
                          {"C", testOneFireThreeMaterials},  {"D", testGust},                      {"E", testCombinedAndNoDuplicates},
                          {"swords", testSwordsOnBolts},     {"matter", testSwordsLeaveMatterAlone}, {"rpg", testResistanceImmunityAndEffects},
                          {"lifecycle", testLifecycle},      {"idle", testIdleTicksAllocateNothing}};
    for (const Test& test : tests) {
        if (only.empty() || only == test.name) {
            test.run();
        }
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " elements village test failure(s)\n";
        return 1;
    }
    std::cout << "All elements village tests passed.\n";
    return 0;
}
