// v0.6.1 RPG Core tests: agi::rpg::RpgWorld, the rules every combatant is
// under, exercised through the calls the game makes.
//
//   identity    actor numbers never reused, handles of destroyed combatants,
//               body links (several bodies, one combatant)
//   attributes  fundamental, effective and derived values, limits, extremes
//   resources   spending (all or nothing), draining, restoring, limits,
//               invalid numbers, a changed maximum
//   recovery    the same amount at 30 to 240 Hz and with uneven ticks
//   effects     replace, refresh, stack, expiry, removal, dispel, reset,
//               no drift, a full store
//   damage      armour, resistance, vulnerability, explicit immunity, zero,
//               several components, power applied once, absurd numbers
//   guard       stamina price, a guard that cannot pay for all of it
//   hits        one hit is one damage: the identity of a hit
//   death       dies once, the dead neither act nor recover, attribution
//   steady      no allocation per tick
//
// `--report` prints the measurements the assertions are made on.

#include "agi/Engine.hpp"

#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>

namespace {

using namespace agi;
using namespace agi::rpg;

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

bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) <= eps; }

constexpr f32 kNaN = std::numeric_limits<f32>::quiet_NaN();
constexpr f32 kInf = std::numeric_limits<f32>::infinity();

[[nodiscard]] DamageRequest hit(CombatantHandle target, DamageType type, f32 amount, DamageCause cause = DamageCause::Manifestation) {
    DamageRequest request{};
    request.target = target;
    request.cause  = cause;
    request.add(type, amount);
    return request;
}

[[nodiscard]] EffectDesc effect(CombatantHandle target, u32 group, Stat stat, ModifierOp op, f32 magnitude, f32 duration,
                                StackRule rule = StackRule::Replace, u8 flags = 0) {
    EffectDesc desc{};
    desc.target    = target;
    desc.group     = group;
    desc.stat      = stat;
    desc.op        = op;
    desc.magnitude = magnitude;
    desc.duration  = duration;
    desc.rule      = rule;
    desc.flags     = flags;
    return desc;
}

void run(RpgWorld& world, f32 seconds, f32 dt) {
    const int ticks = static_cast<int>(std::lround(seconds / dt));
    for (int i = 0; i < ticks; ++i) {
        world.update(dt);
    }
}

// ---------------------------------------------------------------------------
void testIdentity() {
    RpgWorld world;
    const CombatantHandle a = world.create();
    const CombatantHandle b = world.create();
    const ActorId actorA    = world.actorOf(a);
    const ActorId actorB    = world.actorOf(b);
    AGI_EXPECT(actorA != kNoActor && actorB != kNoActor && actorA != actorB);
    AGI_EXPECT(world.findByActor(actorA) == a && world.findByActor(actorB) == b && world.findByActor(kNoActor).isNull());
    const ActorId fixture = world.issueActor(); // something that acts without being a combatant
    AGI_EXPECT(fixture != actorA && fixture != actorB && world.findByActor(fixture).isNull());

    // Two bodies, one combatant; a body nobody is linked to is nobody.
    const BodyHandle body1{3u, 1u};
    const BodyHandle body2{9u, 5u};
    AGI_EXPECT(world.linkBody(a, body1) && world.linkBody(a, body2) && !world.linkBody(a, BodyHandle{}));
    AGI_EXPECT(world.combatantOfBody(body1) == a && world.combatantOfBody(body2) == a);
    AGI_EXPECT(world.combatantOfBody(BodyHandle{3u, 3u}).isNull()); // the same slot, another body
    AGI_EXPECT(world.combatantOfBody(BodyHandle{4u, 1u}).isNull());

    // Destroyed: the handle, the number and the links resolve to nothing, and
    // whoever takes the slot is not mistaken for it.
    AGI_EXPECT(world.destroy(a) && !world.destroy(a));
    const CombatantHandle c = world.create();
    AGI_EXPECT(c.index == a.index && c != a);              // the slot was reused
    AGI_EXPECT(!world.exists(a) && world.get(a) == nullptr && !world.isAlive(a));
    AGI_EXPECT(world.findByActor(actorA).isNull());        // an old number is nobody
    AGI_EXPECT(world.actorOf(c) != actorA && world.actorOf(c) != actorB && world.actorOf(c) != fixture);
    AGI_EXPECT(world.combatantOfBody(body1).isNull() && world.combatantOfBody(body2).isNull());

    // An attack aimed at the one that is gone does not land on the newcomer.
    const f32 before          = world.resource(c, Resource::Health);
    const DamageResult missed = world.applyDamage(hit(a, DamageType::Arcane, 30.0f));
    AGI_EXPECT(missed.status == DamageStatus::InvalidTarget && missed.applied == 0.0f);
    AGI_EXPECT(world.resource(c, Resource::Health) == before);
    AGI_EXPECT(!world.spend(a, Resource::Mana, 1.0f) && world.restore(a, Resource::Health, 5.0f) == 0.0f);
    AGI_EXPECT(world.addEffect(effect(a, 1u, Stat::Armor, ModifierOp::Flat, 10.0f, 5.0f)).isNull());
    // Its handle as instigator: the hit still lands, attributed to nobody.
    DamageRequest orphan = hit(c, DamageType::Arcane, 10.0f);
    orphan.instigator    = a;
    orphan.origin        = a;
    AGI_EXPECT(world.applyDamage(orphan).status == DamageStatus::Applied);
    AGI_EXPECT(!world.exists(world.get(c)->lastDamage.instigator));

    // clear() forgets everybody but not the numbers already issued.
    world.clear();
    AGI_EXPECT(world.count() == 0u && !world.exists(b) && !world.exists(c));
    const CombatantHandle d = world.create();
    AGI_EXPECT(world.actorOf(d) > fixture && world.actorOf(d) > actorB); // numbers only go up
    AGI_EXPECT(world.findByActor(actorB).isNull());

    // A description with a number that is not one is refused.
    CombatantDesc bad{};
    bad.base[static_cast<usize>(Stat::Constitution)] = kNaN;
    AGI_EXPECT(world.create(bad).isNull() && world.count() == 1u);
}

// ---------------------------------------------------------------------------
void testAttributes() {
    RpgWorld world;
    const RpgConfig& cfg    = world.config();
    const CombatantHandle h = world.create();

    // At the reference: 100 of each resource, powers of exactly 1.
    AGI_EXPECT(world.stat(h, Stat::MaxHealth) == 100.0f && world.stat(h, Stat::MaxMana) == 100.0f && world.stat(h, Stat::MaxStamina) == 100.0f);
    AGI_EXPECT(world.stat(h, Stat::PhysicalPower) == 1.0f && world.stat(h, Stat::ArcanePower) == 1.0f && world.stat(h, Stat::SustainCost) == 1.0f);
    AGI_EXPECT(world.stat(h, Stat::MoveSpeed) == 1.0f && world.stat(h, Stat::JumpHeight) == 1.0f && world.stat(h, Stat::Armor) == 0.0f);
    AGI_EXPECT(near(world.stat(h, Stat::StaminaRegen), 20.0f, 1.0e-5f) && near(world.stat(h, Stat::ManaRegen), 5.0f, 1.0e-5f) &&
               near(world.stat(h, Stat::HealthRegen), 1.0f, 1.0e-5f));
    AGI_EXPECT(world.resource(h, Resource::Health) == 100.0f && world.resource(h, Resource::Mana) == 100.0f);

    // Each attribute moves what it is said to move, and only that.
    AGI_EXPECT(world.setBase(h, Stat::Strength, 20.0f));
    AGI_EXPECT(near(world.stat(h, Stat::PhysicalPower), 1.0f + cfg.powerPerStrength * 10.0f, 1.0e-5f) && world.stat(h, Stat::ArcanePower) == 1.0f);
    AGI_EXPECT(world.setBase(h, Stat::Vigor, 15.0f));
    AGI_EXPECT(near(world.stat(h, Stat::MaxStamina), 130.0f, 1.0e-4f) && near(world.stat(h, Stat::StaminaRegen), 25.0f, 1.0e-4f));
    AGI_EXPECT(world.setBase(h, Stat::Constitution, 20.0f));
    AGI_EXPECT(near(world.stat(h, Stat::MaxHealth), 160.0f, 1.0e-4f));
    AGI_EXPECT(world.resource(h, Resource::Health) == 100.0f); // a larger maximum heals nothing
    AGI_EXPECT(world.setBase(h, Stat::Intelligence, 5.0f));
    AGI_EXPECT(near(world.stat(h, Stat::MaxMana), 70.0f, 1.0e-4f) && near(world.stat(h, Stat::ArcanePower), 0.85f, 1.0e-5f));
    AGI_EXPECT(world.resource(h, Resource::Mana) == 70.0f);    // a smaller one clamps what was there
    AGI_EXPECT(world.setBase(h, Stat::Will, 20.0f));
    AGI_EXPECT(near(world.stat(h, Stat::ManaRegen), 8.0f, 1.0e-5f) && near(world.stat(h, Stat::SustainCost), 0.8f, 1.0e-5f));

    // Declared candidates: no rule reads them, so nothing else changes.
    const Combatant before = *world.get(h);
    AGI_EXPECT(world.setBase(h, Stat::Dexterity, 90.0f) && world.setBase(h, Stat::Perception, 1.0f));
    for (usize i = kAttributeCount; i < kStatCount; ++i) {
        AGI_EXPECT(world.get(h)->stats[i] == before.stats[i]);
    }

    // Limits and the extremes of the domain: always finite, always inside.
    AGI_EXPECT(!world.setBase(h, Stat::Strength, kNaN) && !world.setBase(h, Stat::Strength, kInf));
    AGI_EXPECT(world.stat(h, Stat::Strength) == 20.0f);
    AGI_EXPECT(world.setBase(h, Stat::Strength, 1.0e30f) && world.stat(h, Stat::Strength) == kMaxAttribute);
    AGI_EXPECT(world.stat(h, Stat::PhysicalPower) == 1.0f + cfg.powerPerStrength * 90.0f); // 3.7: below the cap of 4
    AGI_EXPECT(world.setBase(h, Stat::Strength, -5.0f) && world.stat(h, Stat::Strength) == 0.0f);
    AGI_EXPECT(near(world.stat(h, Stat::PhysicalPower), 0.7f, 1.0e-5f));
    for (usize a = 0; a < kAttributeCount; ++a) {
        world.setBase(h, static_cast<Stat>(a), 0.0f);
    }
    AGI_EXPECT(world.stat(h, Stat::MaxHealth) == cfg.healthBase && near(world.stat(h, Stat::SustainCost), 1.2f, 1.0e-5f));
    for (usize a = 0; a < kAttributeCount; ++a) {
        world.setBase(h, static_cast<Stat>(a), kMaxAttribute);
    }
    AGI_EXPECT(world.stat(h, Stat::MaxHealth) == 640.0f && world.stat(h, Stat::SustainCost) == 0.4f); // the floor of the sustain cost
    for (usize i = 0; i < kStatCount; ++i) {
        AGI_EXPECT(std::isfinite(world.get(h)->stats[i]));
    }

    // What a combatant innately has adds to the formula.
    CombatantDesc stone{};
    stone.base[static_cast<usize>(Stat::Armor)]        = 100.0f;
    stone.base[static_cast<usize>(Stat::HealthRegen)]  = -1.0f; // it does not mend itself
    stone.base[static_cast<usize>(Stat::ResistArcane)] = 0.25f;
    const CombatantHandle s = world.create(stone);
    AGI_EXPECT(world.stat(s, Stat::Armor) == 100.0f && world.stat(s, Stat::HealthRegen) == 0.0f && world.stat(s, Stat::ResistArcane) == 0.25f);
}

// ---------------------------------------------------------------------------
void testResources() {
    RpgWorld world;
    const CombatantHandle h = world.create();

    // All or nothing.
    AGI_EXPECT(world.canSpend(h, Resource::Stamina, 100.0f) && !world.canSpend(h, Resource::Stamina, 100.001f));
    AGI_EXPECT(world.spend(h, Resource::Stamina, 30.0f) && world.resource(h, Resource::Stamina) == 70.0f);
    AGI_EXPECT(!world.spend(h, Resource::Stamina, 70.5f) && world.resource(h, Resource::Stamina) == 70.0f); // refused: untouched
    AGI_EXPECT(world.spend(h, Resource::Stamina, 70.0f) && world.resource(h, Resource::Stamina) == 0.0f);
    AGI_EXPECT(!world.spend(h, Resource::Stamina, 0.001f) && world.spend(h, Resource::Stamina, 0.0f));

    // Health is not a currency: it is taken by damage only, so that reaching
    // zero is always a death and never a balance.
    AGI_EXPECT(!world.canSpend(h, Resource::Health, 10.0f) && !world.spend(h, Resource::Health, 10.0f) &&
               world.drain(h, Resource::Health, 10.0f) == 0.0f && world.resource(h, Resource::Health) == 100.0f);

    // Draining takes what there is and says how much.
    AGI_EXPECT(world.drain(h, Resource::Mana, 40.0f) == 40.0f && world.resource(h, Resource::Mana) == 60.0f);
    AGI_EXPECT(world.drain(h, Resource::Mana, 100.0f) == 60.0f && world.resource(h, Resource::Mana) == 0.0f);
    AGI_EXPECT(world.drain(h, Resource::Mana, 5.0f) == 0.0f && world.resource(h, Resource::Mana) == 0.0f);

    // Restoring stops at the maximum.
    AGI_EXPECT(world.restore(h, Resource::Mana, 30.0f) == 30.0f);
    AGI_EXPECT(world.restore(h, Resource::Mana, 1000.0f) == 70.0f && world.resource(h, Resource::Mana) == 100.0f);
    AGI_EXPECT(world.restore(h, Resource::Mana, 5.0f) == 0.0f);

    // Numbers that are not amounts change nothing.
    const Combatant before = *world.get(h);
    for (const f32 bad : {kNaN, kInf, -kInf, -1.0f}) {
        AGI_EXPECT(!world.canSpend(h, Resource::Health, bad) && !world.spend(h, Resource::Health, bad));
        AGI_EXPECT(world.drain(h, Resource::Health, bad) == 0.0f && world.restore(h, Resource::Stamina, bad) == 0.0f);
    }
    for (usize r = 0; r < kResourceCount; ++r) {
        AGI_EXPECT(world.get(h)->current[r] == before.current[r]);
    }

    // A long, arbitrary sequence of operations never leaves the limits.
    u32 seed  = 0x1234567u;
    auto next = [&seed]() {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<f32>((seed >> 8u) & 0xFFFFu) / 65535.0f;
    };
    bool inside = true;
    for (int i = 0; i < 20000; ++i) {
        const Resource r = static_cast<Resource>(static_cast<u32>(next() * 2.999f));
        const f32 amount = next() * 180.0f - 20.0f; // sometimes negative, sometimes more than there is
        switch (static_cast<u32>(next() * 3.999f)) {
            case 0: world.spend(h, r, amount); break;
            case 1: world.drain(h, r, amount); break;
            case 2: world.restore(h, r, amount); break;
            default: world.update(next() * 0.05f); break;
        }
        const f32 value = world.resource(h, r);
        inside = inside && std::isfinite(value) && value >= 0.0f && value <= world.resourceMax(h, r);
    }
    AGI_EXPECT(inside);

    // A maximum lowered and raised by an effect: clamped, then not given back.
    RpgWorld other;
    const CombatantHandle c = other.create();
    AGI_EXPECT(!other.addEffect(effect(c, 7u, Stat::MaxMana, ModifierOp::Flat, -60.0f, 0.0f)).isNull());
    AGI_EXPECT(other.resourceMax(c, Resource::Mana) == 40.0f && other.resource(c, Resource::Mana) == 40.0f);
    AGI_EXPECT(other.removeEffects(c, 7u) == 1u);
    AGI_EXPECT(other.resourceMax(c, Resource::Mana) == 100.0f && other.resource(c, Resource::Mana) == 40.0f);
}

// ---------------------------------------------------------------------------
void testRecoveryIsTickIndependent() {
    // 60 stamina spent, then 2.5 s: the delay (0.8 s) and 1.7 s at 20/s give 34.
    // (0.7 s and 1.8 s are whole numbers of ticks at every rate tried.)
    const f32 rates[] = {30.0f, 60.0f, 120.0f, 240.0f};
    f32 lowest = 1.0e9f, highest = -1.0e9f;
    for (const f32 hz : rates) {
        RpgWorld world;
        const CombatantHandle h = world.create();
        world.spend(h, Resource::Stamina, 60.0f);
        run(world, 0.7f, 1.0f / hz);
        AGI_EXPECT(world.resource(h, Resource::Stamina) == 40.0f); // still waiting
        run(world, 1.8f, 1.0f / hz);
        const f32 value = world.resource(h, Resource::Stamina);
        lowest  = std::min(lowest, value);
        highest = std::max(highest, value);
        report(std::format("recovery at {:>3.0f} Hz: stamina {:.4f} after 2.5 s", hz, value));
    }
    AGI_EXPECT(near(lowest, 74.0f, 0.02f) && near(highest, 74.0f, 0.02f));

    // Uneven ticks (a stuttering frame rate drives the same fixed ticks, but
    // the rule itself does not care): same total, same amount.
    RpgWorld world;
    const CombatantHandle h = world.create();
    world.spend(h, Resource::Stamina, 60.0f);
    const f32 steps[] = {0.013f, 0.1f, 0.004f, 0.031f, 0.0667f, 0.002f};
    f32 elapsed = 0.0f;
    for (usize i = 0; elapsed < 2.5f - 1.0e-4f; ++i) {
        const f32 dt = std::min(steps[i % 6u], 2.5f - elapsed);
        world.update(dt);
        elapsed += dt;
    }
    report(std::format("recovery with uneven ticks: stamina {:.4f}", world.resource(h, Resource::Stamina)));
    AGI_EXPECT(near(world.resource(h, Resource::Stamina), 74.0f, 0.02f));

    // Spending again restarts the wait; draining every tick holds it.
    world.spend(h, Resource::Stamina, 10.0f);
    const f32 held = world.resource(h, Resource::Stamina);
    for (int i = 0; i < 240; ++i) {
        world.drain(h, Resource::Mana, 0.01f);
        world.update(1.0f / 120.0f);
    }
    AGI_EXPECT(near(world.resource(h, Resource::Mana), 100.0f - 2.4f, 1.0e-3f)); // a sustained cost never lets it start
    AGI_EXPECT(world.resource(h, Resource::Stamina) > held);                     // the other resource is on its own clock

    // Recovery fills to the maximum and stops there; invalid ticks do nothing.
    run(world, 60.0f, 1.0f / 30.0f);
    AGI_EXPECT(world.resource(h, Resource::Stamina) == 100.0f && world.resource(h, Resource::Mana) == 100.0f);
    world.spend(h, Resource::Stamina, 50.0f);
    for (const f32 bad : {0.0f, -1.0f, kNaN, kInf}) {
        world.update(bad);
    }
    AGI_EXPECT(world.resource(h, Resource::Stamina) == 50.0f);
}

// ---------------------------------------------------------------------------
void testEffects() {
    RpgWorld world;
    const CombatantHandle h   = world.create();
    const Combatant pristine  = *world.get(h);
    constexpr u32 kStrengthUp = 11u, kWard = 12u, kHaste = 13u;

    // Flat and percent on the same stat: (base + flat) * (1 + sum of percents).
    AGI_EXPECT(!world.addEffect(effect(h, kStrengthUp, Stat::Strength, ModifierOp::Flat, 5.0f, 10.0f)).isNull());
    AGI_EXPECT(world.stat(h, Stat::Strength) == 15.0f && world.get(h)->base[0] == 10.0f); // the fundamental value is untouched
    AGI_EXPECT(near(world.stat(h, Stat::PhysicalPower), 1.15f, 1.0e-5f));                  // and what derives from it follows
    AGI_EXPECT(!world.addEffect(effect(h, kHaste, Stat::MoveSpeed, ModifierOp::Percent, 0.35f, 10.0f)).isNull());
    AGI_EXPECT(!world.addEffect(effect(h, kHaste + 100u, Stat::MoveSpeed, ModifierOp::Percent, 0.25f, 10.0f)).isNull());
    AGI_EXPECT(near(world.stat(h, Stat::MoveSpeed), 1.6f, 1.0e-5f)); // 1 + 0.35 + 0.25, not 1.35 * 1.25

    // Replace: the same effect again takes its place.
    const EffectHandle first = world.addEffect(effect(h, kWard, Stat::ResistArcane, ModifierOp::Flat, 0.3f, 4.0f));
    const EffectHandle again = world.addEffect(effect(h, kWard, Stat::ResistArcane, ModifierOp::Flat, 0.5f, 8.0f));
    AGI_EXPECT(first == again && world.stat(h, Stat::ResistArcane) == 0.5f && near(world.effectRemaining(h, kWard), 8.0f, 0.0f));
    // Refresh: magnitude kept, duration started again.
    run(world, 3.0f, 0.1f);
    AGI_EXPECT(near(world.effectRemaining(h, kWard), 5.0f, 1.0e-3f));
    AGI_EXPECT(world.addEffect(effect(h, kWard, Stat::ResistArcane, ModifierOp::Flat, 0.1f, 8.0f, StackRule::Refresh)) == first);
    AGI_EXPECT(world.stat(h, Stat::ResistArcane) == 0.5f && near(world.effectRemaining(h, kWard), 8.0f, 0.0f));
    // Stack: up to maxStacks instances; one more refreshes the oldest.
    EffectDesc bleed  = effect(h, 20u, Stat::HealthRegen, ModifierOp::Flat, -0.25f, 6.0f, StackRule::Stack);
    bleed.maxStacks   = 3;
    const usize count = world.effectCount();
    for (int i = 0; i < 5; ++i) {
        AGI_EXPECT(!world.addEffect(bleed).isNull());
    }
    AGI_EXPECT(world.effectCount() == count + 3u && near(world.stat(h, Stat::HealthRegen), 0.25f, 1.0e-5f));

    // Expiry: at the same simulated time whatever the tick, and the value is
    // back to exactly what it was.
    for (const f32 hz : {30.0f, 120.0f, 240.0f}) {
        RpgWorld w;
        const CombatantHandle c = w.create();
        w.addEffect(effect(c, kStrengthUp, Stat::Strength, ModifierOp::Flat, 8.0f, 2.0f));
        run(w, 1.9f, 1.0f / hz);
        AGI_EXPECT(w.stat(c, Stat::Strength) == 18.0f && w.hasEffect(c, kStrengthUp));
        run(w, 0.2f, 1.0f / hz);
        AGI_EXPECT(w.stat(c, Stat::Strength) == 10.0f && !w.hasEffect(c, kStrengthUp) && w.effectCount() == 0u);
    }

    // Dispel ends what is magical and nothing else.
    world.addEffect(effect(h, 30u, Stat::Armor, ModifierOp::Flat, 60.0f, 0.0f, StackRule::Replace, kEffectMagical));
    world.addEffect(effect(h, 31u, Stat::Armor, ModifierOp::Flat, 15.0f, 0.0f)); // a plain one
    AGI_EXPECT(world.stat(h, Stat::Armor) == 75.0f);
    AGI_EXPECT(world.dispel(h) == 1u && world.stat(h, Stat::Armor) == 15.0f && world.dispel(h) == 0u);
    AGI_EXPECT(near(world.effectRemaining(h, 31u), 1.0e9f, 0.0f) && world.effectRemaining(h, 30u) == 0.0f);

    // Removal by group and by handle; reset removes everything.
    AGI_EXPECT(world.removeEffects(h, 31u) == 1u && world.stat(h, Stat::Armor) == 0.0f && world.removeEffects(h, 31u) == 0u);
    AGI_EXPECT(world.removeEffect(first) && !world.removeEffect(first) && world.stat(h, Stat::ResistArcane) == 0.0f);
    AGI_EXPECT(world.reset(h) && world.effectCount() == 0u);
    for (usize i = 0; i < kStatCount; ++i) {
        AGI_EXPECT(world.get(h)->stats[i] == pristine.stats[i]);
    }

    // No drift: ten thousand applications and removals, by expiry and by hand,
    // leave every effective value bit for bit where it started.
    for (int i = 0; i < 10000; ++i) {
        world.addEffect(effect(h, kHaste, Stat::MoveSpeed, ModifierOp::Percent, 0.35f, 0.05f));
        world.addEffect(effect(h, kHaste, Stat::JumpHeight, ModifierOp::Percent, 0.6f, 0.05f));
        world.addEffect(effect(h, kHaste, Stat::PhysicalPower, ModifierOp::Percent, 0.8f, 0.05f));
        world.addEffect(effect(h, kStrengthUp, Stat::Constitution, ModifierOp::Flat, 3.3f, 0.0f));
        if ((i & 1) == 0) {
            world.removeEffects(h, kHaste);
        } else {
            world.update(0.06f);
        }
        world.removeEffects(h, kStrengthUp);
    }
    bool same = world.effectCount() == 0u;
    for (usize i = 0; i < kStatCount; ++i) {
        same = same && world.get(h)->stats[i] == pristine.stats[i];
    }
    AGI_EXPECT(same);

    // Refusals leave everything as it was.
    const usize countBefore = world.effectCount();
    AGI_EXPECT(world.addEffect(effect(h, 0u, Stat::Armor, ModifierOp::Flat, 5.0f, 1.0f)).isNull());       // no identity
    AGI_EXPECT(world.addEffect(effect(h, 1u, Stat::Armor, ModifierOp::Flat, kNaN, 1.0f)).isNull());
    AGI_EXPECT(world.addEffect(effect(h, 1u, Stat::Armor, ModifierOp::Flat, 5.0f, kInf)).isNull());
    AGI_EXPECT(world.addEffect(effect(CombatantHandle{}, 1u, Stat::Armor, ModifierOp::Flat, 5.0f, 1.0f)).isNull());
    AGI_EXPECT(world.effectCount() == countBefore && world.stat(h, Stat::Armor) == 0.0f);

    // Absurd magnitudes stay inside the limits of the stat.
    world.addEffect(effect(h, 40u, Stat::ResistFire, ModifierOp::Flat, 1.0e30f, 0.0f));
    world.addEffect(effect(h, 41u, Stat::MaxHealth, ModifierOp::Percent, -50.0f, 0.0f));
    world.addEffect(effect(h, 42u, Stat::PhysicalPower, ModifierOp::Percent, 1.0e30f, 0.0f));
    AGI_EXPECT(world.stat(h, Stat::ResistFire) == 1.0f && world.stat(h, Stat::MaxHealth) == 1.0f && world.stat(h, Stat::PhysicalPower) == 4.0f);
    AGI_EXPECT(world.resource(h, Resource::Health) == 1.0f);
    world.reset(h);

    // A full store refuses, and what is in it goes on working.
    u32 added = 0;
    for (u32 g = 1; g <= RpgWorld::kMaxEffects + 20u; ++g) {
        added += world.addEffect(effect(h, 1000u + g, Stat::Armor, ModifierOp::Flat, 1.0f, 0.0f)).isNull() ? 0u : 1u;
    }
    AGI_EXPECT(added == RpgWorld::kMaxEffects && world.effectCount() == RpgWorld::kMaxEffects);
    AGI_EXPECT(world.stat(h, Stat::Armor) == static_cast<f32>(RpgWorld::kMaxEffects));
    // Destroying the bearer takes its effects with it.
    const CombatantHandle keeper = world.create();
    AGI_EXPECT(world.destroy(h) && world.effectCount() == 0u);
    AGI_EXPECT(!world.addEffect(effect(keeper, 1u, Stat::Armor, ModifierOp::Flat, 1.0f, 0.0f)).isNull());
}

// ---------------------------------------------------------------------------
void testDamagePipeline() {
    RpgWorld world;
    const RpgConfig& cfg = world.config();
    CombatantDesc big{};
    big.base[static_cast<usize>(Stat::Constitution)] = 60.0f; // 400 health: room to be hit many times
    const CombatantHandle attacker = world.create();

    // Neutral: what is asked is what is taken.
    const CombatantHandle plain = world.create(big);
    DamageResult r = world.applyDamage(hit(plain, DamageType::Slashing, 12.0f, DamageCause::Melee));
    AGI_EXPECT(r.status == DamageStatus::Applied && r.asked == 12.0f && r.offense == 12.0f && r.applied == 12.0f && r.mitigated == 0.0f);
    AGI_EXPECT(r.healthAfter == 388.0f && world.resource(plain, Resource::Health) == 388.0f && !r.killed);
    r = world.applyDamage(hit(plain, DamageType::Arcane, 18.0f));
    AGI_EXPECT(r.applied == 18.0f && r.type == DamageType::Arcane);

    // Armour: rational, physical only. Armor = armorHalf halves; 3x quarters.
    CombatantDesc armoured = big;
    armoured.base[static_cast<usize>(Stat::Armor)] = cfg.armorHalf;
    const CombatantHandle knight = world.create(armoured);
    r = world.applyDamage(hit(knight, DamageType::Slashing, 30.0f, DamageCause::Melee));
    AGI_EXPECT(near(r.applied, 15.0f, 1.0e-5f) && near(r.mitigated, 15.0f, 1.0e-5f));
    r = world.applyDamage(hit(knight, DamageType::Blunt, 30.0f, DamageCause::Impact));
    AGI_EXPECT(near(r.applied, 15.0f, 1.0e-5f));
    r = world.applyDamage(hit(knight, DamageType::Arcane, 30.0f));
    AGI_EXPECT(r.applied == 30.0f); // armour does nothing to what is not physical
    world.setBase(knight, Stat::Armor, 3.0f * cfg.armorHalf);
    AGI_EXPECT(near(world.applyDamage(hit(knight, DamageType::Slashing, 40.0f, DamageCause::Melee)).applied, 10.0f, 1.0e-5f));
    world.setBase(knight, Stat::Armor, 1.0e30f); // clamped: enormous armour is still not immunity
    r = world.applyDamage(hit(knight, DamageType::Slashing, 40.0f, DamageCause::Melee));
    AGI_EXPECT(r.applied > 0.0f && r.applied < 0.5f && r.status == DamageStatus::Applied);

    // Resistance and vulnerability: a bounded fraction per type.
    CombatantDesc warded = big;
    warded.base[static_cast<usize>(Stat::ResistArcane)]   = 0.6f;
    warded.base[static_cast<usize>(Stat::ResistSlashing)] = -1.0f;
    const CombatantHandle wisp = world.create(warded);
    AGI_EXPECT(near(world.applyDamage(hit(wisp, DamageType::Arcane, 20.0f)).applied, 8.0f, 1.0e-5f));
    r = world.applyDamage(hit(wisp, DamageType::Slashing, 20.0f, DamageCause::Melee));
    AGI_EXPECT(near(r.applied, 40.0f, 1.0e-5f) && near(r.mitigated, -20.0f, 1.0e-5f)); // a vulnerability adds
    // Beyond the caps: 0.9 at most, and never past twice the damage.
    world.addEffect(effect(wisp, 5u, Stat::ResistArcane, ModifierOp::Flat, 50.0f, 0.0f));
    world.addEffect(effect(wisp, 5u, Stat::ResistSlashing, ModifierOp::Flat, -50.0f, 0.0f));
    AGI_EXPECT(near(world.applyDamage(hit(wisp, DamageType::Arcane, 20.0f)).applied, 2.0f, 1.0e-5f));
    AGI_EXPECT(near(world.applyDamage(hit(wisp, DamageType::Slashing, 20.0f, DamageCause::Melee)).applied, 40.0f, 1.0e-5f));

    // Immunity is explicit: a state, not a resistance that reached 1.
    CombatantDesc ghostly = big;
    ghostly.immunities = static_cast<u8>(immunityBit(DamageType::Slashing) | immunityBit(DamageType::Piercing) | immunityBit(DamageType::Blunt));
    const CombatantHandle ghost = world.create(ghostly);
    r = world.applyDamage(hit(ghost, DamageType::Slashing, 500.0f, DamageCause::Melee));
    AGI_EXPECT(r.status == DamageStatus::Immune && r.applied == 0.0f && r.mitigated == 500.0f && world.resource(ghost, Resource::Health) == 400.0f);
    AGI_EXPECT(world.applyDamage(hit(ghost, DamageType::Arcane, 25.0f)).applied == 25.0f);

    // Several components: each one under its own rule, summed once.
    DamageRequest mixed{};
    mixed.target = ghost;
    mixed.add(DamageType::Slashing, 40.0f); // immune
    mixed.add(DamageType::Arcane, 10.0f);
    r = world.applyDamage(mixed);
    AGI_EXPECT(r.status == DamageStatus::Applied && r.asked == 50.0f && r.applied == 10.0f && r.type == DamageType::Slashing);
    world.setBase(knight, Stat::Armor, cfg.armorHalf);
    world.setBase(knight, Stat::ResistArcane, 0.5f);
    mixed.target = knight;
    r = world.applyDamage(mixed);
    AGI_EXPECT(near(r.applied, 20.0f + 5.0f, 1.0e-5f)); // 40 halved by armour, 10 halved by the resistance

    // Zero is a valid hit that does nothing.
    const f32 before = world.resource(plain, Resource::Health);
    r = world.applyDamage(hit(plain, DamageType::Blunt, 0.0f, DamageCause::Impact));
    AGI_EXPECT(r.status == DamageStatus::NoDamage && r.applied == 0.0f && world.resource(plain, Resource::Health) == before);

    // Offence: the instigator's power on physical melee, the source's scale on
    // everything, each once.
    world.setBase(attacker, Stat::Strength, 20.0f); // power 1.3
    DamageRequest blow = hit(plain, DamageType::Slashing, 10.0f, DamageCause::Melee);
    blow.instigator    = attacker;
    blow.origin        = attacker;
    r = world.applyDamage(blow);
    AGI_EXPECT(near(r.offense, 13.0f, 1.0e-5f) && near(r.applied, 13.0f, 1.0e-5f));
    world.addEffect(effect(attacker, 9u, Stat::PhysicalPower, ModifierOp::Percent, 0.8f, 5.0f)); // an enhancement on top
    AGI_EXPECT(near(world.applyDamage(blow).applied, 10.0f * 1.3f * 1.8f, 1.0e-4f));
    world.removeEffects(attacker, 9u);
    DamageRequest cast = hit(plain, DamageType::Arcane, 10.0f);
    cast.instigator    = attacker;
    cast.scale         = 2.5f;
    AGI_EXPECT(near(world.applyDamage(cast).applied, 25.0f, 1.0e-5f)); // not multiplied by a power it does not use
    DamageRequest thrown = hit(plain, DamageType::Blunt, 10.0f, DamageCause::Impact);
    thrown.instigator    = attacker;
    AGI_EXPECT(world.applyDamage(thrown).applied == 10.0f); // nobody's strength scales what physics decided
    AGI_EXPECT(near(world.get(attacker)->damageDealt, 13.0f + 23.4f + 25.0f + 10.0f, 1.0e-3f));
    const DamageRecord& last = world.get(plain)->lastDamage;
    AGI_EXPECT(last.instigator == attacker && last.type == DamageType::Blunt && last.cause == static_cast<u8>(DamageCause::Impact));

    // Requests that are not hits change nothing and say so.
    const f32 health = world.resource(plain, Resource::Health);
    DamageRequest empty{};
    empty.target = plain;
    AGI_EXPECT(world.applyDamage(empty).status == DamageStatus::InvalidRequest);
    AGI_EXPECT(world.applyDamage(hit(plain, DamageType::Arcane, kNaN)).status == DamageStatus::InvalidRequest);
    AGI_EXPECT(world.applyDamage(hit(plain, DamageType::Arcane, -5.0f)).status == DamageStatus::InvalidRequest); // negative damage never heals
    AGI_EXPECT(world.applyDamage(hit(plain, DamageType::Arcane, kInf)).status == DamageStatus::InvalidRequest);
    DamageRequest scaled = hit(plain, DamageType::Arcane, 5.0f);
    scaled.scale         = -1.0f;
    AGI_EXPECT(world.applyDamage(scaled).status == DamageStatus::InvalidRequest);
    scaled.scale = kNaN;
    AGI_EXPECT(world.applyDamage(scaled).status == DamageStatus::InvalidRequest);
    AGI_EXPECT(world.applyDamage(hit(CombatantHandle{}, DamageType::Arcane, 5.0f)).status == DamageStatus::InvalidTarget);
    AGI_EXPECT(world.resource(plain, Resource::Health) == health);

    // The largest numbers that are still numbers: finite result, a plain death.
    DamageRequest absurd = hit(plain, DamageType::Slashing, 3.0e38f, DamageCause::Melee);
    absurd.instigator    = attacker;
    absurd.scale         = 3.0e38f;
    r = world.applyDamage(absurd);
    AGI_EXPECT(r.status == DamageStatus::Applied && r.killed && std::isfinite(r.offense) && std::isfinite(r.mitigated) && r.applied == health);
    AGI_EXPECT(world.resource(plain, Resource::Health) == 0.0f && !world.isAlive(plain));
    // And the same on a target that resists nearly all of it does not turn it invulnerable.
    absurd.target = knight;
    r = world.applyDamage(absurd);
    AGI_EXPECT(r.killed && std::isfinite(r.applied) && !world.isAlive(knight));
}

// ---------------------------------------------------------------------------
void testGuard() {
    RpgWorld world;
    const RpgConfig& cfg       = world.config();
    const CombatantHandle h    = world.create();
    const f32 arcaneBlock      = cfg.blockEfficiency[static_cast<usize>(DamageType::Arcane)];
    const f32 bluntBlock       = cfg.blockEfficiency[static_cast<usize>(DamageType::Blunt)];

    // With the stamina for it: the guard stops its share and pays for it.
    DamageRequest slash = hit(h, DamageType::Arcane, 20.0f);
    slash.guarded       = true;
    DamageResult r      = world.applyDamage(slash);
    AGI_EXPECT(near(r.blocked, 20.0f * arcaneBlock, 1.0e-5f) && near(r.applied, 20.0f * (1.0f - arcaneBlock), 1.0e-5f));
    AGI_EXPECT(near(r.staminaSpent, cfg.blockStaminaPerDamage * r.blocked, 1.0e-5f) && !r.guardBroken);
    AGI_EXPECT(near(world.resource(h, Resource::Stamina), 100.0f - r.staminaSpent, 1.0e-5f));
    report(std::format("guard: 20 arcane -> {:.2f} through, {:.2f} stamina", r.applied, r.staminaSpent));
    // A heavy object is harder to stop than a cut.
    DamageRequest crate = hit(h, DamageType::Blunt, 20.0f, DamageCause::Impact);
    crate.guarded       = true;
    AGI_EXPECT(near(world.applyDamage(crate).blocked, 20.0f * bluntBlock, 1.0e-5f));
    // Not guarded: nothing stopped, nothing paid.
    world.reset(h);
    slash.guarded = false;
    r             = world.applyDamage(slash);
    AGI_EXPECT(r.blocked == 0.0f && r.applied == 20.0f && r.staminaSpent == 0.0f && world.resource(h, Resource::Stamina) == 100.0f);

    // Without the stamina for all of it: the guard stops what it can pay for,
    // spends everything, and is reported as broken.
    world.reset(h);
    slash.guarded = true;
    world.drain(h, Resource::Stamina, 100.0f);
    world.restore(h, Resource::Stamina, 9.0f); // half of the 18 that stopping 15 costs
    r = world.applyDamage(slash);
    AGI_EXPECT(r.guardBroken && near(r.staminaSpent, 9.0f, 1.0e-5f) && world.resource(h, Resource::Stamina) == 0.0f);
    AGI_EXPECT(near(r.blocked, 7.5f, 1.0e-4f) && near(r.applied, 12.5f, 1.0e-4f));
    report(std::format("guard with half the stamina: {:.2f} blocked, {:.2f} through, broken", r.blocked, r.applied));
    // Empty: the raised blade stops nothing.
    r = world.applyDamage(slash);
    AGI_EXPECT(r.guardBroken && r.blocked == 0.0f && r.applied == 20.0f && r.staminaSpent == 0.0f);

    // What a blade has no rule for is not stopped, and costs nothing.
    world.reset(h);
    DamageRequest fire = hit(h, DamageType::Fire, 20.0f);
    fire.guarded       = true;
    r                  = world.applyDamage(fire);
    AGI_EXPECT(r.blocked == 0.0f && r.applied == 20.0f && r.staminaSpent == 0.0f && !r.guardBroken);

    // Guard before armour before resistance, each once: 40 slashing on Armor =
    // armorHalf with 20% innate resistance. 40 * (1 - 0.8) * 0.5 * 0.8 = 3.2.
    CombatantDesc desc{};
    desc.base[static_cast<usize>(Stat::Armor)]          = cfg.armorHalf;
    desc.base[static_cast<usize>(Stat::ResistSlashing)] = 0.2f;
    const CombatantHandle knight = world.create(desc);
    DamageRequest cut = hit(knight, DamageType::Slashing, 40.0f, DamageCause::Melee);
    cut.guarded       = true;
    r                 = world.applyDamage(cut);
    AGI_EXPECT(near(r.blocked, 32.0f, 1.0e-4f) && near(r.applied, 3.2f, 1.0e-4f) && near(r.mitigated, 4.8f, 1.0e-4f));
    AGI_EXPECT(near(r.offense, r.blocked + r.mitigated + r.applied, 1.0e-4f));
}

// ---------------------------------------------------------------------------
void testOneHitOneDamage() {
    RpgWorld world;
    CombatantDesc big{};
    big.base[static_cast<usize>(Stat::Constitution)] = 90.0f;
    const CombatantHandle h = world.create(big);

    // The same blow reported three times (three bodies of one creature, or
    // three samples of one sweep) is one damage.
    DamageRequest blow = hit(h, DamageType::Slashing, 10.0f, DamageCause::Melee);
    blow.hitKey        = 0xA11CEu;
    blow.hitWindow     = 0.5f;
    AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::Applied);
    AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::Duplicate && world.applyDamage(blow).applied == 0.0f);
    AGI_EXPECT(near(world.get(h)->damageTaken, 10.0f, 0.0f));
    // Another blow is another damage.
    DamageRequest next = blow;
    next.hitKey        = 0xB0Bu;
    AGI_EXPECT(world.applyDamage(next).status == DamageStatus::Applied);
    // Once the window has passed the same source may hurt again (a crate that
    // comes back for a second impact).
    run(world, 0.45f, 1.0f / 120.0f);
    AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::Duplicate);
    run(world, 0.10f, 1.0f / 120.0f);
    AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::Applied);

    // As many sources as the combatant's own slots hold are all remembered at once.
    world.reset(h);
    for (u64 key = 1; key <= Combatant::kRecentHits; ++key) {
        blow.hitKey = 100u + key;
        AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::Applied);
    }
    u32 again = 0;
    for (u64 key = 1; key <= Combatant::kRecentHits; ++key) {
        blow.hitKey = 100u + key;
        again      += world.applyDamage(blow).status == DamageStatus::Duplicate ? 1u : 0u;
    }
    AGI_EXPECT(again == Combatant::kRecentHits && world.overflowHitCount() == 0u);
    // No identity, or no window: every request counts.
    blow.hitKey = 0u;
    AGI_EXPECT(world.applyDamage(blow).status == DamageStatus::Applied && world.applyDamage(blow).status == DamageStatus::Applied);
    // A refused request is not remembered as a hit.
    DamageRequest broken = hit(h, DamageType::Slashing, kNaN);
    broken.hitKey        = 0xDEADu;
    broken.hitWindow     = 1.0f;
    AGI_EXPECT(world.applyDamage(broken).status == DamageStatus::InvalidRequest);
    broken.components[0].amount = 5.0f;
    AGI_EXPECT(world.applyDamage(broken).status == DamageStatus::Applied);
}

// ---------------------------------------------------------------------------
// More sources inside one window than a combatant has slots for (v0.6.2). Until
// v0.6.1 the ninth one took the place of the hit closest to being forgotten,
// and that hit could then be answered a second time.
void testManySourcesOneDamageEach() {
    RpgWorld world;
    CombatantDesc big{};
    big.base[static_cast<usize>(Stat::Constitution)] = 100.0f; // 640 health: forty hits of 5 do not kill it
    const CombatantHandle h     = world.create(big);
    const CombatantHandle other = world.create(big);
    const f32 dt                = 1.0f / 120.0f;
    constexpr u64 kSources      = 40;

    // Forty sources strike within the same window, each with its own key and a
    // window of its own length (the first to arrive is not the first to expire).
    const auto request = [&](CombatantHandle target, u64 source) {
        DamageRequest blow = hit(target, DamageType::Electric, 5.0f, DamageCause::Discharge);
        blow.hitKey        = 0x5000u + source;
        blow.hitWindow     = 0.30f + 0.01f * static_cast<f32>(source % 7u);
        return blow;
    };
    for (u64 s = 0; s < kSources; ++s) {
        AGI_EXPECT(world.applyDamage(request(h, s)).status == DamageStatus::Applied);
    }
    AGI_EXPECT(near(world.get(h)->damageTaken, 5.0f * static_cast<f32>(kSources), 1.0e-3f));
    AGI_EXPECT(world.overflowHitCount() == kSources - Combatant::kRecentHits && world.get(h)->overflowHits == kSources - Combatant::kRecentHits);

    // Every one of them again, in every tick of the shortest window, in both
    // orders: nothing is answered twice, whichever arrived first or last.
    u32 answeredAgain = 0;
    for (int tick = 0; tick < 35; ++tick) { // 0.29 s
        for (u64 s = 0; s < kSources; ++s) {
            const u64 source = (tick & 1) != 0 ? s : kSources - 1u - s;
            answeredAgain   += world.applyDamage(request(h, source)).status == DamageStatus::Duplicate ? 0u : 1u;
        }
        world.update(dt);
    }
    report(std::format("{} sources on one combatant inside a window: {} answered again over 35 ticks (damage {:.0f}), {} hits kept outside its slots",
                       kSources, answeredAgain, world.get(h)->damageTaken, world.overflowHitCount()));
    AGI_EXPECT(answeredAgain == 0u && near(world.get(h)->damageTaken, 5.0f * static_cast<f32>(kSources), 1.0e-3f));
    // The same keys are another combatant's business: remembered per target.
    AGI_EXPECT(world.applyDamage(request(other, 3u)).status == DamageStatus::Applied);
    AGI_EXPECT(world.applyDamage(request(other, 3u)).status == DamageStatus::Duplicate);

    // Each is forgotten when its own window has passed, and only then.
    run(world, 0.02f, dt); // 0.31 s since the hits: windows of 0.30 are over, the others are not
    u32 forgotten = 0, remembered = 0;
    for (u64 s = 0; s < kSources; ++s) {
        const bool over = (s % 7u) == 0u;
        const DamageStatus status = world.applyDamage(request(h, s)).status;
        forgotten  += (over && status == DamageStatus::Applied) ? 1u : 0u;
        remembered += (!over && status == DamageStatus::Duplicate) ? 1u : 0u;
    }
    AGI_EXPECT(forgotten == 6u && remembered == kSources - 6u); // sources 0, 7, 14, 21, 28, 35
    // Long after, nothing is kept.
    run(world, 2.0f, dt);
    AGI_EXPECT(world.overflowHitCount() == 0u && world.get(h)->overflowHits == 0u && !world.get(h)->hasRecentHits);

    // A reset and a destruction forget what was kept for that combatant, and only for it.
    for (u64 s = 0; s < kSources; ++s) {
        world.applyDamage(request(h, s));
        world.applyDamage(request(other, s));
    }
    AGI_EXPECT(world.overflowHitCount() == 2u * (kSources - Combatant::kRecentHits));
    world.reset(h);
    AGI_EXPECT(world.overflowHitCount() == kSources - Combatant::kRecentHits && world.get(h)->overflowHits == 0u);
    AGI_EXPECT(world.applyDamage(request(h, 20u)).status == DamageStatus::Applied);    // h was reset: a new life
    AGI_EXPECT(world.applyDamage(request(other, 20u)).status == DamageStatus::Duplicate); // the other still remembers
    world.destroy(other);
    AGI_EXPECT(world.overflowHitCount() == 0u);

    // A window is bounded; an absurd one cannot be remembered for ever.
    DamageRequest endless = request(h, 999u);
    endless.hitWindow     = 1.0e30f;
    AGI_EXPECT(world.applyDamage(endless).status == DamageStatus::Applied);
    for (const Combatant::RecentHit& kept : world.get(h)->recentHits) {
        AGI_EXPECT(kept.remaining <= RpgWorld::kMaxHitWindow);
    }
}

// ---------------------------------------------------------------------------
void testDeath() {
    RpgWorld world;
    const CombatantHandle killer = world.create();
    const CombatantHandle author = world.create();
    const CombatantHandle victim = world.create();
    world.addEffect(effect(victim, 3u, Stat::Armor, ModifierOp::Flat, 50.0f, 60.0f));
    world.addEffect(effect(victim, 4u, Stat::HealthRegen, ModifierOp::Flat, 50.0f, 60.0f));
    world.spend(victim, Resource::Mana, 40.0f);

    // A reflected cut: authored by one, answered for by another.
    DamageRequest cut = hit(victim, DamageType::Arcane, 70.0f);
    cut.instigator    = killer;
    cut.origin        = author;
    cut.reflections   = 1;
    DamageResult r    = world.applyDamage(cut);
    AGI_EXPECT(r.status == DamageStatus::Applied && !r.killed && world.isAlive(victim));
    r = world.applyDamage(cut); // more than is left
    AGI_EXPECT(r.killed && r.applied == 30.0f && r.healthAfter == 0.0f);
    const Combatant& dead = *world.get(victim);
    AGI_EXPECT(!dead.alive && dead.deaths == 1u && dead.current[0] == 0.0f);
    AGI_EXPECT(dead.lastDamage.lethal && dead.lastDamage.instigator == killer && dead.lastDamage.origin == author && dead.lastDamage.reflections == 1u);
    AGI_EXPECT(world.get(killer)->kills == 1u && world.get(author)->kills == 0u && world.get(killer)->damageDealt == 100.0f);

    // Dead once: more hits neither damage nor kill again.
    for (int i = 0; i < 5; ++i) {
        r = world.applyDamage(cut);
        AGI_EXPECT(r.status == DamageStatus::TargetDead && !r.killed && r.applied == 0.0f);
    }
    AGI_EXPECT(world.get(victim)->deaths == 1u && world.get(killer)->kills == 1u && world.get(killer)->damageDealt == 100.0f);

    // Its effects ended with it, and none can be put on it.
    AGI_EXPECT(world.effectCount() == 0u && world.stat(victim, Stat::Armor) == 0.0f);
    AGI_EXPECT(world.addEffect(effect(victim, 3u, Stat::Armor, ModifierOp::Flat, 50.0f, 60.0f)).isNull());
    // The dead neither recover, nor are healed, nor pay for anything.
    const f32 mana = world.resource(victim, Resource::Mana);
    run(world, 30.0f, 1.0f / 30.0f);
    AGI_EXPECT(world.resource(victim, Resource::Health) == 0.0f && world.resource(victim, Resource::Mana) == mana);
    AGI_EXPECT(world.restore(victim, Resource::Health, 50.0f) == 0.0f && world.resource(victim, Resource::Health) == 0.0f);
    AGI_EXPECT(!world.canSpend(victim, Resource::Mana, 1.0f) && !world.spend(victim, Resource::Mana, 1.0f) &&
               world.drain(victim, Resource::Mana, 1.0f) == 0.0f);
    // What it had started still answers to it: a dead instigator's hit lands
    // (a cut already in flight), attributed.
    DamageRequest late = hit(killer, DamageType::Arcane, 10.0f);
    late.instigator    = victim;
    late.origin        = victim;
    AGI_EXPECT(world.applyDamage(late).status == DamageStatus::Applied && world.get(killer)->lastDamage.instigator == victim);

    // The bench's reset is the only way back, and it is a clean one.
    AGI_EXPECT(world.reset(victim) && world.isAlive(victim));
    const Combatant& back = *world.get(victim);
    AGI_EXPECT(back.current[0] == 100.0f && back.current[1] == 100.0f && back.current[2] == 100.0f);
    AGI_EXPECT(back.deaths == 0u && back.damageTaken == 0.0f && !back.lastDamage.lethal && back.lastDamage.instigator.isNull());
    AGI_EXPECT(world.applyDamage(cut).status == DamageStatus::Applied);

    // Falling to exactly zero is death; a hit that leaves a sliver is not.
    const CombatantHandle edge = world.create();
    AGI_EXPECT(!world.applyDamage(hit(edge, DamageType::Blunt, 99.5f, DamageCause::Fall)).killed && world.isAlive(edge));
    AGI_EXPECT(world.applyDamage(hit(edge, DamageType::Blunt, 0.5f, DamageCause::Fall)).killed && !world.isAlive(edge));
}

// ---------------------------------------------------------------------------
void testImpactDamage() {
    const ImpactDamage rule{};
    // Below the threshold a bump is nothing; above it, linear; then capped.
    AGI_EXPECT(rule.fromEnergy(0.0f) == 0.0f && rule.fromEnergy(rule.minEnergy) == 0.0f && rule.fromEnergy(-500.0f) == 0.0f);
    AGI_EXPECT(near(rule.fromEnergy(rule.minEnergy + 1000.0f), 1000.0f * rule.damagePerJoule, 1.0e-5f));
    AGI_EXPECT(rule.fromEnergy(1.0e9f) == rule.maxDamage && rule.fromEnergy(3.0e38f) == rule.maxDamage);
    AGI_EXPECT(rule.fromEnergy(kNaN) == 0.0f && rule.fromEnergy(kInf) == 0.0f && rule.fromEnergy(-kInf) == 0.0f);
    // Monotonic: more energy never hurts less.
    f32 previous = 0.0f;
    bool rising  = true;
    for (f32 e = 0.0f; e < 40000.0f; e += 37.0f) {
        const f32 d = rule.fromEnergy(e);
        rising      = rising && d >= previous;
        previous    = d;
    }
    AGI_EXPECT(rising);
    // The same throw (17 m/s) of a light and of a heavy crate.
    const f32 light = rule.fromEnergy(0.5f * 16.5f * 17.0f * 17.0f);
    const f32 heavy = rule.fromEnergy(0.5f * 76.5f * 17.0f * 17.0f);
    report(std::format("impact rule: 16.5 kg at 17 m/s -> {:.1f}, 76.5 kg at 17 m/s -> {:.1f}", light, heavy));
    AGI_EXPECT(light > 5.0f && heavy > 3.0f * light && heavy <= rule.maxDamage);
}

// ---------------------------------------------------------------------------
void testSteadyStateAllocations() {
    RpgWorld world;
    CombatantDesc big{};
    big.base[static_cast<usize>(Stat::Constitution)] = 100.0f;
    std::array<CombatantHandle, 12> all{};
    for (CombatantHandle& h : all) {
        h = world.create(big);
        world.linkBody(h, BodyHandle{static_cast<u32>(&h - all.data()), 1u});
    }
    auto volley = [&](int i) {
        const CombatantHandle a = all[static_cast<usize>(i) % all.size()];
        const CombatantHandle b = all[static_cast<usize>(i + 5) % all.size()];
        world.spend(a, Resource::Stamina, 10.0f);
        world.drain(a, Resource::Mana, 0.05f);
        DamageRequest blow = hit(b, DamageType::Slashing, 3.0f, DamageCause::Melee);
        blow.instigator    = a;
        blow.guarded       = (i & 3) == 0;
        blow.hitKey        = static_cast<u64>(i) + 1u;
        blow.hitWindow     = 0.3f;
        world.applyDamage(blow);
        // Twenty sources on one combatant in one tick, now and then: more than its slots hold.
        if ((i % 40) == 0) {
            for (u64 s = 0; s < 20u; ++s) {
                DamageRequest burst = hit(b, DamageType::Electric, 0.1f, DamageCause::Discharge);
                burst.hitKey        = 0x700000u + static_cast<u64>(i) * 32u + s;
                burst.hitWindow     = 0.25f;
                world.applyDamage(burst);
            }
        }
        world.addEffect(effect(a, 50u, Stat::MoveSpeed, ModifierOp::Percent, 0.35f, 0.2f));
        world.addEffect(effect(a, 50u, Stat::PhysicalPower, ModifierOp::Percent, 0.8f, 0.2f));
        if ((i % 7) == 0) {
            world.dispel(a);
            world.reset(b);
        }
        (void)world.combatantOfBody(BodyHandle{static_cast<u32>(i) % 12u, 1u});
        world.update(1.0f / 120.0f);
    };
    for (int i = 0; i < 600; ++i) {
        volley(i); // capacities settle
    }
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int i = 600; i < 12600; ++i) {
        volley(i);
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("12000 ticks of spending, damage, effects and resets: {} allocations{}", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        }
    }
    testIdentity();
    testAttributes();
    testResources();
    testRecoveryIsTickIndependent();
    testEffects();
    testDamagePipeline();
    testGuard();
    testOneHitOneDamage();
    testManySourcesOneDamageEach();
    testDeath();
    testImpactDamage();
    testSteadyStateAllocations();
    if (g_failures != 0) {
        std::cerr << g_failures << " RPG core test failure(s)\n";
        return 1;
    }
    std::cout << "All RPG core tests passed.\n";
    return 0;
}
