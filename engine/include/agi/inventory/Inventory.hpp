#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/physics/RigidBody.hpp" // BodyHandle: the explicit link of an item lying in the world to its body
#include "agi/rpg/RpgWorld.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// AGI Inventory & Equipment (v0.6.4): what things are, which of them exist,
// who carries them and what wearing or using one does.
//
// Three things are kept apart, on purpose:
//
//   definition      what a kind of thing is (ItemDef): the whole truth about
//                   it, named by a stable DefId. Content, registered once.
//   instance        one thing, or one stack of interchangeable things, that
//                   exists: an ItemId issued once and never reused, carried by
//                   a holder or lying in the world on a body. An individual
//                   keeps its ItemId through every hand it passes.
//   representation  what it looks like. The definition only names it
//                   (VisualId); models, icons and colours belong to whoever
//                   draws, and later to the AGI Forge pipeline. Nothing here
//                   reads a VisualId.
//
// And a fourth, for the objects that have a history (Legacies, IDEA-0025):
//
//   knowledge       what one holder knows about one individual: a set of the
//                   definition's facts. The description shown to a player is a
//                   projection of that knowledge (present()), never the
//                   definition itself: a fact nobody revealed is not in it,
//                   and neither is a property that hangs on such a fact.
//                   reveal() is the whole contract an investigation system
//                   will need; there is no such system here.
//
// Equipment reaches the RPG core through one door: the modifiers of what is
// worn are effects flagged rpg::kEffectWorn on the holder's combatant, written
// by this module and by nothing else. Using a consumable restores resources
// and adds an ordinary temporary effect. Every answer is returned by the call
// that produced it; nothing here travels through an event queue.
//
// Depends on core, on the BodyHandle type and on rpg::RpgWorld. It knows no
// physics world, scene file, window, renderer or game rule: bodies are
// created and removed by whoever owns the physics.
//
// Every number in InventoryConfig is an experimental default to be judged by
// playing. Rules and limits: docs/V0_6_4_INVENTORY_AND_EQUIPMENT.md.
namespace agi::inventory {

// Stable identity of a definition: saves name definitions by it. Never
// renumbered, never reused. 0 is none.
using DefId = u32;
inline constexpr DefId kNoDef = 0u;

// Identity of one instance. Issued by InventoryWorld counting up, saved, and
// never issued twice, so a number kept after its item was consumed resolves to
// nothing instead of to a later item. 0 is none.
using ItemId = u64;
inline constexpr ItemId kNoItem = 0u;

// Names a representation. Opaque here.
using VisualId = u32;
inline constexpr VisualId kNoVisual = 0u;

// Who carries: chosen by the game, stable across reloads and saves. A holder
// that is a character is named by its identity::CharacterId (v0.6.5). 0 is nobody.
using HolderId = u64;
inline constexpr HolderId kNoHolder = 0u;

enum class ItemKind : u8 { Weapon, Armor, Consumable, Misc };
inline constexpr usize kItemKindCount = 4;

enum class EquipSlot : u8 { MainHand, Head, Chest, Hands, Feet, None = 255 };
inline constexpr usize kEquipSlotCount = 5;

// The item is its bearer's: it is never dropped (an artifact is not a generic,
// interchangeable thing).
inline constexpr u8 kItemBound = 1u << 0;

inline constexpr usize kMaxFacts     = 16; // per definition
inline constexpr usize kMaxModifiers = 6;  // per definition
inline constexpr u8    kNoFact       = 0xFF;

[[nodiscard]] std::string_view itemKindName(ItemKind kind) noexcept;
[[nodiscard]] std::string_view equipSlotName(EquipSlot slot) noexcept;

// ---------------------------------------------------------------------------
// Definitions
// ---------------------------------------------------------------------------
// What a fact is about. Presentation may group by it; no rule reads it.
enum class FactKind : u8 { Name, Material, Craft, Author, Origin, Era, History, Owner, Purpose, Property };

// One thing that is true of every instance of a definition and that nobody
// knows by looking: who made it, where it comes from, what it can do.
struct FactDef {
    u8          bit{0};               // 0..kMaxFacts-1: its identity inside the definition, for ever (saves keep bits)
    FactKind    kind{FactKind::History};
    u8          supersedes{kNoFact};  // a fact this one corrects: once both are known, only this one is presented
    std::string text;                 // as told to whoever learns it
};

// What wearing the item does to its bearer.
struct Modifier {
    rpg::Stat       stat{rpg::Stat::Armor};
    rpg::ModifierOp op{rpg::ModifierOp::Flat};
    f32             magnitude{0.0f};
    // The fact that says this property exists. Until the holder knows it, the
    // presented description does not mention the property. kNoFact: plain to see.
    u8   fact{kNoFact};
    // False (passive): it acts whether or not anybody knows of it. True
    // (latent): it does nothing until its fact is known. Knowledge gives
    // access to a power the object already had; it does not create it.
    bool latent{false};
};

struct WeaponProps {
    rpg::DamageType damage{rpg::DamageType::Slashing};
    f32             damageScale{1.0f};  // of the game's own damage for a blow
    f32             staminaScale{1.0f}; // of the game's own price for a blow
    u32             technique{0};       // what else the weapon does, as the game numbers it (0: nothing)
};

struct ConsumableProps {
    std::array<f32, rpg::kResourceCount> restore{}; // points given back at once: health, mana, stamina
    // A temporary effect on whoever uses it (magnitude 0: none).
    rpg::Stat       stat{rpg::Stat::Strength};
    rpg::ModifierOp op{rpg::ModifierOp::Flat};
    f32             magnitude{0.0f};
    f32             duration{0.0f}; // seconds; must be > 0 when there is an effect
    u8              effectFlags{0}; // rpg::kEffectMagical: ended by nullification
};

struct ItemDef {
    DefId     id{kNoDef};
    ItemKind  kind{ItemKind::Misc};
    EquipSlot slot{EquipSlot::None}; // Weapon: MainHand. Armor: Head, Chest, Hands or Feet. Otherwise None
    u8        flags{0};
    u16       maxStack{1};           // 1: every one is an individual. Equipment and anything with facts is 1
    f32       weight{0.0f};          // kg, each
    u32       value{0};              // for a future economy: nothing reads it
    VisualId  visual{kNoVisual};

    std::string name;        // what it is seen to be
    std::string description; // what anybody observes of it
    std::string trueName;    // what it is called once a fact of kind Name is known ("": the same)

    std::vector<FactDef>  facts;     // the truth beyond what is observed
    std::vector<Modifier> modifiers; // while equipped; at most one per (stat, op)
    WeaponProps           weapon{};
    ConsumableProps       consumable{};
};

// The definitions. Registered once, before any item exists; pointers and
// spans expire when another definition is registered.
class Catalog {
public:
    // False, and nothing is registered, for id 0, an id already here, a
    // number that is not finite or is negative, a slot that does not fit the
    // kind, a stack of equipment or of things with facts, a repeated or
    // out-of-range fact bit, a modifier or a supersedes that names a fact the
    // definition does not have, two modifiers on the same (stat, op), or a
    // consumable that does nothing.
    bool define(ItemDef def);
    [[nodiscard]] const ItemDef* find(DefId id) const noexcept;
    [[nodiscard]] std::span<const ItemDef> defs() const noexcept { return m_defs; }
    // Every fact bit the definition has.
    [[nodiscard]] static u32 factMask(const ItemDef& def) noexcept;

private:
    struct Index {
        DefId id{kNoDef};
        u32   at{0};
    };
    std::vector<ItemDef> m_defs;  // in registration order
    std::vector<Index>   m_index; // sorted by id
};

// ---------------------------------------------------------------------------
// Instances
// ---------------------------------------------------------------------------
// One record of a holder: an individual (count 1) or a stack.
struct CarriedItem {
    ItemId    id{kNoItem};
    DefId     def{kNoDef};
    u32       count{0};
    EquipSlot slot{EquipSlot::None}; // where it is worn, if it is
};

// One record lying in the world. The body is given by whoever owns the
// physics, and may be null for a moment (dropped, not yet placed).
struct LooseItem {
    ItemId     id{kNoItem};
    DefId      def{kNoDef};
    u32        count{0};
    BodyHandle body{};
};

// What a holder is shown of one item: the projection of what it knows.
// Views into the catalog: they expire with it, never with the item.
struct Presentation {
    bool             valid{false};
    const ItemDef*   def{nullptr};  // for kind, slot, weight, weapon and consumable numbers (plain to see)
    std::string_view name;          // the true name once known, else the apparent one
    std::string_view description;   // the observable one
    std::array<const FactDef*, kMaxFacts> facts{}; // known and not superseded, in definition order
    u32              factCount{0};
    std::array<Modifier, kMaxModifiers> modifiers{}; // the ones the holder knows of
    u32              modifierCount{0};
    u32              undiscovered{0}; // facts still unknown: there is more to this object (how much is not told)
};

struct InventoryConfig {
    // Carrying capacity, kg = base + perStrength * effective Strength of the
    // holder's combatant (the reference Strength when none is bound).
    f32 capacityBase{30.0f};
    f32 capacityPerStrength{3.0f}; // 60 kg at Strength 10
    // Carrying more than that is allowed and has a price: this share of
    // MoveSpeed is lost while it lasts (and the game may refuse to run).
    f32 burdenSlow{0.5f};
};

enum class AddStatus : u8 { Added, Partial, UnknownHolder, UnknownDefinition, InvalidCount, Full };
struct AddResult {
    AddStatus status{AddStatus::UnknownHolder};
    ItemId    item{kNoItem}; // the record the first of them went into
    u32       added{0};
};

enum class TakeStatus : u8 { Taken, Partial, UnknownHolder, NotLoose, Full };
struct TakeResult {
    TakeStatus status{TakeStatus::NotLoose};
    ItemId     item{kNoItem};  // the record it went into (the individual itself, for an individual)
    DefId      def{kNoDef};
    u32        taken{0};
    u32        left{0};        // still lying there
    BodyHandle body{};         // of the loose record; when left is 0 the record is gone and the body is the caller's to remove
};

enum class DropStatus : u8 { Dropped, UnknownHolder, NotCarried, Bound, InvalidCount };
struct DropResult {
    DropStatus status{DropStatus::NotCarried};
    ItemId     loose{kNoItem}; // the loose record made: give it a body with setLooseBody()
    DefId      def{kNoDef};
    u32        count{0};
    bool       unequipped{false}; // it was worn
};

enum class GiveStatus : u8 { Given, Partial, UnknownHolder, NotCarried, Bound, InvalidCount, Full };
struct GiveResult {
    GiveStatus status{GiveStatus::NotCarried};
    ItemId     item{kNoItem}; // the receiver's record it went into (the individual itself, for an individual)
    DefId      def{kNoDef};
    u32        given{0};
    bool       unequipped{false}; // it was worn by the giver
};

enum class EquipStatus : u8 { Equipped, AlreadyEquipped, UnknownHolder, NotCarried, NotEquippable };
struct EquipResult {
    EquipStatus status{EquipStatus::NotCarried};
    EquipSlot   slot{EquipSlot::None};
    ItemId      replaced{kNoItem}; // what was worn there before (still carried)
};

enum class UseStatus : u8 {
    Used,
    UnknownHolder,
    NotCarried,
    NotUsable,     // not a consumable
    NoCombatant,   // the holder is bound to nobody
    Dead,
    NothingToDo    // it would restore nothing and has no effect: it is not spent
};
struct UseResult {
    UseStatus status{UseStatus::NotCarried};
    DefId     def{kNoDef};
    std::array<f32, rpg::kResourceCount> restored{};
    bool      effectApplied{false};
    u32       left{0}; // of that record
};

enum class RevealStatus : u8 { Revealed, AlreadyKnown, UnknownHolder, UnknownItem, NoSuchFact, Full };

enum class RestoreStatus : u8 {
    Ok,
    TooShort,
    BadMagic,
    BadVersion,
    BadChecksum,
    BadLayout,         // a count past this build's limits, or bytes left over
    BadHolder,         // holder 0
    UnknownDefinition, // a definition this catalog does not have
    Duplicate,         // the same item twice, or two items in one slot
    InvalidValue       // a count, a slot, an id or a fact that cannot be
};
struct RestoreResult {
    RestoreStatus status{RestoreStatus::TooShort};
    HolderId      holder{kNoHolder};
};

[[nodiscard]] std::string_view addStatusName(AddStatus status) noexcept;
[[nodiscard]] std::string_view takeStatusName(TakeStatus status) noexcept;
[[nodiscard]] std::string_view dropStatusName(DropStatus status) noexcept;
[[nodiscard]] std::string_view giveStatusName(GiveStatus status) noexcept;
[[nodiscard]] std::string_view equipStatusName(EquipStatus status) noexcept;
[[nodiscard]] std::string_view useStatusName(UseStatus status) noexcept;
[[nodiscard]] std::string_view revealStatusName(RevealStatus status) noexcept;
[[nodiscard]] std::string_view restoreStatusName(RestoreStatus status) noexcept;

// The effect groups this module writes on a combatant (rpg::EffectDesc::group).
// One group per slot: what is worn in a slot is replaced as a whole.
inline constexpr u32 kWornGroupBase     = 0x57524E00u; // + EquipSlot
inline constexpr u32 kBurdenGroup       = 0x57524EFFu;
inline constexpr u32 kConsumedGroupBase = 0x43000000u; // | (DefId & 0x00FFFFFF)

// ---------------------------------------------------------------------------
// The world of things
// ---------------------------------------------------------------------------
// Owns the catalog, every holder's inventory and knowledge, and the records
// of what lies in the world. Main thread only. Per fixed tick: update() once
// (it re-reads the Strength of bound combatants, nothing else). Nothing here
// looks for work: an inventory nobody touches costs one comparison a tick.
class InventoryWorld final : public NonCopyable {
public:
    explicit InventoryWorld(const InventoryConfig& config = {});

    [[nodiscard]] Catalog& catalog() noexcept { return m_catalog; }
    [[nodiscard]] const Catalog& catalog() const noexcept { return m_catalog; }
    [[nodiscard]] InventoryConfig& config() noexcept { return m_config; }
    [[nodiscard]] const InventoryConfig& config() const noexcept { return m_config; }

    // ---- Holders ------------------------------------------------------------------
    // An empty inventory. False for id 0 or an id already here.
    bool createHolder(HolderId id);
    // Forgets the holder, what it carried and what it knew, and takes its
    // effects off its combatant.
    bool removeHolder(HolderId id);
    [[nodiscard]] bool exists(HolderId id) const noexcept { return find(id) != nullptr; }
    // Empties the inventory (not the knowledge): authoring, a new game.
    bool clearItems(HolderId id);

    // ---- The combatant that carries -----------------------------------------------
    // The link is of the moment, as progression's is: when the combatant is
    // destroyed and another created, the game binds again and the new one
    // wears the same things. `world` must outlive this object or be unbound.
    bool bind(HolderId id, rpg::RpgWorld& world, rpg::CombatantHandle combatant);
    void unbind(HolderId id) noexcept;

    // ---- What is carried ------------------------------------------------------------
    // In the order things were acquired. The span expires with any change.
    [[nodiscard]] std::span<const CarriedItem> items(HolderId id) const noexcept;
    [[nodiscard]] const CarriedItem* item(HolderId id, ItemId item) const noexcept;
    // The first record of that definition (null if none is carried).
    [[nodiscard]] const CarriedItem* firstOf(HolderId id, DefId def) const noexcept;
    [[nodiscard]] u32 countOf(HolderId id, DefId def) const noexcept;
    [[nodiscard]] f32 weight(HolderId id) const noexcept;   // kg carried
    [[nodiscard]] f32 capacity(HolderId id) const noexcept; // kg
    [[nodiscard]] bool burdened(HolderId id) const noexcept;

    // New things, from nowhere (authoring, a reward, a starting kit). A
    // stackable definition fills the stacks it has before starting another.
    AddResult add(HolderId id, DefId def, u32 count = 1);
    // Takes `count` of a record out of existence (consumed, destroyed).
    // Returns what was removed. A worn item is taken off first.
    u32 remove(HolderId id, ItemId item, u32 count = 1);

    // ---- The world ----------------------------------------------------------------
    // A thing lying in the world from the start (the scene placed it).
    ItemId spawnLoose(DefId def, u32 count, BodyHandle body);
    bool setLooseBody(ItemId loose, BodyHandle body);
    [[nodiscard]] const LooseItem* loose(ItemId loose) const noexcept;
    [[nodiscard]] const LooseItem* looseOfBody(BodyHandle body) const noexcept;
    [[nodiscard]] std::span<const LooseItem> looseItems() const noexcept { return m_loose; }
    // Forgets every loose record: the world they lay in was cleared. Bodies
    // are not this module's to remove.
    void clearLoose() noexcept;

    // Picks a loose record up, whole if it fits in the records the holder may
    // have. An individual keeps its ItemId; interchangeable things join the
    // holder's stacks.
    TakeResult take(HolderId id, ItemId loose);
    // Puts `count` of a record in the world. A worn item is taken off first; a
    // bound one is refused. The loose record has no body yet.
    DropResult drop(HolderId id, ItemId item, u32 count = 1);
    // Hands `count` of a record to another holder (v0.6.5: returning what
    // was taken, giving something to somebody). An individual keeps its
    // ItemId; interchangeable things join the receiver's stacks. A worn item
    // is taken off first; a bound one is refused. What each holder knows of
    // an object stays its own.
    GiveResult give(HolderId from, HolderId to, ItemId item, u32 count = 1);

    // ---- Equipment ------------------------------------------------------------------
    // Wears the item in the slot its definition names, in place of what was there.
    EquipResult equip(HolderId id, ItemId item);
    // False when nothing was worn there.
    bool unequip(HolderId id, EquipSlot slot);
    [[nodiscard]] ItemId equipped(HolderId id, EquipSlot slot) const noexcept;
    [[nodiscard]] const ItemDef* equippedDef(HolderId id, EquipSlot slot) const noexcept;

    // ---- Use --------------------------------------------------------------------------
    // Spends one of a consumable on the holder's combatant.
    UseResult use(HolderId id, ItemId item);

    // ---- Knowledge (Legacies) -----------------------------------------------------------
    // Fact bits the holder knows about that individual. Knowledge is the
    // holder's: it stays when the thing is dropped and is there when it is
    // picked up again.
    [[nodiscard]] u32 knownFacts(HolderId id, ItemId item) const noexcept;
    // The holder learns one fact about an individual it carries or that lies
    // in the world. A latent property that hangs on the fact starts to act.
    RevealStatus reveal(HolderId id, ItemId item, u8 fact);
    // What the holder is shown of an item it carries or that lies in the
    // world. No allocation.
    [[nodiscard]] Presentation present(HolderId viewer, ItemId item) const noexcept;
    // The same projection for a definition and a set of known facts.
    [[nodiscard]] static Presentation project(const ItemDef& def, u32 known) noexcept;

    // ---- Persistence ----------------------------------------------------------------------
    // What the holder carries, wears and knows, as bytes (replacing `out`).
    // False for an unknown holder. What lies in the world is not in it.
    bool save(HolderId id, std::vector<u8>& out) const;
    // Replaces (or creates) the holder the bytes describe. Everything is
    // checked before anything changes: on any status but Ok the world is
    // exactly as it was. A thing is in one place: a loose record of an item
    // the bytes say is carried is forgotten, and its body is appended to
    // `displaced` for the caller to remove; another holder's record of it is
    // taken from that holder (v0.6.5: there are holders besides the player).
    RestoreResult restore(std::span<const u8> data, std::vector<BodyHandle>* displaced = nullptr);

    // ---- Per tick ---------------------------------------------------------------------------
    void update();

    [[nodiscard]] u64 issuedItems() const noexcept { return m_nextItem - 1u; }

    static constexpr usize kMaxEntries  = 256; // records per holder
    static constexpr usize kMaxKnown    = 256; // individuals a holder knows something about
    static constexpr u32   kSaveMagic   = 0x56494741u; // "AGIV"
    static constexpr u16   kSaveVersion = 1;

private:
    struct Known {
        ItemId item{kNoItem};
        DefId  def{kNoDef};
        u32    facts{0};
    };
    struct Holder {
        HolderId                 id{kNoHolder};
        std::vector<CarriedItem> entries;
        std::vector<Known>       known; // sorted by item
        std::array<ItemId, kEquipSlotCount> equipped{};
        f32                  weight{0.0f};
        f32                  strengthSeen{-1.0f};
        bool                 burdened{false};
        rpg::RpgWorld*       world{nullptr};
        rpg::CombatantHandle combatant{};
    };
    struct BodyIndex {
        u64    body{0};
        ItemId item{kNoItem};
    };

    [[nodiscard]] Holder* find(HolderId id) noexcept;
    [[nodiscard]] const Holder* find(HolderId id) const noexcept;
    [[nodiscard]] static CarriedItem* entryOf(Holder& holder, ItemId item) noexcept;
    [[nodiscard]] static u32 knownOf(const Holder& holder, ItemId item) noexcept;
    [[nodiscard]] LooseItem* looseMut(ItemId loose) noexcept;
    void eraseLoose(ItemId loose) noexcept;
    void indexBody(ItemId loose, BodyHandle body);
    void unindexBody(BodyHandle body) noexcept;
    // Adds `count` of a stackable definition to the holder's stacks; returns what fitted.
    u32  stackInto(Holder& holder, const ItemDef& def, u32 count, ItemId& firstRecord);
    void eraseEntry(Holder& holder, ItemId item) noexcept;
    void recount(Holder& holder) const noexcept;
    [[nodiscard]] f32 capacityOf(const Holder& holder) const noexcept;
    // Writes what the slot's item gives onto the combatant (and nothing, when the slot is empty).
    void syncSlot(Holder& holder, usize slot);
    void syncBurden(Holder& holder);
    void syncAll(Holder& holder);
    void clearEffects(Holder& holder);

    InventoryConfig        m_config;
    Catalog                m_catalog;
    std::vector<Holder>    m_holders;
    std::vector<LooseItem> m_loose;       // sorted by id (ids only grow)
    std::vector<BodyIndex> m_looseBodies; // sorted by body bits
    ItemId                 m_nextItem{1};
};

} // namespace agi::inventory
