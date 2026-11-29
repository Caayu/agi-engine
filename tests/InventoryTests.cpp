// v0.6.4 Inventory & Equipment tests: agi::inventory::InventoryWorld on a real
// rpg::RpgWorld, exercised through the calls a game makes.
//
//   catalog      what a definition may and may not be
//   carrying     stacks, individuals, identities never reused, order kept
//   weight       carried weight, capacity from Strength, the burden and its end
//   equipment    worn modifiers on the combatant, replacing, taking off,
//                surviving death and reset, a new combatant wearing the same
//   consumables  restore, a temporary effect, nothing wasted, the dead
//   world        loose records, picking up, dropping, identity of an
//                individual, part of a stack, bound items, body links
//   legacies     the truth, what is known, what is presented: hidden facts,
//                a true name, a corrected belief, a passive hidden property,
//                a latent one that wakes when known, knowledge that survives
//                dropping
//   persistence  round trip, every truncation and every flipped bit refused
//                with nothing changed, a thing in one place only
//   steady       no allocation per tick or per query
//
// `--report` prints the measurements the assertions are made on; `--bench`
// times the per-tick update and a presentation.

#include "agi/Engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <limits>

namespace {

using namespace agi;
using namespace agi::inventory;
using rpg::CombatantHandle;
using rpg::Resource;
using rpg::RpgWorld;
using rpg::Stat;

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

bool near(f32 a, f32 b, f32 eps = 1.0e-3f) { return std::fabs(a - b) <= eps; }

constexpr HolderId kHero = 1;

// Definitions of this test only (the game's own are sandbox content).
namespace def {
constexpr DefId Sword   = 10;
constexpr DefId Axe     = 11;
constexpr DefId Helmet  = 20;
constexpr DefId Cuirass = 21;
constexpr DefId Potion  = 30;
constexpr DefId Tonic   = 31;
constexpr DefId Ingot   = 40;
constexpr DefId Relic   = 50; // a bound artifact
constexpr DefId Legacy  = 60; // a blade with a history
constexpr DefId Anvil   = 70;
} // namespace def

namespace fact {
constexpr u8 Maker   = 0;
constexpr u8 Guess   = 1; // a first belief about where it comes from
constexpr u8 Origin  = 2; // corrects the guess
constexpr u8 Name    = 3;
constexpr u8 Oath    = 4; // a latent power
constexpr u8 Balance = 5; // a passive property nobody sees
} // namespace fact

[[nodiscard]] ItemDef weapon(DefId id, std::string name, f32 weight, f32 scale) {
    ItemDef d{};
    d.id                 = id;
    d.kind               = ItemKind::Weapon;
    d.slot               = EquipSlot::MainHand;
    d.weight             = weight;
    d.name               = std::move(name);
    d.weapon.damageScale = scale;
    return d;
}

[[nodiscard]] ItemDef armor(DefId id, std::string name, EquipSlot slot, f32 weight, f32 points) {
    ItemDef d{};
    d.id     = id;
    d.kind   = ItemKind::Armor;
    d.slot   = slot;
    d.weight = weight;
    d.name   = std::move(name);
    d.modifiers.push_back({Stat::Armor, rpg::ModifierOp::Flat, points});
    return d;
}

void registerContent(Catalog& catalog) {
    AGI_EXPECT(catalog.define(weapon(def::Sword, "Espada", 3.0f, 1.0f)));
    AGI_EXPECT(catalog.define(weapon(def::Axe, "Machado", 5.0f, 1.3f)));
    AGI_EXPECT(catalog.define(armor(def::Helmet, "Elmo", EquipSlot::Head, 2.0f, 20.0f)));
    ItemDef cuirass = armor(def::Cuirass, "Couraça", EquipSlot::Chest, 12.0f, 60.0f);
    cuirass.modifiers.push_back({Stat::MaxHealth, rpg::ModifierOp::Flat, 25.0f});
    AGI_EXPECT(catalog.define(cuirass));

    ItemDef potion{};
    potion.id       = def::Potion;
    potion.kind     = ItemKind::Consumable;
    potion.maxStack = 5;
    potion.weight   = 0.5f;
    potion.name     = "Poção";
    potion.consumable.restore[static_cast<usize>(Resource::Health)] = 40.0f;
    AGI_EXPECT(catalog.define(potion));

    ItemDef tonic{};
    tonic.id                   = def::Tonic;
    tonic.kind                 = ItemKind::Consumable;
    tonic.maxStack             = 3;
    tonic.weight               = 0.4f;
    tonic.name                 = "Tônico";
    tonic.consumable.stat      = Stat::Strength;
    tonic.consumable.magnitude = 10.0f;
    tonic.consumable.duration  = 30.0f;
    AGI_EXPECT(catalog.define(tonic));

    ItemDef ingot{};
    ingot.id       = def::Ingot;
    ingot.kind     = ItemKind::Misc;
    ingot.maxStack = 10;
    ingot.weight   = 8.0f;
    ingot.name     = "Lingote";
    AGI_EXPECT(catalog.define(ingot));

    ItemDef relic = weapon(def::Relic, "Relíquia", 2.0f, 1.0f);
    relic.flags   = kItemBound;
    AGI_EXPECT(catalog.define(relic));

    ItemDef legacy     = weapon(def::Legacy, "Espada antiga", 3.5f, 1.1f);
    legacy.description = "Aço escuro, sem marca visível.";
    legacy.trueName    = "Vigia do Norte";
    legacy.facts.push_back({fact::Maker, FactKind::Author, kNoFact, "Obra de uma família de ferreiros."});
    legacy.facts.push_back({fact::Guess, FactKind::Origin, kNoFact, "Parece vir do sul."});
    legacy.facts.push_back({fact::Origin, FactKind::Origin, fact::Guess, "Foi forjada num santuário do norte."});
    legacy.facts.push_back({fact::Name, FactKind::Name, kNoFact, "Chama-se Vigia do Norte."});
    legacy.facts.push_back({fact::Oath, FactKind::Property, kNoFact, "Guarda a memória de um juramento."});
    legacy.facts.push_back({fact::Balance, FactKind::Property, kNoFact, "O equilíbrio da lâmina é incomum."});
    legacy.modifiers.push_back({Stat::ArcanePower, rpg::ModifierOp::Percent, 0.2f, fact::Oath, true});      // latent
    legacy.modifiers.push_back({Stat::PhysicalPower, rpg::ModifierOp::Percent, 0.1f, fact::Balance, false}); // passive, unseen
    legacy.modifiers.push_back({Stat::MaxStamina, rpg::ModifierOp::Flat, 5.0f});                             // plain to see
    AGI_EXPECT(catalog.define(legacy));

    ItemDef anvil{};
    anvil.id     = def::Anvil;
    anvil.kind   = ItemKind::Misc;
    anvil.weight = 70.0f;
    anvil.name   = "Bigorna";
    AGI_EXPECT(catalog.define(anvil));
}

struct Fixture {
    RpgWorld        rpg{};
    InventoryWorld  inv{};
    CombatantHandle hero{};
    Fixture() {
        registerContent(inv.catalog());
        hero = rpg.create();
        AGI_EXPECT(inv.createHolder(kHero));
        AGI_EXPECT(inv.bind(kHero, rpg, hero));
    }
};

// ---------------------------------------------------------------------------
void testCatalog() {
    Catalog catalog;
    AGI_EXPECT(catalog.define(weapon(1, "a", 1.0f, 1.0f)));
    AGI_EXPECT(!catalog.define(weapon(1, "again", 1.0f, 1.0f))); // the id is taken
    AGI_EXPECT(!catalog.define(weapon(0, "none", 1.0f, 1.0f)));
    AGI_EXPECT(!catalog.define(weapon(2, "", 1.0f, 1.0f)));
    AGI_EXPECT(!catalog.define(weapon(2, "nan", std::numeric_limits<f32>::quiet_NaN(), 1.0f)));
    AGI_EXPECT(!catalog.define(weapon(2, "negative", -1.0f, 1.0f)));
    AGI_EXPECT(!catalog.define(weapon(2, "scale", 1.0f, -1.0f)));

    ItemDef wrongSlot = weapon(2, "on the head", 1.0f, 1.0f);
    wrongSlot.slot    = EquipSlot::Head;
    AGI_EXPECT(!catalog.define(wrongSlot));
    ItemDef armorInHand = armor(2, "in the hand", EquipSlot::MainHand, 1.0f, 1.0f);
    AGI_EXPECT(!catalog.define(armorInHand));
    ItemDef stackedSword = weapon(2, "pile", 1.0f, 1.0f);
    stackedSword.maxStack = 5;
    AGI_EXPECT(!catalog.define(stackedSword)); // what is worn does not pile up

    ItemDef misc{};
    misc.id   = 3;
    misc.name = "coisa";
    misc.modifiers.push_back({Stat::Armor, rpg::ModifierOp::Flat, 1.0f});
    AGI_EXPECT(!catalog.define(misc)); // a modifier on what cannot be worn
    misc.modifiers.clear();
    misc.maxStack = 9;
    misc.facts.push_back({0, FactKind::History, kNoFact, "história"});
    AGI_EXPECT(!catalog.define(misc)); // a history is of an individual
    misc.maxStack = 1;
    misc.facts.push_back({0, FactKind::Origin, kNoFact, "o mesmo bit"});
    AGI_EXPECT(!catalog.define(misc));
    misc.facts.back().bit = 16;
    AGI_EXPECT(!catalog.define(misc)); // past kMaxFacts
    misc.facts.back().bit        = 1;
    misc.facts.back().supersedes = 7; // a fact it does not have
    AGI_EXPECT(!catalog.define(misc));
    misc.facts.back().supersedes = 0;
    AGI_EXPECT(catalog.define(misc));
    AGI_EXPECT(Catalog::factMask(*catalog.find(3)) == 0b11u);

    ItemDef twice = armor(4, "dobrado", EquipSlot::Chest, 1.0f, 1.0f);
    twice.modifiers.push_back({Stat::Armor, rpg::ModifierOp::Flat, 2.0f});
    AGI_EXPECT(!catalog.define(twice)); // two modifiers on the same stat and operation
    ItemDef latentNoFact = armor(4, "latente", EquipSlot::Chest, 1.0f, 1.0f);
    latentNoFact.modifiers[0].latent = true;
    AGI_EXPECT(!catalog.define(latentNoFact));
    ItemDef factless = armor(4, "sem fato", EquipSlot::Chest, 1.0f, 1.0f);
    factless.modifiers[0].fact = 2;
    AGI_EXPECT(!catalog.define(factless));

    ItemDef idle{};
    idle.id   = 5;
    idle.kind = ItemKind::Consumable;
    idle.name = "nada";
    AGI_EXPECT(!catalog.define(idle)); // a consumable that does nothing
    idle.consumable.magnitude = 1.0f;
    AGI_EXPECT(!catalog.define(idle)); // an effect with no duration
    idle.consumable.duration = 5.0f;
    AGI_EXPECT(catalog.define(idle));

    AGI_EXPECT(catalog.defs().size() == 3u);
    AGI_EXPECT(catalog.find(1) != nullptr && catalog.find(1)->name == "a");
    AGI_EXPECT(catalog.find(999) == nullptr && catalog.find(kNoDef) == nullptr);
}

void testCarrying() {
    Fixture f;
    AGI_EXPECT(!f.inv.createHolder(kHero) && !f.inv.createHolder(kNoHolder));
    AGI_EXPECT(f.inv.add(99, def::Sword).status == AddStatus::UnknownHolder);
    AGI_EXPECT(f.inv.add(kHero, 999).status == AddStatus::UnknownDefinition);
    AGI_EXPECT(f.inv.add(kHero, def::Sword, 0).status == AddStatus::InvalidCount);

    // Interchangeable things pile up to the stack's limit, then start another.
    const AddResult potions = f.inv.add(kHero, def::Potion, 7);
    AGI_EXPECT(potions.status == AddStatus::Added && potions.added == 7u);
    AGI_EXPECT(f.inv.items(kHero).size() == 2u);
    AGI_EXPECT(f.inv.items(kHero)[0].count == 5u && f.inv.items(kHero)[1].count == 2u);
    AGI_EXPECT(f.inv.countOf(kHero, def::Potion) == 7u);
    AGI_EXPECT(f.inv.add(kHero, def::Potion, 2).added == 2u);
    AGI_EXPECT(f.inv.items(kHero).size() == 2u && f.inv.items(kHero)[1].count == 4u); // the open stack first

    // Individuals: one record each, each with its own identity.
    const AddResult swords = f.inv.add(kHero, def::Sword, 2);
    AGI_EXPECT(swords.added == 2u && f.inv.items(kHero).size() == 4u);
    const ItemId first  = f.inv.items(kHero)[2].id;
    const ItemId second = f.inv.items(kHero)[3].id;
    AGI_EXPECT(first != second && first == swords.item);
    AGI_EXPECT(f.inv.item(kHero, first) != nullptr && f.inv.item(kHero, first)->count == 1u);
    AGI_EXPECT(f.inv.firstOf(kHero, def::Sword)->id == first);

    // Removing: the order of what is left stays; an identity is never issued again.
    AGI_EXPECT(f.inv.remove(kHero, first) == 1u);
    AGI_EXPECT(f.inv.item(kHero, first) == nullptr);
    AGI_EXPECT(f.inv.items(kHero).size() == 3u && f.inv.items(kHero)[2].id == second);
    const AddResult another = f.inv.add(kHero, def::Sword);
    AGI_EXPECT(another.item != first && another.item > second);
    AGI_EXPECT(f.inv.remove(kHero, first) == 0u && f.inv.remove(kHero, kNoItem) == 0u);
    AGI_EXPECT(f.inv.remove(kHero, f.inv.items(kHero)[0].id, 99) == 5u); // no more than there is

    // The records a holder may have are bounded; what does not fit is said.
    Fixture g;
    const AddResult many = g.inv.add(kHero, def::Sword, static_cast<u32>(InventoryWorld::kMaxEntries) + 10u);
    AGI_EXPECT(many.status == AddStatus::Partial && many.added == InventoryWorld::kMaxEntries);
    AGI_EXPECT(g.inv.add(kHero, def::Sword).status == AddStatus::Full);
    AGI_EXPECT(g.inv.clearItems(kHero) && g.inv.items(kHero).empty() && near(g.inv.weight(kHero), 0.0f));
}

void testWeightAndBurden() {
    Fixture f;
    // 30 + 3 * Strength 10.
    AGI_EXPECT(near(f.inv.capacity(kHero), 60.0f));
    f.inv.add(kHero, def::Sword);
    f.inv.add(kHero, def::Potion, 4);
    AGI_EXPECT(near(f.inv.weight(kHero), 3.0f + 4.0f * 0.5f));
    AGI_EXPECT(!f.inv.burdened(kHero) && near(f.rpg.stat(f.hero, Stat::MoveSpeed), 1.0f));

    // More than can be carried is allowed, and slows.
    const ItemId ingots = f.inv.add(kHero, def::Ingot, 7).item; // 56 kg more: 61 in all
    AGI_EXPECT(near(f.inv.weight(kHero), 61.0f));
    AGI_EXPECT(f.inv.burdened(kHero));
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::MoveSpeed), 0.5f));
    report(std::format("burden: {:.1f} kg of {:.1f}, move speed {:.2f}", f.inv.weight(kHero), f.inv.capacity(kHero),
                       f.rpg.stat(f.hero, Stat::MoveSpeed)));
    // It does not pile up, whatever is added.
    f.inv.add(kHero, def::Ingot, 2);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::MoveSpeed), 0.5f));
    f.inv.remove(kHero, ingots, 3);
    AGI_EXPECT(!f.inv.burdened(kHero) && near(f.rpg.stat(f.hero, Stat::MoveSpeed), 1.0f));

    // Strength changes outside the inventory; the next tick follows it.
    f.inv.add(kHero, def::Ingot, 2); // 69 kg: over 60, under the 75 that Strength 15 carries
    AGI_EXPECT(f.inv.burdened(kHero));
    rpg::EffectDesc strong{};
    strong.target    = f.hero;
    strong.group     = 7u;
    strong.stat      = Stat::Strength;
    strong.magnitude = 5.0f;
    strong.duration  = 1.0f;
    f.rpg.addEffect(strong);
    f.inv.update();
    AGI_EXPECT(near(f.inv.capacity(kHero), 75.0f) && !f.inv.burdened(kHero));
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::MoveSpeed), 1.0f));
    f.rpg.update(1.5f); // the effect ran out
    f.inv.update();
    AGI_EXPECT(f.inv.burdened(kHero) && near(f.rpg.stat(f.hero, Stat::MoveSpeed), 0.5f));

    // A holder nobody plays is taken to have the reference Strength.
    f.inv.unbind(kHero);
    AGI_EXPECT(near(f.inv.capacity(kHero), 60.0f));
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::MoveSpeed), 1.0f)); // and its burden came off the combatant
}

void testEquipment() {
    Fixture f;
    const ItemId sword   = f.inv.add(kHero, def::Sword).item;
    const ItemId axe     = f.inv.add(kHero, def::Axe).item;
    const ItemId helmet  = f.inv.add(kHero, def::Helmet).item;
    const ItemId cuirass = f.inv.add(kHero, def::Cuirass).item;
    const ItemId potion  = f.inv.add(kHero, def::Potion).item;

    AGI_EXPECT(f.inv.equip(kHero, potion).status == EquipStatus::NotEquippable);
    AGI_EXPECT(f.inv.equip(kHero, 12345).status == EquipStatus::NotCarried);
    AGI_EXPECT(f.inv.equipped(kHero, EquipSlot::MainHand) == kNoItem && f.inv.equippedDef(kHero, EquipSlot::MainHand) == nullptr);
    AGI_EXPECT(!f.inv.unequip(kHero, EquipSlot::MainHand));

    const EquipResult first = f.inv.equip(kHero, sword);
    AGI_EXPECT(first.status == EquipStatus::Equipped && first.slot == EquipSlot::MainHand && first.replaced == kNoItem);
    AGI_EXPECT(f.inv.equip(kHero, sword).status == EquipStatus::AlreadyEquipped);
    AGI_EXPECT(f.inv.item(kHero, sword)->slot == EquipSlot::MainHand);
    // Another in the same slot takes its place; the first is still carried.
    const EquipResult second = f.inv.equip(kHero, axe);
    AGI_EXPECT(second.status == EquipStatus::Equipped && second.replaced == sword);
    AGI_EXPECT(f.inv.item(kHero, sword)->slot == EquipSlot::None && f.inv.equippedDef(kHero, EquipSlot::MainHand)->id == def::Axe);

    // Armour reaches the combatant through the RPG core, once.
    const f32 healthBefore = f.rpg.resourceMax(f.hero, Resource::Health);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Armor), 0.0f));
    f.inv.equip(kHero, helmet);
    f.inv.equip(kHero, cuirass);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Armor), 80.0f));
    AGI_EXPECT(near(f.rpg.resourceMax(f.hero, Resource::Health), healthBefore + 25.0f));
    AGI_EXPECT(near(f.rpg.resource(f.hero, Resource::Health), healthBefore)); // a larger maximum heals nothing
    f.inv.equip(kHero, helmet); // again: nothing twice
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Armor), 80.0f));

    // What armour does to a blow is the RPG core's rule: 100 / (100 + 80).
    rpg::DamageRequest blow{};
    blow.target = f.hero;
    blow.cause  = rpg::DamageCause::Experiment;
    blow.add(rpg::DamageType::Slashing, 36.0f);
    const rpg::DamageResult hurt = f.rpg.applyDamage(blow);
    AGI_EXPECT(near(hurt.applied, 20.0f, 0.01f));
    report(std::format("armour 80: a blow of 36 takes {:.2f}", hurt.applied));

    // Nullification ends magic, not steel.
    AGI_EXPECT(f.rpg.dispel(f.hero) == 0u && near(f.rpg.stat(f.hero, Stat::Armor), 80.0f));

    // Death ends influences; what is worn stays on. So does a reset, and the
    // one resurrection there is comes back full at the maxima of what is worn.
    blow.components[0].amount = 100000.0f;
    AGI_EXPECT(f.rpg.applyDamage(blow).killed);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Armor), 80.0f));
    AGI_EXPECT(f.rpg.reset(f.hero));
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Armor), 80.0f));
    AGI_EXPECT(near(f.rpg.resource(f.hero, Resource::Health), healthBefore + 25.0f));

    // Taking off, dropping and consuming what is worn all take it off the combatant.
    AGI_EXPECT(f.inv.unequip(kHero, EquipSlot::Head) && near(f.rpg.stat(f.hero, Stat::Armor), 60.0f));
    AGI_EXPECT(f.inv.item(kHero, helmet)->slot == EquipSlot::None);
    const DropResult dropped = f.inv.drop(kHero, cuirass);
    AGI_EXPECT(dropped.status == DropStatus::Dropped && dropped.unequipped);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Armor), 0.0f) && near(f.rpg.resourceMax(f.hero, Resource::Health), healthBefore));
    AGI_EXPECT(f.inv.equipped(kHero, EquipSlot::Chest) == kNoItem);
    f.inv.equip(kHero, helmet);
    AGI_EXPECT(f.inv.remove(kHero, helmet) == 1u && near(f.rpg.stat(f.hero, Stat::Armor), 0.0f));

    // A new combatant (a reload) wears what the holder wears; the old one is bare.
    const ItemId other = f.inv.add(kHero, def::Helmet).item;
    f.inv.equip(kHero, other);
    const CombatantHandle reborn = f.rpg.create();
    AGI_EXPECT(f.inv.bind(kHero, f.rpg, reborn));
    AGI_EXPECT(near(f.rpg.stat(reborn, Stat::Armor), 20.0f) && near(f.rpg.stat(f.hero, Stat::Armor), 0.0f));
    // And in a world that was cleared.
    f.rpg.clear();
    const CombatantHandle again = f.rpg.create();
    AGI_EXPECT(f.inv.bind(kHero, f.rpg, again) && near(f.rpg.stat(again, Stat::Armor), 20.0f));
    AGI_EXPECT(!f.inv.bind(kHero, f.rpg, reborn)); // a combatant that is gone

    // The dead can be dressed (whether they may is the game's rule).
    blow.target = again;
    AGI_EXPECT(f.rpg.applyDamage(blow).killed);
    AGI_EXPECT(f.inv.unequip(kHero, EquipSlot::Head) && near(f.rpg.stat(again, Stat::Armor), 0.0f));
    AGI_EXPECT(f.inv.equip(kHero, other).status == EquipStatus::Equipped && near(f.rpg.stat(again, Stat::Armor), 20.0f));

    AGI_EXPECT(f.inv.removeHolder(kHero) && near(f.rpg.stat(again, Stat::Armor), 0.0f));
    AGI_EXPECT(!f.inv.exists(kHero));
}

void testConsumables() {
    Fixture f;
    const ItemId potions = f.inv.add(kHero, def::Potion, 3).item;
    const ItemId tonics  = f.inv.add(kHero, def::Tonic, 2).item;
    const ItemId sword   = f.inv.add(kHero, def::Sword).item;

    AGI_EXPECT(f.inv.use(kHero, sword).status == UseStatus::NotUsable);
    AGI_EXPECT(f.inv.use(kHero, 4242).status == UseStatus::NotCarried);
    // Full health: nothing to give back, nothing spent.
    AGI_EXPECT(f.inv.use(kHero, potions).status == UseStatus::NothingToDo);
    AGI_EXPECT(f.inv.countOf(kHero, def::Potion) == 3u);

    rpg::DamageRequest blow{};
    blow.target = f.hero;
    blow.cause  = rpg::DamageCause::Experiment;
    blow.add(rpg::DamageType::Blunt, 70.0f);
    f.rpg.applyDamage(blow);
    AGI_EXPECT(near(f.rpg.resource(f.hero, Resource::Health), 30.0f));
    UseResult drunk = f.inv.use(kHero, potions);
    AGI_EXPECT(drunk.status == UseStatus::Used && near(drunk.restored[0], 40.0f) && drunk.left == 2u);
    AGI_EXPECT(near(f.rpg.resource(f.hero, Resource::Health), 70.0f));
    drunk = f.inv.use(kHero, potions); // only 30 fit: the rest is not kept
    AGI_EXPECT(near(drunk.restored[0], 30.0f) && near(f.rpg.resource(f.hero, Resource::Health), 100.0f));
    AGI_EXPECT(f.inv.countOf(kHero, def::Potion) == 1u);

    // A temporary effect: an ordinary one, that runs out, and does not pile up.
    UseResult tonic = f.inv.use(kHero, tonics);
    AGI_EXPECT(tonic.status == UseStatus::Used && tonic.effectApplied);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Strength), 20.0f));
    AGI_EXPECT(near(f.inv.capacity(kHero), 90.0f)); // carried weight follows the Strength of the moment
    tonic = f.inv.use(kHero, tonics);
    AGI_EXPECT(tonic.status == UseStatus::Used && near(f.rpg.stat(f.hero, Stat::Strength), 20.0f));
    AGI_EXPECT(f.inv.item(kHero, tonics) == nullptr); // the last one: the record is gone
    f.rpg.update(31.0f);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::Strength), 10.0f));

    // The dead drink nothing.
    blow.components[0].amount = 100000.0f;
    f.rpg.applyDamage(blow);
    AGI_EXPECT(f.inv.use(kHero, potions).status == UseStatus::Dead && f.inv.countOf(kHero, def::Potion) == 1u);
    f.inv.unbind(kHero);
    AGI_EXPECT(f.inv.use(kHero, potions).status == UseStatus::NoCombatant);
}

void testWorld() {
    Fixture f;
    const BodyHandle bodyA{3u, 1u};
    const BodyHandle bodyB{9u, 2u};
    const BodyHandle bodyC{4u, 7u};

    AGI_EXPECT(f.inv.spawnLoose(999, 1, bodyA) == kNoItem);
    AGI_EXPECT(f.inv.spawnLoose(def::Sword, 2, bodyA) == kNoItem); // two individuals are two records
    AGI_EXPECT(f.inv.spawnLoose(def::Potion, 6, bodyA) == kNoItem); // more than a stack
    const ItemId looseSword   = f.inv.spawnLoose(def::Sword, 1, bodyA);
    const ItemId loosePotions = f.inv.spawnLoose(def::Potion, 4, bodyB);
    AGI_EXPECT(looseSword != kNoItem && loosePotions != kNoItem && f.inv.looseItems().size() == 2u);
    AGI_EXPECT(f.inv.looseOfBody(bodyA)->id == looseSword && f.inv.looseOfBody(bodyB)->id == loosePotions);
    AGI_EXPECT(f.inv.looseOfBody(bodyC) == nullptr && f.inv.looseOfBody({}) == nullptr);
    AGI_EXPECT(f.inv.loose(looseSword)->def == def::Sword);

    // An individual picked up is the same individual.
    TakeResult taken = f.inv.take(kHero, looseSword);
    AGI_EXPECT(taken.status == TakeStatus::Taken && taken.item == looseSword && taken.body == bodyA && taken.left == 0u);
    AGI_EXPECT(f.inv.item(kHero, looseSword) != nullptr && f.inv.loose(looseSword) == nullptr && f.inv.looseOfBody(bodyA) == nullptr);
    AGI_EXPECT(f.inv.take(kHero, looseSword).status == TakeStatus::NotLoose); // not twice
    AGI_EXPECT(f.inv.take(77, loosePotions).status == TakeStatus::UnknownHolder);

    // Interchangeable things join the stacks the holder has.
    f.inv.add(kHero, def::Potion, 3);
    taken = f.inv.take(kHero, loosePotions);
    AGI_EXPECT(taken.status == TakeStatus::Taken && taken.taken == 4u);
    AGI_EXPECT(f.inv.countOf(kHero, def::Potion) == 7u && f.inv.items(kHero).size() == 3u);
    AGI_EXPECT(f.inv.looseItems().empty());

    // Dropping part of a stack makes a new record in the world; the rest stays.
    const ItemId stack = f.inv.firstOf(kHero, def::Potion)->id;
    AGI_EXPECT(f.inv.drop(kHero, stack, 0).status == DropStatus::InvalidCount);
    AGI_EXPECT(f.inv.drop(kHero, stack, 9).status == DropStatus::InvalidCount);
    DropResult dropped = f.inv.drop(kHero, stack, 2);
    AGI_EXPECT(dropped.status == DropStatus::Dropped && dropped.count == 2u && dropped.loose != stack);
    AGI_EXPECT(f.inv.item(kHero, stack)->count == 3u && f.inv.loose(dropped.loose)->count == 2u);
    AGI_EXPECT(f.inv.loose(dropped.loose)->body.isNull()); // the caller gives it a body
    AGI_EXPECT(f.inv.setLooseBody(dropped.loose, bodyC) && f.inv.looseOfBody(bodyC)->id == dropped.loose);
    AGI_EXPECT(f.inv.setLooseBody(dropped.loose, bodyB) && f.inv.looseOfBody(bodyC) == nullptr); // moved, not copied
    AGI_EXPECT(!f.inv.setLooseBody(31337, bodyC));

    // An individual dropped keeps its identity, and is found again by it.
    dropped = f.inv.drop(kHero, looseSword);
    AGI_EXPECT(dropped.status == DropStatus::Dropped && dropped.loose == looseSword);
    AGI_EXPECT(f.inv.item(kHero, looseSword) == nullptr && f.inv.loose(looseSword) != nullptr);
    AGI_EXPECT(f.inv.drop(kHero, looseSword).status == DropStatus::NotCarried);
    AGI_EXPECT(f.inv.take(kHero, looseSword).item == looseSword);

    // What is its bearer's is not dropped.
    const ItemId relic = f.inv.add(kHero, def::Relic).item;
    AGI_EXPECT(f.inv.drop(kHero, relic).status == DropStatus::Bound && f.inv.item(kHero, relic) != nullptr);

    // Weight follows what was taken and what was left.
    const f32 before = f.inv.weight(kHero);
    const ItemId anvil = f.inv.spawnLoose(def::Anvil, 1, bodyA);
    f.inv.take(kHero, anvil);
    AGI_EXPECT(near(f.inv.weight(kHero), before + 70.0f) && f.inv.burdened(kHero));
    f.inv.drop(kHero, anvil);
    AGI_EXPECT(near(f.inv.weight(kHero), before) && !f.inv.burdened(kHero));

    // A full inventory takes what fits and leaves the rest lying there.
    Fixture g;
    g.inv.add(kHero, def::Sword, static_cast<u32>(InventoryWorld::kMaxEntries) - 1u);
    g.inv.add(kHero, def::Potion, 4); // the last record: a stack with room for one
    const ItemId more = g.inv.spawnLoose(def::Potion, 3, bodyA);
    taken = g.inv.take(kHero, more);
    AGI_EXPECT(taken.status == TakeStatus::Partial && taken.taken == 1u && taken.left == 2u && g.inv.loose(more)->count == 2u);
    AGI_EXPECT(g.inv.take(kHero, more).status == TakeStatus::Full);
    const ItemId blade = g.inv.spawnLoose(def::Sword, 1, bodyB);
    AGI_EXPECT(g.inv.take(kHero, blade).status == TakeStatus::Full && g.inv.loose(blade) != nullptr);

    g.inv.clearLoose();
    AGI_EXPECT(g.inv.looseItems().empty() && g.inv.looseOfBody(bodyA) == nullptr);
}

void testLegacies() {
    Fixture f;
    const BodyHandle body{5u, 1u};
    const ItemId blade = f.inv.spawnLoose(def::Legacy, 1, body);

    // Lying in the world, seen by somebody who knows nothing about it.
    Presentation shown = f.inv.present(kHero, blade);
    AGI_EXPECT(shown.valid && shown.name == "Espada antiga" && shown.description == "Aço escuro, sem marca visível.");
    AGI_EXPECT(shown.factCount == 0u && shown.undiscovered == 6u);
    AGI_EXPECT(shown.modifierCount == 1u && shown.modifiers[0].stat == Stat::MaxStamina); // only what is plain to see
    AGI_EXPECT(!f.inv.present(kHero, 999).valid);

    // In the hand: the unseen passive property acts all the same; the latent one sleeps.
    f.inv.take(kHero, blade);
    f.inv.equip(kHero, blade);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::PhysicalPower), 1.1f));
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::ArcanePower), 1.0f));
    AGI_EXPECT(near(f.rpg.resourceMax(f.hero, Resource::Stamina), 105.0f));

    // Discoveries enrich the description, one at a time.
    AGI_EXPECT(f.inv.reveal(kHero, blade, 9) == RevealStatus::NoSuchFact);
    AGI_EXPECT(f.inv.reveal(kHero, blade, 200) == RevealStatus::NoSuchFact);
    AGI_EXPECT(f.inv.reveal(kHero, 999, fact::Maker) == RevealStatus::UnknownItem);
    AGI_EXPECT(f.inv.reveal(42, blade, fact::Maker) == RevealStatus::UnknownHolder);
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Maker) == RevealStatus::Revealed);
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Maker) == RevealStatus::AlreadyKnown);
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Guess) == RevealStatus::Revealed);
    shown = f.inv.present(kHero, blade);
    AGI_EXPECT(shown.factCount == 2u && shown.undiscovered == 4u && shown.name == "Espada antiga");
    AGI_EXPECT(shown.facts[0]->bit == fact::Maker && shown.facts[1]->bit == fact::Guess);

    // New evidence corrects an earlier belief: the belief is no longer presented.
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Origin) == RevealStatus::Revealed);
    shown = f.inv.present(kHero, blade);
    AGI_EXPECT(shown.factCount == 2u && shown.facts[1]->bit == fact::Origin && shown.undiscovered == 3u);

    // Its name, once known, is what it is called.
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Name) == RevealStatus::Revealed);
    AGI_EXPECT(f.inv.present(kHero, blade).name == "Vigia do Norte");

    // Knowing of the passive property changes what is shown, not what it does.
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Balance) == RevealStatus::Revealed);
    AGI_EXPECT(f.inv.present(kHero, blade).modifierCount == 2u && near(f.rpg.stat(f.hero, Stat::PhysicalPower), 1.1f));

    // Knowing of the latent one gives access to a power that was already there.
    AGI_EXPECT(f.inv.reveal(kHero, blade, fact::Oath) == RevealStatus::Revealed);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::ArcanePower), 1.2f));
    shown = f.inv.present(kHero, blade);
    AGI_EXPECT(shown.modifierCount == 3u && shown.undiscovered == 0u && shown.factCount == 5u);
    AGI_EXPECT(f.inv.knownFacts(kHero, blade) == 0b111111u);
    report(std::format("legacy: '{}' -> '{}', {} facts presented, arcane power {:.2f}", shown.def->name, shown.name, shown.factCount,
                       f.rpg.stat(f.hero, Stat::ArcanePower)));

    // Knowledge is the holder's: dropped and found again, the blade is known,
    // and somebody else looking at it sees a dark old sword.
    f.inv.drop(kHero, blade);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::ArcanePower), 1.0f) && near(f.rpg.stat(f.hero, Stat::PhysicalPower), 1.0f));
    AGI_EXPECT(f.inv.present(kHero, blade).name == "Vigia do Norte"); // lying there, recognised
    AGI_EXPECT(f.inv.createHolder(2));
    AGI_EXPECT(f.inv.present(2, blade).name == "Espada antiga" && f.inv.present(2, blade).factCount == 0u);
    f.inv.take(kHero, blade);
    f.inv.equip(kHero, blade);
    AGI_EXPECT(near(f.rpg.stat(f.hero, Stat::ArcanePower), 1.2f));

    // Another individual of the same definition is another thing to learn about.
    const ItemId twin = f.inv.add(kHero, def::Legacy).item;
    AGI_EXPECT(f.inv.knownFacts(kHero, twin) == 0u && f.inv.present(kHero, twin).name == "Espada antiga");

    // The projection itself, for whoever has a definition and a set of facts.
    const ItemDef& truth = *f.inv.catalog().find(def::Legacy);
    AGI_EXPECT(InventoryWorld::project(truth, 0u).undiscovered == 6u);
    AGI_EXPECT(InventoryWorld::project(truth, Catalog::factMask(truth)).name == "Vigia do Norte");
}

[[nodiscard]] std::vector<u8> snapshot(const InventoryWorld& inv, HolderId id) {
    std::vector<u8> bytes;
    AGI_EXPECT(inv.save(id, bytes));
    return bytes;
}

void testPersistence() {
    Fixture f;
    const ItemId sword   = f.inv.add(kHero, def::Sword).item;
    const ItemId helmet  = f.inv.add(kHero, def::Helmet).item;
    const ItemId blade   = f.inv.add(kHero, def::Legacy).item;
    f.inv.add(kHero, def::Potion, 7);
    f.inv.equip(kHero, blade);
    f.inv.equip(kHero, helmet);
    f.inv.reveal(kHero, blade, fact::Name);
    f.inv.reveal(kHero, blade, fact::Oath);
    // Something known about a thing that is no longer carried.
    const ItemId lost = f.inv.add(kHero, def::Legacy).item;
    f.inv.reveal(kHero, lost, fact::Maker);
    f.inv.drop(kHero, lost);
    f.inv.setLooseBody(lost, BodyHandle{8u, 3u});

    std::vector<u8> saved;
    AGI_EXPECT(!f.inv.save(99, saved) && saved.empty());
    saved = snapshot(f.inv, kHero);
    report(std::format("save: {} bytes for {} records and {} known individuals", saved.size(), f.inv.items(kHero).size(), 2));

    // Into another world, with another combatant: the same things, worn the same way.
    {
        Fixture g;
        g.inv.add(kHero, def::Axe); // replaced by what the bytes say
        const RestoreResult result = g.inv.restore(saved);
        AGI_EXPECT(result.status == RestoreStatus::Ok && result.holder == kHero);
        AGI_EXPECT(snapshot(g.inv, kHero) == saved);
        AGI_EXPECT(g.inv.items(kHero).size() == f.inv.items(kHero).size());
        AGI_EXPECT(g.inv.equipped(kHero, EquipSlot::MainHand) == blade && g.inv.equipped(kHero, EquipSlot::Head) == helmet);
        AGI_EXPECT(near(g.rpg.stat(g.hero, Stat::Armor), 20.0f) && near(g.rpg.stat(g.hero, Stat::ArcanePower), 1.2f));
        AGI_EXPECT(g.inv.present(kHero, blade).name == "Vigia do Norte");
        AGI_EXPECT(g.inv.knownFacts(kHero, lost) == 1u); // remembered, though it is not here
        AGI_EXPECT(near(g.inv.weight(kHero), f.inv.weight(kHero)));
        // No identity of the save is issued again.
        AGI_EXPECT(g.inv.add(kHero, def::Sword).item > std::max({sword, helmet, blade, lost}));
        // Restoring twice gives nothing twice.
        AGI_EXPECT(g.inv.restore(saved).status == RestoreStatus::Ok && g.inv.countOf(kHero, def::Potion) == 7u);
        AGI_EXPECT(near(g.rpg.stat(g.hero, Stat::Armor), 20.0f));
    }
    // A holder that did not exist is created.
    {
        InventoryWorld bare;
        registerContent(bare.catalog());
        AGI_EXPECT(bare.restore(saved).status == RestoreStatus::Ok && bare.exists(kHero) && bare.items(kHero).size() == 5u);
    }
    // A thing is in one place: saved as carried, then dropped; restoring takes it out of the world.
    {
        const BodyHandle body{11u, 1u};
        f.inv.drop(kHero, sword);
        f.inv.setLooseBody(sword, body);
        std::vector<BodyHandle> displaced;
        AGI_EXPECT(f.inv.restore(saved, &displaced).status == RestoreStatus::Ok);
        AGI_EXPECT(displaced.size() == 1u && displaced[0] == body);
        AGI_EXPECT(f.inv.loose(sword) == nullptr && f.inv.item(kHero, sword) != nullptr);
        AGI_EXPECT(f.inv.loose(lost) != nullptr); // what the save does not carry stays where it lies
    }

    // Damaged bytes: refused whole, and nothing changes.
    Fixture g;
    g.inv.add(kHero, def::Axe);
    g.inv.equip(kHero, g.inv.items(kHero)[0].id);
    const std::vector<u8> untouched = snapshot(g.inv, kHero);
    u32 refused = 0;
    for (usize length = 0; length < saved.size(); ++length) {
        const RestoreResult result = g.inv.restore(std::span<const u8>(saved.data(), length));
        refused += result.status != RestoreStatus::Ok ? 1u : 0u;
    }
    AGI_EXPECT(refused == saved.size());
    u32 flipsRefused = 0;
    for (usize byte = 0; byte < saved.size(); ++byte) {
        for (u32 bit = 0; bit < 8u; ++bit) {
            std::vector<u8> damaged = saved;
            damaged[byte] ^= static_cast<u8>(1u << bit);
            flipsRefused += g.inv.restore(damaged).status != RestoreStatus::Ok ? 1u : 0u;
        }
    }
    AGI_EXPECT(flipsRefused == saved.size() * 8u);
    AGI_EXPECT(snapshot(g.inv, kHero) == untouched);
    report(std::format("damaged saves: {} truncations and {} flipped bits refused, nothing changed", refused, flipsRefused));

    // Bytes that are well formed and say something that cannot be. The
    // checksum is recomputed, so each is refused for what it says.
    const auto resealed = [&](usize offset, u8 value) {
        std::vector<u8> bytes = saved;
        bytes[offset]         = value;
        u64 hash              = 14695981039346656037ull;
        for (usize i = 0; i + 8u < bytes.size(); ++i) {
            hash ^= bytes[i];
            hash *= 1099511628211ull;
        }
        for (u32 i = 0; i < 8u; ++i) {
            bytes[bytes.size() - 8u + i] = static_cast<u8>(hash >> (8u * i));
        }
        return bytes;
    };
    constexpr usize kFirstRecord = 4 + 2 + 2 + 8 + 8 + 2;
    AGI_EXPECT(g.inv.restore(resealed(4, 9)).status == RestoreStatus::BadVersion);
    AGI_EXPECT(g.inv.restore(resealed(6, 1)).status == RestoreStatus::BadLayout);                          // reserved
    AGI_EXPECT(g.inv.restore(resealed(8, 0)).status == RestoreStatus::BadHolder);                          // holder 0
    AGI_EXPECT(g.inv.restore(resealed(kFirstRecord + 8, 0xEE)).status == RestoreStatus::UnknownDefinition); // a definition nobody registered
    AGI_EXPECT(g.inv.restore(resealed(kFirstRecord + 12, 5)).status == RestoreStatus::InvalidValue);        // five of an individual
    AGI_EXPECT(g.inv.restore(resealed(kFirstRecord + 16, 1)).status == RestoreStatus::InvalidValue);        // a sword on the head
    AGI_EXPECT(g.inv.restore(resealed(kFirstRecord + 17, static_cast<u8>(sword))).status == RestoreStatus::Duplicate); // the helmet takes the sword's identity
    AGI_EXPECT(g.inv.restore(resealed(kFirstRecord, 0)).status == RestoreStatus::InvalidValue);             // item 0
    AGI_EXPECT(snapshot(g.inv, kHero) == untouched);
    AGI_EXPECT(g.inv.restore({}).status == RestoreStatus::TooShort);
}

// v0.6.5: handing things to another holder (returning what was taken, a
// potion given to somebody hurt), and a save that says the player carries
// what another holder has now.
void testGiving() {
    Fixture f;
    constexpr HolderId kOther = 2;
    const CombatantHandle other = f.rpg.create();
    AGI_EXPECT(f.inv.createHolder(kOther) && f.inv.bind(kOther, f.rpg, other));
    const ItemId helm = f.inv.add(kHero, def::Helmet).item;
    AGI_EXPECT(f.inv.equip(kHero, helm).status == EquipStatus::Equipped);
    f.inv.reveal(kHero, helm, 0); // nothing to reveal on a helmet: knowledge is the holder's anyway
    const f32 armour = f.rpg.stat(f.hero, Stat::Armor);
    const GiveResult given = f.inv.give(kHero, kOther, helm);
    AGI_EXPECT(given.status == GiveStatus::Given && given.item == helm && given.unequipped); // the same individual
    AGI_EXPECT(f.inv.item(kHero, helm) == nullptr && f.inv.item(kOther, helm) != nullptr);
    AGI_EXPECT(f.inv.equipped(kHero, EquipSlot::Head) == kNoItem && f.rpg.stat(f.hero, Stat::Armor) < armour);
    AGI_EXPECT(f.inv.give(kHero, kOther, helm).status == GiveStatus::NotCarried);
    AGI_EXPECT(f.inv.give(kHero, kHero, helm).status == GiveStatus::UnknownHolder);
    AGI_EXPECT(f.inv.give(kHero, 99, helm).status == GiveStatus::UnknownHolder);
    // Part of a stack joins the receiver's stacks; the rest stays.
    const ItemId potions = f.inv.add(kHero, def::Potion, 5).item;
    const GiveResult two = f.inv.give(kHero, kOther, potions, 2);
    AGI_EXPECT(two.status == GiveStatus::Given && two.given == 2u && f.inv.countOf(kHero, def::Potion) == 3u && f.inv.countOf(kOther, def::Potion) == 2u);
    AGI_EXPECT(f.inv.give(kHero, kOther, potions, 0).status == GiveStatus::InvalidCount);
    AGI_EXPECT(f.inv.give(kHero, kOther, potions, 4).status == GiveStatus::InvalidCount);
    // And the receiver can use what it was given, on its own combatant.
    f.rpg.applyDamage([&] { rpg::DamageRequest r{}; r.target = other; r.add(rpg::DamageType::Blunt, 60.0f); return r; }());
    const f32 hurt = f.rpg.resource(other, Resource::Health);
    AGI_EXPECT(f.inv.use(kOther, two.item).status == UseStatus::Used && f.rpg.resource(other, Resource::Health) > hurt);
    // A bound thing is nobody else's.
    const ItemId relic = f.inv.add(kHero, def::Relic).item;
    AGI_EXPECT(f.inv.give(kHero, kOther, relic).status == GiveStatus::Bound);

    // The player saved while carrying the axe; then it was given away; then
    // the save is loaded: the axe is in one bag, the player's.
    const ItemId axe = f.inv.add(kHero, def::Axe).item;
    std::vector<u8> bytes;
    AGI_EXPECT(f.inv.save(kHero, bytes));
    AGI_EXPECT(f.inv.give(kHero, kOther, axe).status == GiveStatus::Given);
    AGI_EXPECT(f.inv.equip(kOther, axe).status == EquipStatus::Equipped);
    AGI_EXPECT(f.inv.restore(bytes).status == RestoreStatus::Ok);
    AGI_EXPECT(f.inv.item(kHero, axe) != nullptr && f.inv.item(kOther, axe) == nullptr);
    AGI_EXPECT(f.inv.equipped(kOther, EquipSlot::MainHand) == kNoItem);
    AGI_EXPECT(f.inv.item(kOther, helm) != nullptr); // what the save does not mention stays where it is
}

void testSteadyStateAllocations() {
    Fixture f;
    const ItemId blade = f.inv.add(kHero, def::Legacy).item;
    const ItemId helm  = f.inv.add(kHero, def::Helmet).item;
    f.inv.add(kHero, def::Potion, 9);
    f.inv.equip(kHero, blade);
    f.inv.reveal(kHero, blade, fact::Name);
    const BodyHandle body{21u, 1u};
    const ItemId loose = f.inv.spawnLoose(def::Sword, 1, body);
    u32 sink           = 0;
    const auto frame = [&](int i) {
        f.inv.update();
        sink += f.inv.present(kHero, blade).factCount + f.inv.present(kHero, loose).modifierCount;
        sink += f.inv.looseOfBody(body) != nullptr ? 1u : 0u;
        sink += f.inv.burdened(kHero) ? 1u : 0u;
        sink += static_cast<u32>(f.inv.items(kHero).size()) + f.inv.countOf(kHero, def::Potion);
        if ((i % 5) == 0) { // gear changed now and then: effects come and go, nothing grows
            f.inv.equip(kHero, helm);
            f.inv.unequip(kHero, EquipSlot::Head);
        }
        f.rpg.update(1.0f / 120.0f);
    };
    for (int i = 0; i < 200; ++i) {
        frame(i);
    }
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int i = 200; i < 6200; ++i) {
        frame(i);
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("6000 ticks of update, presentation, queries and gear changes: {} allocations{} (sink {})", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)", sink));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

void bench() {
    Fixture f;
    const ItemId blade = f.inv.add(kHero, def::Legacy).item;
    f.inv.add(kHero, def::Potion, 9);
    f.inv.add(kHero, def::Sword, 40);
    f.inv.equip(kHero, blade);
    f.inv.reveal(kHero, blade, fact::Name);
    constexpr int kRounds = 2'000'000;
    u32 sink              = 0;
    auto t0               = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; ++i) {
        f.inv.update();
    }
    const f64 updateNs = std::chrono::duration<f64, std::nano>(std::chrono::steady_clock::now() - t0).count() / kRounds;
    t0                 = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; ++i) {
        sink += f.inv.present(kHero, blade).factCount;
    }
    const f64 presentNs = std::chrono::duration<f64, std::nano>(std::chrono::steady_clock::now() - t0).count() / kRounds;
    std::cout << std::format("update() {:.1f} ns, present() {:.1f} ns (43 records carried; sink {})\n", updateNs, presentNs, sink);
}

} // namespace

int main(int argc, char** argv) {
    bool benchOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        } else if (std::strcmp(argv[i], "--bench") == 0) {
            benchOnly = true;
        }
    }
    if (benchOnly) {
        bench();
        return 0;
    }
    testCatalog();
    testCarrying();
    testWeightAndBurden();
    testEquipment();
    testConsumables();
    testWorld();
    testLegacies();
    testPersistence();
    testGiving();
    testSteadyStateAllocations();
    if (g_failures != 0) {
        std::cerr << g_failures << " inventory test failure(s)\n";
        return 1;
    }
    std::cout << "All inventory tests passed.\n";
    return 0;
}
