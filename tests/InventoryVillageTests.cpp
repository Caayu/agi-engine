// v0.6.4 Inventory & Equipment played in the real village, without a window,
// through the game logic the executable runs (ArcanaGame on the real .scene).
//
//   scene        the items the .scene places: found by name, weighed, at rest
//   pickup       E on the item under the crosshair: in the bag, off the ground
//   weapons      the same blow with each weapon and with the fist; what the
//                kind of damage changes; the swords of v0.6 as items
//   armour       worn effects of the RPG core: defence, speed, resistance;
//                through defeat, reset and a reload of the scene
//   consumables  health, mana, stamina, a temporary effect, nothing wasted
//   drop         a dropped thing is a body that weighs what the item weighs;
//                the same individual when picked up again; artifacts stay
//   burden       more than can be carried: slower, no running, until it is not
//   legacy       an object with a history: what is shown before and after each
//                discovery, a property that acts unseen, one that wakes
//   persistence  saved, changed, restored; damaged bytes; a thing in one place
//   physics      an item is a rigid body: held by telekinesis, then picked up
//   steady       no allocation per tick with items around
//
// `--report` prints the measurements, `--only NAME` runs one group, `--bench`
// times the game's tick with the crosshair on an item.

#include "VillageYardHarness.hpp"

#include <chrono>

namespace {

using inventory::EquipSlot;
using inventory::ItemId;
using rpg::Resource;
using rpg::Stat;

constexpr inventory::HolderId H = kPlayerHolder;

[[nodiscard]] inventory::InventoryWorld& bag(Yard& y) { return y.game.inventory(); }
[[nodiscard]] f32 stat(const Yard& y, Stat s) { return y.game.rpg().stat(y.game.player(), s); }
[[nodiscard]] f32 vital(const Yard& y, Resource r) { return y.game.rpg().resource(y.game.player(), r); }
[[nodiscard]] ItemId carried(Yard& y, inventory::DefId def) {
    const inventory::CarriedItem* entry = bag(y).firstOf(H, def);
    return entry != nullptr ? entry->id : inventory::kNoItem;
}
[[nodiscard]] bool said(const Yard& y, std::string_view words) { return y.game.message().find(words) != std::string::npos; }

// In front of a body of the scene, looking at it.
void approach(Yard& y, BodyHandle body, f32 distance = 1.5f) {
    const Vec3 at = y.body(body).position;
    y.stand({at.x, at.y + 0.05f, at.z - distance});
    y.lookAt(y.body(body).position);
    y.run(0.1f); // the game sees what the crosshair is on (it looks 20 times a second)
}
void approach(Yard& y, std::string_view name, f32 distance = 1.5f) { approach(y, y.find(name), distance); }

bool takeNamed(Yard& y, std::string_view name) {
    const BodyHandle body = y.find(name);
    if (!y.world.isAlive(body)) {
        return false;
    }
    approach(y, body);
    const inventory::LooseItem* loose = bag(y).looseOfBody(body);
    if (loose == nullptr || y.game.aimedItem() != loose->id) {
        return false;
    }
    y.press(&PlayerCommands::takeItem);
    return !y.world.isAlive(body);
}

void standBefore(Yard& y, std::string_view name, f32 distance = 1.65f) {
    const Vec3 at = y.body(name).position;
    y.stand({at.x, 2.45f, at.z - distance});
    y.lookAt(at + Vec3{0.0f, 0.4f, 0.0f});
}
[[nodiscard]] f32 healthOf(const Yard& y, std::string_view name) {
    return y.game.rpg().get(y.target(name)->combatant)->resource(Resource::Health);
}

// One light blow on a target, from rest: the health it took.
[[nodiscard]] f32 blowOn(Yard& y, std::string_view target) {
    y.press(&PlayerCommands::resetExperiment); // everybody whole and rested
    standBefore(y, target);
    const f32 before = healthOf(y, target);
    y.press(&PlayerCommands::lightAttack);
    y.run(0.8f);
    return before - healthOf(y, target);
}

// ---------------------------------------------------------------------------
void testScene() {
    report("\n== The items the scene places ==");
    u32 count = 0;
    AGI_EXPECT(itemOfSceneName("item_health_potion_1", count) == item::HealthPotion && count == 1u);
    AGI_EXPECT(itemOfSceneName("item_bread_x3_1", count) == item::Bread && count == 3u);
    AGI_EXPECT(itemOfSceneName("item_iron_ingot_x4", count) == item::IronIngot && count == 4u);
    AGI_EXPECT(itemOfSceneName("item_dagger", count) == item::Dagger && count == 1u);
    AGI_EXPECT(itemOfSceneName("item_iron_helm_x", count) == item::IronHelm && count == 1u); // not a count: a name
    AGI_EXPECT(itemOfSceneName("item_iron_helmet_1", count) == inventory::kNoDef);           // a key is a whole word
    AGI_EXPECT(itemOfSceneName("item_nothing_1", count) == inventory::kNoDef);
    AGI_EXPECT(itemOfSceneName("arcana_target_1", count) == inventory::kNoDef);

    Yard y;
    AGI_EXPECT(y.ok);
    const std::span<const inventory::LooseItem> loose = bag(y).looseItems();
    u32 placed = 0;
    for (const SceneBodyInfo& info : y.bodies) {
        placed += (info.role == SceneObjectRole::Dynamic && itemOfSceneName(info.name, count) != inventory::kNoDef) ? 1u : 0u;
    }
    AGI_EXPECT(placed >= 20u && loose.size() == placed);
    // Every one of them is a body that weighs what the item weighs.
    f32 heaviest = 0.0f;
    for (const inventory::LooseItem& l : loose) {
        const inventory::ItemDef* def = bag(y).catalog().find(l.def);
        const RigidBody* body         = y.world.getBody(l.body);
        AGI_EXPECT(def != nullptr && body != nullptr && body->type == BodyType::Dynamic);
        if (def != nullptr && body != nullptr) {
            const f32 kilograms = std::max(def->weight * static_cast<f32>(l.count), 0.5f);
            AGI_EXPECT(near(body->mass, kilograms, 1.0e-3f * kilograms));
            heaviest = std::max(heaviest, body->mass);
            AGI_EXPECT(itemVisual(def->visual) != nullptr && y.manifest.findArchetype(itemVisual(def->visual)->archetype) != nullptr);
        }
    }
    AGI_EXPECT(bag(y).looseOfBody(y.find("item_bread_x3_1"))->count == 3u);
    AGI_EXPECT(near(y.body("item_iron_ingot_x4_1").mass, 24.0f, 0.05f) && near(y.body("item_anvil_1").mass, 45.0f, 0.05f));
    // They come to rest where they were put.
    y.run(4.0f);
    u32 awake = 0;
    for (const inventory::LooseItem& l : bag(y).looseItems()) {
        const RigidBody& body = y.body(l.body);
        awake += body.isSleeping ? 0u : 1u;
        AGI_EXPECT(body.position.y > -0.2f && body.position.y < 3.0f);
    }
    AGI_EXPECT(awake == 0u);
    // The bench character starts with the four swords of v0.6, the steel one in the hand.
    AGI_EXPECT(bag(y).items(H).size() == 4u && y.game.armed() && y.game.sword() == Sword::Steel);
    AGI_EXPECT(bag(y).equipped(H, EquipSlot::MainHand) == carried(y, item::SteelSword));
    AGI_EXPECT(near(bag(y).weight(H), 12.0f, 1.0e-3f) && near(bag(y).capacity(H), 60.0f, 1.0e-3f) && stat(y, Stat::Armor) == 0.0f);
    report(std::format("{} items placed, heaviest {:.1f} kg, {} awake after 4 s", placed, heaviest, awake));
    report(y.game.describeInventory());
}

void testPickUp() {
    report("\n== Picking up ==");
    Yard y;
    y.run(1.0f);
    const usize bodies = y.world.bodyCount();
    const usize lying  = bag(y).looseItems().size();

    // Too far: nothing is under the crosshair, and the command does nothing.
    const BodyHandle potion = y.find("item_health_potion_1");
    approach(y, potion, 6.0f);
    AGI_EXPECT(y.game.aimedItem() == inventory::kNoItem);
    y.press(&PlayerCommands::takeItem);
    AGI_EXPECT(y.world.isAlive(potion) && bag(y).countOf(H, item::HealthPotion) == 0u);

    AGI_EXPECT(takeNamed(y, "item_health_potion_1"));
    AGI_EXPECT(bag(y).countOf(H, item::HealthPotion) == 1u && said(y, "você pegou Poção de vida"));
    AGI_EXPECT(y.world.bodyCount() == bodies - 1u && bag(y).looseItems().size() == lying - 1u);
    AGI_EXPECT(y.game.aimedItem() == inventory::kNoItem);
    y.press(&PlayerCommands::takeItem); // nothing there any more
    AGI_EXPECT(bag(y).countOf(H, item::HealthPotion) == 1u && y.world.bodyCount() == bodies - 1u);

    // A stack placed as one object comes as one record.
    AGI_EXPECT(takeNamed(y, "item_bread_x3_1"));
    AGI_EXPECT(bag(y).countOf(H, item::Bread) == 3u && bag(y).items(H).size() == 6u && said(y, "(3)"));

    // An individual is the same individual in the bag as it was on the ground.
    const ItemId dagger = bag(y).looseOfBody(y.find("item_dagger_1"))->id;
    AGI_EXPECT(takeNamed(y, "item_dagger_1"));
    AGI_EXPECT(bag(y).item(H, dagger) != nullptr && bag(y).item(H, dagger)->def == item::Dagger);
    AGI_EXPECT(near(bag(y).weight(H), 12.0f + 0.4f + 0.9f + 0.8f, 1.0e-3f));
    report(std::format("three pickups: {} records, {:.1f} kg, {} bodies fewer", bag(y).items(H).size(), bag(y).weight(H),
                       bodies - y.world.bodyCount()));
}

void testWeapons() {
    report("\n== Weapons: the same blow with each ==");
    Yard y;
    y.run(1.0f);
    const CombatRules& rules = y.game.config().rules;
    y.game.giveBenchKit();

    // The steel sword is the blade of v0.6: same damage, same price.
    AGI_EXPECT(near(blowOn(y, "arcana_target_2"), rules.lightDamage, 1.0e-3f));
    struct Row {
        inventory::DefId def;
        f32              scale;
        rpg::DamageType  type;
    };
    const Row rows[] = {{item::IronAxe, 1.30f, rpg::DamageType::Slashing},
                        {item::IronMace, 1.20f, rpg::DamageType::Blunt},
                        {item::Dagger, 0.65f, rpg::DamageType::Piercing},
                        {item::OldSword, 1.10f, rpg::DamageType::Slashing}};
    for (const Row& row : rows) {
        AGI_EXPECT(y.game.activateItem(carried(y, row.def)).action == ItemAction::Equipped);
        AGI_EXPECT(y.game.armed() && y.game.sword() == Sword::Steel); // an ordinary weapon is no artifact
        AGI_EXPECT(y.game.weapon().damage == row.type && near(y.game.weapon().damageScale, row.scale, 1.0e-4f));
        y.press(&PlayerCommands::resetExperiment);
        standBefore(y, "arcana_target_2");
        const f32 price   = y.game.blowStamina(y.game.weapon(), false);
        const f32 stamina = vital(y, Resource::Stamina);
        const f32 health  = healthOf(y, "arcana_target_2");
        const f32 power   = stat(y, Stat::PhysicalPower);
        y.press(&PlayerCommands::lightAttack);
        AGI_EXPECT(near(stamina - vital(y, Resource::Stamina), price, 0.05f)); // paid when the blow begins, at the weapon's price
        y.run(0.8f);
        const f32 taken = health - healthOf(y, "arcana_target_2");
        AGI_EXPECT(near(taken, y.game.blowDamage(y.game.weapon(), false) * power, 0.05f));
        AGI_EXPECT(near(y.game.blowDamage(y.game.weapon(), false), rules.lightDamage * row.scale, 1.0e-3f));
        report(std::format("{:<18} {:>5.1f} of damage ({}), {:>5.1f} of stamina", bag(y).catalog().find(row.def)->name, taken,
                           rpg::damageTypeName(row.type), price));
    }
    // The kind of damage is the weapon's: what is weak to a cut is not weak to a mace.
    AGI_EXPECT(y.game.activateItem(carried(y, item::IronAxe)).done());
    const f32 axeOnVulnerable = blowOn(y, "arcana_target_4");
    AGI_EXPECT(y.game.activateItem(carried(y, item::IronMace)).done());
    const f32 maceOnVulnerable = blowOn(y, "arcana_target_4");
    const f32 maceOnCommon     = blowOn(y, "arcana_target_2");
    AGI_EXPECT(near(maceOnVulnerable, maceOnCommon, 0.05f) && axeOnVulnerable > 1.9f * maceOnCommon);
    report(std::format("target weak to cuts: axe {:.1f}, mace {:.1f} (mace on a common target {:.1f})", axeOnVulnerable, maceOnVulnerable,
                       maceOnCommon));

    // Taking the weapon off: the fist. Blunt, a share of a blade's damage, and no cut of energy.
    AGI_EXPECT(y.game.activateItem(carried(y, item::IronMace)).action == ItemAction::Unequipped);
    AGI_EXPECT(!y.game.armed() && y.game.weapon().damage == rpg::DamageType::Blunt && y.game.sword() == Sword::Steel);
    const f32 fist = blowOn(y, "arcana_target_2");
    AGI_EXPECT(near(fist, rules.lightDamage * rules.unarmedDamageScale * stat(y, Stat::PhysicalPower), 0.05f));
    y.select(Ability::EnergySlash);
    const f32 mana = vital(y, Resource::Mana);
    y.press(&PlayerCommands::cast);
    y.run(0.6f);
    AGI_EXPECT(y.active(ManifestationKind::EnergySlash) == 0u && vital(y, Resource::Mana) >= mana);
    report(std::format("fist: {:.1f} of damage; energy slash with nothing in the hand: refused", fist));

    // The swords of v0.6 are items: the cycle goes round the ones carried.
    y.press(&PlayerCommands::nextSword);
    AGI_EXPECT(y.game.armed() && y.game.sword() == Sword::Nullifier);
    AGI_EXPECT(bag(y).equipped(H, EquipSlot::MainHand) == carried(y, item::NullifierSword));
    AGI_EXPECT(y.game.equipSword(Sword::Steel) && y.game.sword() == Sword::Steel);
    AGI_EXPECT(y.game.dropItem(carried(y, item::SteelSword)).action == ItemAction::Dropped && !y.game.armed());
    AGI_EXPECT(!y.game.equipSword(Sword::Steel)); // not carried any more
    y.select(Sword::Absorber);
    AGI_EXPECT(y.game.sword() == Sword::Absorber);
    y.press(&PlayerCommands::nextSword); // round: absorber -> (no steel) -> nullifier
    AGI_EXPECT(y.game.sword() == Sword::Nullifier);
}

void testArmour() {
    report("\n== Armour ==");
    Yard y;
    y.run(1.0f);
    y.game.giveBenchKit();
    const auto slashed = [&](f32 amount) {
        rpg::DamageRequest blow{};
        blow.target = y.game.player();
        blow.cause  = rpg::DamageCause::Experiment;
        blow.add(rpg::DamageType::Slashing, amount);
        return y.game.rpg().applyDamage(blow);
    };
    const f32 bare = slashed(30.0f).applied;
    for (const inventory::DefId def : {item::IronHelm, item::IronCuirass, item::IronGauntlets, item::LeatherBoots}) {
        AGI_EXPECT(y.game.activateItem(carried(y, def)).action == ItemAction::Equipped);
    }
    AGI_EXPECT(near(stat(y, Stat::Armor), 22.0f + 70.0f + 12.0f + 6.0f, 1.0e-3f));
    AGI_EXPECT(near(stat(y, Stat::MoveSpeed), 0.98f, 1.0e-4f)); // the cuirass weighs on the steps, the boots help
    const f32 clad = slashed(30.0f).applied;
    AGI_EXPECT(near(bare, 30.0f, 1.0e-3f) && near(clad, 30.0f * 100.0f / 210.0f, 0.01f));
    y.tick();
    AGI_EXPECT(near(y.character->modifiers().speedScale, 0.98f, 1.0e-4f)); // and it reaches the legs
    report(std::format("a blow of 30: {:.2f} bare, {:.2f} in iron (defence {:.0f}), speed x{:.2f}", bare, clad, stat(y, Stat::Armor),
                       stat(y, Stat::MoveSpeed)));

    // The bench's blow goes through the same path, and says what the defence made of it.
    y.press(&PlayerCommands::benchRestore);
    const f32 beforeBlow = vital(y, Resource::Health);
    AGI_EXPECT(near(y.game.rpg().physicalFactor(y.game.player()), 100.0f / 210.0f, 1.0e-4f));
    y.game.benchBlow();
    AGI_EXPECT(near(beforeBlow - vital(y, Resource::Health), y.game.config().rules.benchBlowDamage * 100.0f / 210.0f, 0.01f));
    AGI_EXPECT(said(y, "defesa física 110") && said(y, "passa 48%"));
    // What armour is not for: an arcane hit of the same size takes all of it.
    {
        rpg::DamageRequest arcane{};
        arcane.target = y.game.player();
        arcane.cause  = rpg::DamageCause::Experiment;
        arcane.add(rpg::DamageType::Arcane, 30.0f);
        AGI_EXPECT(near(y.game.rpg().applyDamage(arcane).applied, 30.0f, 1.0e-3f));
    }

    // Another thing for the same place takes its place, as a whole.
    AGI_EXPECT(y.game.activateItem(carried(y, item::RuneCloak)).action == ItemAction::Equipped);
    AGI_EXPECT(near(stat(y, Stat::Armor), 22.0f + 6.0f + 12.0f + 6.0f, 1.0e-3f) && near(stat(y, Stat::ResistFrost), 0.40f, 1.0e-4f));
    AGI_EXPECT(bag(y).item(H, carried(y, item::IronCuirass))->slot == EquipSlot::None);
    AGI_EXPECT(y.game.activateItem(carried(y, item::IronCuirass)).action == ItemAction::Equipped && stat(y, Stat::ResistFrost) == 0.0f);

    // Defeat ends influences, not what is worn; the defeated change nothing; the reset finds them dressed.
    const f32 maxHealth = y.game.rpg().resourceMax(y.game.player(), Resource::Health);
    slashed(100000.0f);
    y.tick();
    AGI_EXPECT(y.game.isDefeated() && near(stat(y, Stat::Armor), 110.0f, 1.0e-3f));
    AGI_EXPECT(!y.game.activateItem(carried(y, item::IronHelm)).done() && !y.game.dropItem(carried(y, item::IronHelm)).done());
    AGI_EXPECT(bag(y).item(H, carried(y, item::IronHelm))->slot == EquipSlot::Head);
    y.press(&PlayerCommands::resetExperiment);
    AGI_EXPECT(!y.game.isDefeated() && near(stat(y, Stat::Armor), 110.0f, 1.0e-3f) && vital(y, Resource::Health) == maxHealth);
    AGI_EXPECT(bag(y).items(H).size() > 10u); // a reset of the yard is not a reset of the bag

    // A reload of the scene: a new combatant, the same character, wearing the same.
    const usize records = bag(y).items(H).size();
    const usize lying   = bag(y).looseItems().size();
    const rpg::CombatantHandle old = y.game.player();
    y.load();
    AGI_EXPECT(y.game.player() != old && bag(y).items(H).size() == records && bag(y).looseItems().size() == lying);
    AGI_EXPECT(near(stat(y, Stat::Armor), 110.0f, 1.0e-3f) && near(stat(y, Stat::MoveSpeed), 0.98f, 1.0e-4f));
    AGI_EXPECT(y.game.armed() && y.game.sword() == Sword::Steel);

    // Taken off, piece by piece, down to nothing.
    for (const inventory::DefId def : {item::IronHelm, item::IronCuirass, item::IronGauntlets, item::LeatherBoots}) {
        AGI_EXPECT(y.game.activateItem(carried(y, def)).action == ItemAction::Unequipped);
    }
    AGI_EXPECT(stat(y, Stat::Armor) == 0.0f && near(stat(y, Stat::MoveSpeed), 1.0f, 1.0e-5f));
}

void testConsumables() {
    report("\n== Consumables ==");
    Yard y;
    y.run(1.0f);
    y.game.giveBenchKit();
    AGI_EXPECT(bag(y).countOf(H, item::HealthPotion) == 2u);
    // Whole and rested: nothing to give back, nothing spent.
    AGI_EXPECT(!y.game.activateItem(carried(y, item::HealthPotion)).done() && bag(y).countOf(H, item::HealthPotion) == 2u);
    AGI_EXPECT(!y.game.activateItem(carried(y, item::ManaPotion)).done() && !y.game.activateItem(carried(y, item::Bread)).done());

    rpg::DamageRequest blow{};
    blow.target = y.game.player();
    blow.cause  = rpg::DamageCause::Experiment;
    blow.add(rpg::DamageType::Blunt, 70.0f);
    y.game.rpg().applyDamage(blow);
    y.press(&PlayerCommands::benchDrain); // mana and stamina to zero
    const f32 health = vital(y, Resource::Health), mana = vital(y, Resource::Mana), stamina = vital(y, Resource::Stamina);
    AGI_EXPECT(y.game.activateItem(carried(y, item::HealthPotion)).action == ItemAction::Used);
    AGI_EXPECT(near(vital(y, Resource::Health), health + 50.0f, 0.01f) && bag(y).countOf(H, item::HealthPotion) == 1u);
    AGI_EXPECT(said(y, "você usou Poção de vida") && said(y, "+50 de vida"));
    AGI_EXPECT(y.game.activateItem(carried(y, item::ManaPotion)).action == ItemAction::Used);
    AGI_EXPECT(near(vital(y, Resource::Mana), mana + 60.0f, 0.01f));
    AGI_EXPECT(y.game.activateItem(carried(y, item::StaminaDraught)).action == ItemAction::Used);
    AGI_EXPECT(near(vital(y, Resource::Stamina), stamina + 70.0f, 0.01f));
    const f32 beforeBread = vital(y, Resource::Health);
    AGI_EXPECT(y.game.activateItem(carried(y, item::Bread)).action == ItemAction::Used);
    AGI_EXPECT(near(vital(y, Resource::Health), beforeBread + 12.0f, 0.01f) && near(vital(y, Resource::Stamina), stamina + 95.0f, 0.01f));
    report(std::format("after a potion of each and a loaf: health {:.0f}, mana {:.0f}, stamina {:.0f}", vital(y, Resource::Health),
                       vital(y, Resource::Mana), vital(y, Resource::Stamina)));

    // The last of a stack: the record is gone, and so is its weight.
    const f32 weight = bag(y).weight(H);
    AGI_EXPECT(y.game.activateItem(carried(y, item::HealthPotion)).action == ItemAction::Used);
    AGI_EXPECT(carried(y, item::HealthPotion) == inventory::kNoItem && near(bag(y).weight(H), weight - 0.4f, 1.0e-3f));

    // A temporary effect: Strength for a minute, and with it what can be carried and how hard a blow lands.
    AGI_EXPECT(y.game.activateItem(carried(y, item::StrengthElixir)).action == ItemAction::Used);
    y.tick();
    AGI_EXPECT(near(stat(y, Stat::Strength), 16.0f, 1.0e-3f) && near(bag(y).capacity(H), 78.0f, 1.0e-3f));
    AGI_EXPECT(near(stat(y, Stat::PhysicalPower), 1.18f, 1.0e-3f));
    y.run(61.0f);
    AGI_EXPECT(near(stat(y, Stat::Strength), 10.0f, 1.0e-3f) && near(bag(y).capacity(H), 60.0f, 1.0e-3f));
    // Things that are neither worn nor used say so.
    AGI_EXPECT(!y.game.activateItem(carried(y, item::CoinPouch)).done());
    AGI_EXPECT(!y.game.activateItem(987654u).done());
}

void testDropAndTake() {
    report("\n== Dropping, and picking up again ==");
    {
        Yard fresh; // no tick yet: nobody knows where the player stands
        AGI_EXPECT(!fresh.game.dropItem(carried(fresh, item::SteelSword)).done() && fresh.game.armed());
    }
    Yard y;
    y.stand({0.0f, 0.05f, -14.0f});
    y.look({0.0f, -0.2f, 1.0f});
    y.tick();
    y.game.giveBenchKit();
    const usize bodies = y.world.bodyCount();
    const usize lying  = bag(y).looseItems().size();

    // An artifact is its bearer's.
    AGI_EXPECT(!y.game.dropItem(carried(y, item::NullifierSword)).done() && carried(y, item::NullifierSword) != inventory::kNoItem);
    AGI_EXPECT(y.world.bodyCount() == bodies);

    const ItemId dagger = carried(y, item::Dagger);
    AGI_EXPECT(y.game.dropItem(dagger).action == ItemAction::Dropped && said(y, "você largou Adaga"));
    AGI_EXPECT(bag(y).item(H, dagger) == nullptr && bag(y).looseItems().size() == lying + 1u && y.world.bodyCount() == bodies + 1u);
    const BodyHandle body = bag(y).loose(dagger)->body;
    AGI_EXPECT(y.world.isAlive(body) && near(y.body(body).mass, 0.8f, 1.0e-3f));
    const Vec3 dropped = y.body(body).position;
    AGI_EXPECT(dropped.z > -14.0f + 0.5f && dropped.z < -14.0f + 1.6f && std::fabs(dropped.x) < 0.3f); // in front, not on the feet
    y.run(2.0f);
    AGI_EXPECT(y.body(body).position.y < 0.3f && y.body(body).position.y > -0.05f); // it fell and lies on the ground
    report(std::format("dagger dropped at ({:.2f}, {:.2f}, {:.2f}), at rest at ({:.2f}, {:.2f}, {:.2f}), {:.1f} kg", dropped.x, dropped.y,
                       dropped.z, y.body(body).position.x, y.body(body).position.y, y.body(body).position.z, y.body(body).mass));
    // Picked up again, it is the same dagger.
    approach(y, body);
    AGI_EXPECT(y.game.aimedItem() == dagger);
    y.press(&PlayerCommands::takeItem);
    AGI_EXPECT(bag(y).item(H, dagger) != nullptr && !y.world.isAlive(body) && y.world.bodyCount() == bodies);

    // Part of a stack is a body that weighs that part; the rest stays in the bag.
    y.stand({0.0f, 0.05f, -14.0f});
    y.look({0.0f, -0.2f, 1.0f});
    y.tick();
    const ItemId potions = carried(y, item::ManaPotion);
    AGI_EXPECT(y.game.dropItem(potions, 5).action == ItemAction::Refused);
    AGI_EXPECT(y.game.dropItem(potions, 1).action == ItemAction::Dropped && bag(y).countOf(H, item::ManaPotion) == 1u);
    // Several things dropped before time moves do not land inside one another.
    AGI_EXPECT(y.game.dropItem(carried(y, item::IronHelm)).action == ItemAction::Dropped);
    AGI_EXPECT(y.game.dropItem(carried(y, item::IronAxe)).action == ItemAction::Dropped);
    const std::span<const inventory::LooseItem> now = bag(y).looseItems();
    const Vec3 a = y.body(now[now.size() - 1].body).position, b = y.body(now[now.size() - 2].body).position;
    AGI_EXPECT(std::fabs(a.y - b.y) > 0.15f);
    y.run(3.0f);
    u32 fellThrough = 0;
    for (const inventory::LooseItem& l : bag(y).looseItems()) {
        fellThrough += y.body(l.body).position.y < -0.5f ? 1u : 0u;
    }
    AGI_EXPECT(fellThrough == 0u);

    // What is in the hand can be dropped: the hand is then empty.
    AGI_EXPECT(y.game.dropItem(carried(y, item::SteelSword)).action == ItemAction::Dropped && !y.game.armed());
    AGI_EXPECT(bag(y).equipped(H, EquipSlot::MainHand) == inventory::kNoItem);
}

void testBurden() {
    report("\n== Carrying too much ==");
    Yard y;
    y.run(1.0f);
    const auto stride = [&] { // metres walked north in one second, from rest on open ground
        y.stand({0.0f, 0.05f, -40.0f});
        const f32 from = y.character->position().z;
        CharacterInput in{};
        in.move = {0.0f, 0.0f, 1.0f};
        y.run(1.0f, {}, in);
        return y.character->position().z - from;
    };
    const f32 free = stride();
    AGI_EXPECT(takeNamed(y, "item_anvil_1"));
    AGI_EXPECT(!bag(y).burdened(H) && y.game.canSprint()); // 57 of 60 kg
    AGI_EXPECT(takeNamed(y, "item_iron_ingot_x4_1"));
    AGI_EXPECT(near(bag(y).weight(H), 12.0f + 45.0f + 24.0f, 1.0e-3f) && bag(y).burdened(H));
    AGI_EXPECT(!y.game.canSprint() && near(stat(y, Stat::MoveSpeed), 0.5f, 1.0e-4f) && said(y, "sobrecarregado"));
    const f32 loaded = stride();
    AGI_EXPECT(loaded < 0.62f * free && loaded > 0.38f * free);
    report(std::format("{:.0f} of {:.0f} kg: {:.2f} m in a second instead of {:.2f}", bag(y).weight(H), bag(y).capacity(H), loaded, free));

    // Stronger for a while, it is still too much; with the ingots on the ground it is not.
    bag(y).add(H, item::StrengthElixir);
    AGI_EXPECT(y.game.activateItem(carried(y, item::StrengthElixir)).done());
    y.tick();
    AGI_EXPECT(near(bag(y).capacity(H), 78.0f, 1.0e-3f) && bag(y).burdened(H));
    AGI_EXPECT(y.game.dropItem(carried(y, item::IronIngot), 4).action == ItemAction::Dropped);
    AGI_EXPECT(!bag(y).burdened(H) && y.game.canSprint() && near(stat(y, Stat::MoveSpeed), 1.0f, 1.0e-4f));
    AGI_EXPECT(said(y, "o peso voltou"));
    // The elixir runs out with 57 kg on the back: under 60, still fine.
    y.run(61.0f);
    AGI_EXPECT(!bag(y).burdened(H));
    // Strength 5 carries 45 kg: the same load is now too much, with nothing picked up.
    y.game.rpg().addEffect({.target = y.game.player(), .group = 9001u, .stat = Stat::Strength, .magnitude = -5.0f, .duration = 2.0f});
    y.tick();
    AGI_EXPECT(bag(y).burdened(H) && !y.game.canSprint());
    y.run(2.5f);
    AGI_EXPECT(!bag(y).burdened(H) && y.game.canSprint());
}

void testLegacy() {
    report("\n== An object with a history ==");
    Yard y;
    y.run(1.0f);
    const BodyHandle lying = y.find("item_old_sword_1");
    const ItemId blade     = bag(y).looseOfBody(lying)->id;
    // On the floor of the hall, to somebody who knows nothing about it.
    inventory::Presentation shown = bag(y).present(H, blade);
    AGI_EXPECT(shown.valid && shown.name == "Espada antiga" && shown.factCount == 0u && shown.modifierCount == 0u && shown.undiscovered == 7u);
    AGI_EXPECT(takeNamed(y, "item_old_sword_1") && said(y, "você pegou Espada antiga"));

    // In the hand: a little better than it looks, and nobody says why.
    AGI_EXPECT(y.game.activateItem(blade).action == ItemAction::Equipped);
    AGI_EXPECT(near(stat(y, Stat::PhysicalPower), 1.08f, 1.0e-4f) && stat(y, Stat::Will) == 10.0f);
    const f32 regen = stat(y, Stat::ManaRegen);

    // The bench stands in for an investigation: one fact at a time, in the order of the definition.
    const char* names[] = {"Espada antiga", "Espada antiga", "Espada antiga", "Espada antiga", "Lâmina da Vigília", "Lâmina da Vigília",
                           "Lâmina da Vigília"};
    const u32 facts[]     = {1, 2, 3, 3, 4, 5, 6}; // the fourth corrects the third: one belief replaces another
    const u32 modifiers[] = {0, 0, 0, 0, 0, 1, 2};
    for (u32 i = 0; i < 7u; ++i) {
        AGI_EXPECT(y.game.studyLegacy().action == ItemAction::Studied);
        shown = bag(y).present(H, blade);
        AGI_EXPECT(shown.name == names[i] && shown.factCount == facts[i] && shown.modifierCount == modifiers[i] && shown.undiscovered == 6u - i);
        AGI_EXPECT(y.game.progressNoticeAge() == 0.0f && !y.game.progressNotice().empty());
        report(std::format("  {}", y.game.progressNotice()));
    }
    AGI_EXPECT(!y.game.studyLegacy().done()); // nothing left to find out
    // The power that was always there acts now that it is known; the other never stopped.
    AGI_EXPECT(near(stat(y, Stat::Will), 14.0f, 1.0e-3f) && stat(y, Stat::ManaRegen) > regen && near(stat(y, Stat::PhysicalPower), 1.08f, 1.0e-4f));

    // Knowledge is the character's: on the ground the blade is still known, and in the hand again it still acts.
    y.stand({-1.5f, 2.3f, 42.0f});
    y.look({0.0f, -0.3f, -1.0f});
    y.tick();
    AGI_EXPECT(y.game.dropItem(blade).action == ItemAction::Dropped && said(y, "você largou Lâmina da Vigília"));
    AGI_EXPECT(stat(y, Stat::Will) == 10.0f && !y.game.armed());
    AGI_EXPECT(bag(y).present(H, blade).name == "Lâmina da Vigília" && bag(y).loose(blade) != nullptr);
    y.run(1.5f);
    approach(y, bag(y).loose(blade)->body, 1.2f);
    AGI_EXPECT(y.game.aimedItem() == blade);
    y.press(&PlayerCommands::takeItem);
    AGI_EXPECT(bag(y).item(H, blade) != nullptr && y.game.activateItem(blade).action == ItemAction::Equipped);
    AGI_EXPECT(near(stat(y, Stat::Will), 14.0f, 1.0e-3f));
}

struct Carried {
    ItemId id;
    u32    def, count;
    u8     slot;
    bool   operator==(const Carried&) const = default;
};
[[nodiscard]] std::vector<Carried> signature(Yard& y) {
    std::vector<Carried> out;
    for (const inventory::CarriedItem& e : bag(y).items(H)) {
        out.push_back({e.id, e.def, e.count, static_cast<u8>(e.slot)});
    }
    return out;
}

void testPersistence() {
    report("\n== Saved, changed, restored ==");
    Yard y;
    y.stand({0.0f, 0.05f, -14.0f});
    y.look({0.0f, -0.2f, 1.0f});
    y.tick();
    y.game.giveBenchKit();
    for (const inventory::DefId def : {item::IronHelm, item::IronCuirass, item::IronAxe}) {
        AGI_EXPECT(y.game.activateItem(carried(y, def)).done());
    }
    const ItemId blade = carried(y, item::OldSword);
    y.game.studyLegacy();
    y.game.studyLegacy();
    std::vector<u8> saved;
    AGI_EXPECT(y.game.saveInventory(saved) && !saved.empty());
    const std::vector<Carried> before = signature(y);
    const u32 known                   = bag(y).knownFacts(H, blade);
    const usize bodies                = y.world.bodyCount();
    report(std::format("saved: {} bytes, {} records, {:.1f} kg", saved.size(), before.size(), bag(y).weight(H)));

    // Everything changes: things on the ground, things used, things taken off, something more found out.
    AGI_EXPECT(y.game.dropItem(carried(y, item::IronHelm)).done() && y.game.dropItem(carried(y, item::IronAxe)).done());
    AGI_EXPECT(y.game.activateItem(carried(y, item::IronCuirass)).action == ItemAction::Unequipped);
    y.press(&PlayerCommands::benchDrain);
    AGI_EXPECT(y.game.activateItem(carried(y, item::ManaPotion)).done());
    y.game.studyLegacy();
    AGI_EXPECT(signature(y) != before && y.world.bodyCount() == bodies + 2u && !y.game.armed());

    // Damaged bytes, and somebody else's: refused whole, nothing changes.
    const std::vector<Carried> changed = signature(y);
    std::vector<u8> damaged            = saved;
    damaged[damaged.size() / 2u] ^= 0x10u;
    AGI_EXPECT(y.game.loadInventory(damaged) == inventory::RestoreStatus::BadChecksum && signature(y) == changed);
    std::vector<u8> another = saved;
    another[8]              = 2u;
    AGI_EXPECT(y.game.loadInventory(another) == inventory::RestoreStatus::BadHolder && signature(y) == changed);
    AGI_EXPECT(y.game.loadInventory(std::span<const u8>(saved.data(), saved.size() - 3u)) != inventory::RestoreStatus::Ok);
    AGI_EXPECT(signature(y) == changed && y.world.bodyCount() == bodies + 2u);

    // The real bytes: carried, worn and known as they were. What the save
    // carries no longer lies on the ground.
    AGI_EXPECT(y.game.loadInventory(saved) == inventory::RestoreStatus::Ok && said(y, "inventário restaurado"));
    AGI_EXPECT(signature(y) == before && bag(y).knownFacts(H, blade) == known);
    AGI_EXPECT(y.world.bodyCount() == bodies);
    AGI_EXPECT(near(stat(y, Stat::Armor), 92.0f, 1.0e-3f) && y.game.armed() && near(y.game.weapon().damageScale, 1.30f, 1.0e-4f));
    // Twice is the same as once.
    AGI_EXPECT(y.game.loadInventory(saved) == inventory::RestoreStatus::Ok && signature(y) == before);
    AGI_EXPECT(near(stat(y, Stat::Armor), 92.0f, 1.0e-3f));
    // And no identity of the save is issued again.
    const ItemId fresh = bag(y).add(H, item::Bread).item;
    for (const Carried& c : before) {
        AGI_EXPECT(c.def == item::Bread || c.id != fresh);
    }
    // Into a game that never had these things (another run of the executable).
    Yard other;
    other.run(0.5f);
    AGI_EXPECT(other.game.loadInventory(saved) == inventory::RestoreStatus::Ok && signature(other) == before);
    AGI_EXPECT(near(stat(other, Stat::Armor), 92.0f, 1.0e-3f) && other.game.armed() && bag(other).knownFacts(H, blade) == known);
}

void testItemsAreBodies() {
    report("\n== An item is a rigid body ==");
    Yard y;
    y.run(1.0f);
    const BodyHandle body = y.find("item_leather_jerkin_1");
    const ItemId helm     = bag(y).looseOfBody(body)->id;
    approach(y, body, 2.2f);
    const Vec3 rest = y.body(body).position;
    // Telekinesis takes it like any other body, and while it is held the hands are busy.
    y.select(Ability::Telekinesis);
    y.press(&PlayerCommands::cast);
    y.run(0.3f);
    y.look({0.0f, 0.3f, 1.0f}); // and it follows the crosshair up
    y.run(1.5f);
    AGI_EXPECT(y.game.isHolding() && y.body(body).position.y > rest.y + 0.8f);
    AGI_EXPECT(y.game.aimedItem() == inventory::kNoItem);
    y.press(&PlayerCommands::takeItem);
    AGI_EXPECT(y.world.isAlive(body) && bag(y).loose(helm) != nullptr);
    // Thrown, it flies and lands; it is still the item it was.
    y.look({0.0f, 0.25f, 1.0f});
    y.press(&PlayerCommands::throwObject);
    y.run(3.0f);
    AGI_EXPECT(!y.game.isHolding() && (y.body(body).position - rest).length() > 1.5f);
    AGI_EXPECT(bag(y).looseOfBody(body) != nullptr && bag(y).looseOfBody(body)->id == helm);
    report(std::format("jerkin held, thrown {:.1f} m", (y.body(body).position - rest).length()));
    // Picked up where it landed.
    approach(y, body, 1.3f);
    AGI_EXPECT(y.game.aimedItem() == helm);
    y.press(&PlayerCommands::takeItem);
    AGI_EXPECT(!y.world.isAlive(body) && bag(y).item(H, helm) != nullptr);
    y.run(0.5f); // nothing of it is left behind in any system
    AGI_EXPECT(!y.game.isHolding());
}

void testIdleTicksAllocateNothing() {
    Yard y;
    y.run(1.0f);
    y.game.giveBenchKit();
    for (const inventory::DefId def : {item::IronHelm, item::IronCuirass}) {
        (void)y.game.activateItem(carried(y, def));
    }
    approach(y, "item_health_potion_1");
    const Vec3 potion = y.body("item_health_potion_1").position;
    const Vec3 dagger = y.body("item_dagger_1").position;
    u32 seen          = 0;
    const auto frame = [&](int i) {
        y.lookAt((i / 40) % 2 == 0 ? potion : dagger); // the crosshair goes from one item to the other and to none
        y.tick();
        seen += y.game.aimedItem() != inventory::kNoItem ? 1u : 0u;
        seen += bag(y).present(H, y.game.aimedItem()).valid ? 1u : 0u;
    };
    for (int i = 0; i < 600; ++i) {
        frame(i);
    }
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    for (int i = 600; i < 3600; ++i) {
        frame(i);
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== 3000 ticks with the crosshair on items: {} allocations{}, item seen in {} checks ==", delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)", seen));
    AGI_EXPECT(seen > 1000u);
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

void bench() {
    Yard y;
    y.run(1.0f);
    y.game.giveBenchKit();
    approach(y, "item_health_potion_1");
    constexpr int kTicks = 20000;
    f64 gameUs           = 0.0;
    for (int i = 0; i < kTicks; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        y.game.tick({}, y.aim(), *y.character, y.dt);
        gameUs += std::chrono::duration<f64, std::micro>(std::chrono::steady_clock::now() - t0).count();
        y.character->update({}, y.dt);
        y.world.stepFixed(y.dt);
    }
    std::cout << std::format("ArcanaGame::tick with an item under the crosshair: {:.2f} us (mean of {} ticks, {} loose items)\n",
                             gameUs / kTicks, kTicks, bag(y).looseItems().size());
}

} // namespace

int main(int argc, char** argv) {
    std::string only;
    bool benchOnly = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--report") == 0) {
            g_report = true;
        } else if (std::strcmp(argv[i], "--bench") == 0) {
            benchOnly = true;
        } else if (std::strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            only = argv[++i];
        }
    }
    if (benchOnly) {
        bench();
        return 0;
    }
    struct Group {
        const char* name;
        void (*run)();
    };
    const Group groups[] = {{"scene", testScene},     {"pickup", testPickUp},           {"weapons", testWeapons},
                            {"armour", testArmour},   {"consumables", testConsumables}, {"drop", testDropAndTake},
                            {"burden", testBurden},   {"legacy", testLegacy},           {"persistence", testPersistence},
                            {"physics", testItemsAreBodies}, {"steady", testIdleTicksAllocateNothing}};
    for (const Group& group : groups) {
        if (only.empty() || only == group.name) {
            group.run();
        }
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " inventory village test failure(s)\n";
        return 1;
    }
    std::cout << "All inventory village tests passed.\n";
    return 0;
}
