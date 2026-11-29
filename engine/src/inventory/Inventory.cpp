#include "agi/inventory/Inventory.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace agi::inventory {

namespace {

using rpg::kResourceCount;
using rpg::kStatCount;

constexpr f32 kUnboundStrength = 10.0f;      // the reference attribute: what a holder nobody plays is taken to have
constexpr f32 kWeightEpsilon   = 1.0e-4f;    // kg
constexpr f32 kRestoreEpsilon  = 1.0e-3f;    // points of room below which a resource counts as full
constexpr u32 kMaxAddCount     = 1'000'000u; // in one call
constexpr u8  kSlotNone        = static_cast<u8>(EquipSlot::None);

[[nodiscard]] constexpr usize index(EquipSlot slot) noexcept { return static_cast<usize>(slot); }
[[nodiscard]] constexpr bool isSlot(EquipSlot slot) noexcept { return index(slot) < kEquipSlotCount; }
[[nodiscard]] constexpr u32 bitOf(u8 fact) noexcept { return 1u << fact; }
[[nodiscard]] bool validAmount(f32 value) noexcept { return std::isfinite(value) && value >= 0.0f; }

[[nodiscard]] const FactDef* factOf(const ItemDef& def, u8 bit) noexcept {
    for (const FactDef& fact : def.facts) {
        if (fact.bit == bit) {
            return &fact;
        }
    }
    return nullptr;
}

// ---- Bytes, little-endian -----------------------------------------------------
void put8(std::vector<u8>& out, u8 value) { out.push_back(value); }
void put16(std::vector<u8>& out, u16 value) {
    out.push_back(static_cast<u8>(value));
    out.push_back(static_cast<u8>(value >> 8u));
}
void put32(std::vector<u8>& out, u32 value) {
    for (u32 i = 0; i < 4u; ++i) {
        out.push_back(static_cast<u8>(value >> (8u * i)));
    }
}
void put64(std::vector<u8>& out, u64 value) {
    for (u32 i = 0; i < 8u; ++i) {
        out.push_back(static_cast<u8>(value >> (8u * i)));
    }
}

struct Reader {
    std::span<const u8> data;
    usize               at{0};
    bool                ok{true};

    [[nodiscard]] bool has(usize bytes) const noexcept { return ok && data.size() - at >= bytes; }
    u8 get8() noexcept {
        if (!has(1)) {
            ok = false;
            return 0;
        }
        return data[at++];
    }
    u16 get16() noexcept {
        const u16 lo = get8();
        const u16 hi = get8();
        return static_cast<u16>(lo | (hi << 8u));
    }
    u32 get32() noexcept {
        u32 value = 0;
        for (u32 i = 0; i < 4u; ++i) {
            value |= static_cast<u32>(get8()) << (8u * i);
        }
        return value;
    }
    u64 get64() noexcept {
        u64 value = 0;
        for (u32 i = 0; i < 8u; ++i) {
            value |= static_cast<u64>(get8()) << (8u * i);
        }
        return value;
    }
};

[[nodiscard]] u64 checksum(std::span<const u8> bytes) noexcept {
    u64 hash = 14695981039346656037ull;
    for (const u8 byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

} // namespace

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------
std::string_view itemKindName(ItemKind kind) noexcept {
    switch (kind) {
        case ItemKind::Weapon:     return "arma";
        case ItemKind::Armor:      return "armadura";
        case ItemKind::Consumable: return "consumível";
        case ItemKind::Misc:       return "diversos";
    }
    return "?";
}

std::string_view equipSlotName(EquipSlot slot) noexcept {
    switch (slot) {
        case EquipSlot::MainHand: return "mão";
        case EquipSlot::Head:     return "cabeça";
        case EquipSlot::Chest:    return "tronco";
        case EquipSlot::Hands:    return "mãos";
        case EquipSlot::Feet:     return "pés";
        case EquipSlot::None:     return "nenhum";
    }
    return "?";
}

std::string_view addStatusName(AddStatus status) noexcept {
    switch (status) {
        case AddStatus::Added:             return "added";
        case AddStatus::Partial:           return "partial";
        case AddStatus::UnknownHolder:     return "unknown holder";
        case AddStatus::UnknownDefinition: return "unknown definition";
        case AddStatus::InvalidCount:      return "invalid count";
        case AddStatus::Full:              return "full";
    }
    return "?";
}

std::string_view takeStatusName(TakeStatus status) noexcept {
    switch (status) {
        case TakeStatus::Taken:         return "taken";
        case TakeStatus::Partial:       return "partial";
        case TakeStatus::UnknownHolder: return "unknown holder";
        case TakeStatus::NotLoose:      return "not loose";
        case TakeStatus::Full:          return "full";
    }
    return "?";
}

std::string_view dropStatusName(DropStatus status) noexcept {
    switch (status) {
        case DropStatus::Dropped:       return "dropped";
        case DropStatus::UnknownHolder: return "unknown holder";
        case DropStatus::NotCarried:    return "not carried";
        case DropStatus::Bound:         return "bound";
        case DropStatus::InvalidCount:  return "invalid count";
    }
    return "?";
}
std::string_view giveStatusName(GiveStatus status) noexcept {
    switch (status) {
        case GiveStatus::Given: return "entregue";
        case GiveStatus::Partial: return "parte entregue";
        case GiveStatus::UnknownHolder: return "portador desconhecido";
        case GiveStatus::NotCarried: return "não carregado";
        case GiveStatus::Bound: return "vinculado";
        case GiveStatus::InvalidCount: return "quantidade inválida";
        case GiveStatus::Full: return "sem espaço";
    }
    return "?";
}

std::string_view equipStatusName(EquipStatus status) noexcept {
    switch (status) {
        case EquipStatus::Equipped:        return "equipped";
        case EquipStatus::AlreadyEquipped: return "already equipped";
        case EquipStatus::UnknownHolder:   return "unknown holder";
        case EquipStatus::NotCarried:      return "not carried";
        case EquipStatus::NotEquippable:   return "not equippable";
    }
    return "?";
}

std::string_view useStatusName(UseStatus status) noexcept {
    switch (status) {
        case UseStatus::Used:          return "used";
        case UseStatus::UnknownHolder: return "unknown holder";
        case UseStatus::NotCarried:    return "not carried";
        case UseStatus::NotUsable:     return "not usable";
        case UseStatus::NoCombatant:   return "no combatant";
        case UseStatus::Dead:          return "dead";
        case UseStatus::NothingToDo:   return "nothing to do";
    }
    return "?";
}

std::string_view revealStatusName(RevealStatus status) noexcept {
    switch (status) {
        case RevealStatus::Revealed:      return "revealed";
        case RevealStatus::AlreadyKnown:  return "already known";
        case RevealStatus::UnknownHolder: return "unknown holder";
        case RevealStatus::UnknownItem:   return "unknown item";
        case RevealStatus::NoSuchFact:    return "no such fact";
        case RevealStatus::Full:          return "full";
    }
    return "?";
}

std::string_view restoreStatusName(RestoreStatus status) noexcept {
    switch (status) {
        case RestoreStatus::Ok:                return "ok";
        case RestoreStatus::TooShort:          return "too short";
        case RestoreStatus::BadMagic:          return "bad magic";
        case RestoreStatus::BadVersion:        return "bad version";
        case RestoreStatus::BadChecksum:       return "bad checksum";
        case RestoreStatus::BadLayout:         return "bad layout";
        case RestoreStatus::BadHolder:         return "bad holder";
        case RestoreStatus::UnknownDefinition: return "unknown definition";
        case RestoreStatus::Duplicate:         return "duplicate";
        case RestoreStatus::InvalidValue:      return "invalid value";
    }
    return "?";
}

// ---------------------------------------------------------------------------
// Catalog
// ---------------------------------------------------------------------------
u32 Catalog::factMask(const ItemDef& def) noexcept {
    u32 mask = 0;
    for (const FactDef& fact : def.facts) {
        mask |= bitOf(fact.bit);
    }
    return mask;
}

const ItemDef* Catalog::find(DefId id) const noexcept {
    const auto it = std::lower_bound(m_index.begin(), m_index.end(), id,
                                     [](const Index& entry, DefId key) noexcept { return entry.id < key; });
    return (it != m_index.end() && it->id == id) ? &m_defs[it->at] : nullptr;
}

bool Catalog::define(ItemDef def) {
    if (def.id == kNoDef || find(def.id) != nullptr || !validAmount(def.weight) || def.maxStack == 0u || def.name.empty()) {
        return false;
    }
    const bool equippable = isSlot(def.slot);
    switch (def.kind) {
        case ItemKind::Weapon:
            if (def.slot != EquipSlot::MainHand) {
                return false;
            }
            break;
        case ItemKind::Armor:
            if (!equippable || def.slot == EquipSlot::MainHand) {
                return false;
            }
            break;
        case ItemKind::Consumable:
        case ItemKind::Misc:
            if (def.slot != EquipSlot::None) {
                return false;
            }
            break;
        default:
            return false;
    }
    if ((equippable || !def.facts.empty()) && def.maxStack != 1u) {
        return false; // an individual: what is worn or has a history does not pile up
    }
    if (def.facts.size() > kMaxFacts || def.modifiers.size() > kMaxModifiers || (!def.modifiers.empty() && !equippable)) {
        return false;
    }
    u32 mask = 0;
    for (const FactDef& fact : def.facts) {
        if (fact.bit >= kMaxFacts || (mask & bitOf(fact.bit)) != 0u) {
            return false;
        }
        mask |= bitOf(fact.bit);
    }
    for (const FactDef& fact : def.facts) {
        if (fact.supersedes != kNoFact && (fact.supersedes >= kMaxFacts || fact.supersedes == fact.bit || (mask & bitOf(fact.supersedes)) == 0u)) {
            return false;
        }
    }
    for (usize i = 0; i < def.modifiers.size(); ++i) {
        const Modifier& m = def.modifiers[i];
        if (static_cast<usize>(m.stat) >= kStatCount || !std::isfinite(m.magnitude) ||
            (m.op != rpg::ModifierOp::Flat && m.op != rpg::ModifierOp::Percent)) {
            return false;
        }
        if (m.fact != kNoFact ? (m.fact >= kMaxFacts || (mask & bitOf(m.fact)) == 0u) : m.latent) {
            return false; // a latent property hangs on a fact
        }
        for (usize j = 0; j < i; ++j) {
            if (def.modifiers[j].stat == m.stat && def.modifiers[j].op == m.op) {
                return false; // one effect per (stat, operation) in a slot's group
            }
        }
    }
    if (def.kind == ItemKind::Weapon &&
        (!validAmount(def.weapon.damageScale) || !validAmount(def.weapon.staminaScale) ||
         static_cast<usize>(def.weapon.damage) >= rpg::kDamageTypeCount)) {
        return false;
    }
    if (def.kind == ItemKind::Consumable) {
        const ConsumableProps& c = def.consumable;
        bool gives               = false;
        for (const f32 amount : c.restore) {
            if (!validAmount(amount)) {
                return false;
            }
            gives = gives || amount > 0.0f;
        }
        if (!std::isfinite(c.magnitude) || !std::isfinite(c.duration) || static_cast<usize>(c.stat) >= kStatCount) {
            return false;
        }
        if (c.magnitude != 0.0f) {
            if (!(c.duration > 0.0f)) {
                return false;
            }
            gives = true;
        }
        if (!gives) {
            return false;
        }
    }

    const auto at = static_cast<u32>(m_defs.size());
    const auto it = std::lower_bound(m_index.begin(), m_index.end(), def.id,
                                     [](const Index& entry, DefId key) noexcept { return entry.id < key; });
    m_index.insert(it, Index{def.id, at});
    m_defs.push_back(std::move(def));
    return true;
}

// ---------------------------------------------------------------------------
// Holders
// ---------------------------------------------------------------------------
InventoryWorld::InventoryWorld(const InventoryConfig& config) : m_config(config) {}

InventoryWorld::Holder* InventoryWorld::find(HolderId id) noexcept {
    for (Holder& holder : m_holders) {
        if (holder.id == id) {
            return &holder;
        }
    }
    return nullptr;
}

const InventoryWorld::Holder* InventoryWorld::find(HolderId id) const noexcept {
    for (const Holder& holder : m_holders) {
        if (holder.id == id) {
            return &holder;
        }
    }
    return nullptr;
}

CarriedItem* InventoryWorld::entryOf(Holder& holder, ItemId item) noexcept {
    for (CarriedItem& entry : holder.entries) {
        if (entry.id == item) {
            return &entry;
        }
    }
    return nullptr;
}

u32 InventoryWorld::knownOf(const Holder& holder, ItemId item) noexcept {
    const auto it = std::lower_bound(holder.known.begin(), holder.known.end(), item,
                                     [](const Known& entry, ItemId key) noexcept { return entry.item < key; });
    return (it != holder.known.end() && it->item == item) ? it->facts : 0u;
}

bool InventoryWorld::createHolder(HolderId id) {
    if (id == kNoHolder || find(id) != nullptr) {
        return false;
    }
    Holder holder{};
    holder.id = id;
    holder.entries.reserve(64);
    holder.known.reserve(16);
    m_holders.push_back(std::move(holder));
    return true;
}

bool InventoryWorld::removeHolder(HolderId id) {
    Holder* holder = find(id);
    if (holder == nullptr) {
        return false;
    }
    clearEffects(*holder);
    m_holders.erase(m_holders.begin() + (holder - m_holders.data()));
    return true;
}

bool InventoryWorld::clearItems(HolderId id) {
    Holder* holder = find(id);
    if (holder == nullptr) {
        return false;
    }
    holder->entries.clear();
    holder->equipped = {};
    recount(*holder);
    syncAll(*holder);
    return true;
}

bool InventoryWorld::bind(HolderId id, rpg::RpgWorld& world, rpg::CombatantHandle combatant) {
    Holder* holder = find(id);
    if (holder == nullptr || !world.exists(combatant)) {
        return false;
    }
    if (holder->world != nullptr && (holder->world != &world || holder->combatant != combatant)) {
        clearEffects(*holder); // what the previous combatant wore comes off it
    }
    holder->world     = &world;
    holder->combatant = combatant;
    syncAll(*holder);
    return true;
}

void InventoryWorld::unbind(HolderId id) noexcept {
    if (Holder* holder = find(id)) {
        clearEffects(*holder);
        holder->world        = nullptr;
        holder->combatant    = {};
        holder->strengthSeen = -1.0f;
    }
}

// ---------------------------------------------------------------------------
// The RPG core: what is worn, and the weight of what is carried
// ---------------------------------------------------------------------------
void InventoryWorld::clearEffects(Holder& holder) {
    if (holder.world == nullptr || !holder.world->exists(holder.combatant)) {
        return;
    }
    for (usize slot = 0; slot < kEquipSlotCount; ++slot) {
        holder.world->removeEffects(holder.combatant, kWornGroupBase + static_cast<u32>(slot));
    }
    holder.world->removeEffects(holder.combatant, kBurdenGroup);
}

void InventoryWorld::syncSlot(Holder& holder, usize slot) {
    if (holder.world == nullptr || !holder.world->exists(holder.combatant)) {
        return;
    }
    const u32 group = kWornGroupBase + static_cast<u32>(slot);
    holder.world->removeEffects(holder.combatant, group);
    const ItemId worn = holder.equipped[slot];
    if (worn == kNoItem) {
        return;
    }
    const CarriedItem* entry = entryOf(holder, worn);
    const ItemDef* def       = entry != nullptr ? m_catalog.find(entry->def) : nullptr;
    if (def == nullptr) {
        return;
    }
    const u32 known = knownOf(holder, worn);
    for (const Modifier& modifier : def->modifiers) {
        if (modifier.latent && (known & bitOf(modifier.fact)) == 0u) {
            continue; // there, and asleep: nobody told its bearer
        }
        rpg::EffectDesc effect{};
        effect.target    = holder.combatant;
        effect.group     = group;
        effect.stat      = modifier.stat;
        effect.op        = modifier.op;
        effect.rule      = rpg::StackRule::Replace;
        effect.flags     = rpg::kEffectWorn;
        effect.magnitude = modifier.magnitude;
        effect.duration  = 0.0f; // until it is taken off
        holder.world->addEffect(effect);
    }
}

f32 InventoryWorld::capacityOf(const Holder& holder) const noexcept {
    const bool bound   = holder.world != nullptr && holder.world->exists(holder.combatant);
    const f32 strength = bound ? holder.world->stat(holder.combatant, rpg::Stat::Strength) : kUnboundStrength;
    return std::max(m_config.capacityBase + m_config.capacityPerStrength * strength, 0.0f);
}

void InventoryWorld::syncBurden(Holder& holder) {
    holder.burdened = holder.weight > capacityOf(holder) + kWeightEpsilon;
    if (holder.world == nullptr || !holder.world->exists(holder.combatant)) {
        return;
    }
    const bool has = holder.world->hasEffect(holder.combatant, kBurdenGroup);
    if (holder.burdened && !has) {
        rpg::EffectDesc effect{};
        effect.target    = holder.combatant;
        effect.group     = kBurdenGroup;
        effect.stat      = rpg::Stat::MoveSpeed;
        effect.op        = rpg::ModifierOp::Percent;
        effect.rule      = rpg::StackRule::Replace;
        effect.flags     = rpg::kEffectWorn;
        effect.magnitude = -std::clamp(m_config.burdenSlow, 0.0f, 0.95f);
        effect.duration  = 0.0f;
        holder.world->addEffect(effect);
    } else if (!holder.burdened && has) {
        holder.world->removeEffects(holder.combatant, kBurdenGroup);
    }
}

void InventoryWorld::syncAll(Holder& holder) {
    for (usize slot = 0; slot < kEquipSlotCount; ++slot) {
        syncSlot(holder, slot);
    }
    const bool bound    = holder.world != nullptr && holder.world->exists(holder.combatant);
    holder.strengthSeen = bound ? holder.world->stat(holder.combatant, rpg::Stat::Strength) : -1.0f;
    syncBurden(holder);
}

void InventoryWorld::recount(Holder& holder) const noexcept {
    f32 total = 0.0f;
    for (const CarriedItem& entry : holder.entries) {
        if (const ItemDef* def = m_catalog.find(entry.def)) {
            total += def->weight * static_cast<f32>(entry.count);
        }
    }
    holder.weight = total;
}

void InventoryWorld::update() {
    for (Holder& holder : m_holders) {
        if (holder.world == nullptr || !holder.world->exists(holder.combatant)) {
            continue;
        }
        // Strength changes outside this module (an effect that ran out, a
        // level gained): what the holder can carry follows it.
        const f32 strength = holder.world->stat(holder.combatant, rpg::Stat::Strength);
        if (strength != holder.strengthSeen) {
            holder.strengthSeen = strength;
            syncBurden(holder);
        }
    }
}

// ---------------------------------------------------------------------------
// What is carried
// ---------------------------------------------------------------------------
std::span<const CarriedItem> InventoryWorld::items(HolderId id) const noexcept {
    const Holder* holder = find(id);
    return holder != nullptr ? std::span<const CarriedItem>(holder->entries) : std::span<const CarriedItem>{};
}

const CarriedItem* InventoryWorld::item(HolderId id, ItemId item) const noexcept {
    const Holder* holder = find(id);
    if (holder == nullptr || item == kNoItem) {
        return nullptr;
    }
    for (const CarriedItem& entry : holder->entries) {
        if (entry.id == item) {
            return &entry;
        }
    }
    return nullptr;
}

const CarriedItem* InventoryWorld::firstOf(HolderId id, DefId def) const noexcept {
    const Holder* holder = find(id);
    if (holder == nullptr) {
        return nullptr;
    }
    for (const CarriedItem& entry : holder->entries) {
        if (entry.def == def) {
            return &entry;
        }
    }
    return nullptr;
}

u32 InventoryWorld::countOf(HolderId id, DefId def) const noexcept {
    u32 total = 0;
    for (const CarriedItem& entry : items(id)) {
        total += entry.def == def ? entry.count : 0u;
    }
    return total;
}

f32 InventoryWorld::weight(HolderId id) const noexcept {
    const Holder* holder = find(id);
    return holder != nullptr ? holder->weight : 0.0f;
}

f32 InventoryWorld::capacity(HolderId id) const noexcept {
    const Holder* holder = find(id);
    return holder != nullptr ? capacityOf(*holder) : 0.0f;
}

bool InventoryWorld::burdened(HolderId id) const noexcept {
    const Holder* holder = find(id);
    return holder != nullptr && holder->burdened;
}

u32 InventoryWorld::stackInto(Holder& holder, const ItemDef& def, u32 count, ItemId& firstRecord) {
    u32 left = count;
    for (CarriedItem& entry : holder.entries) {
        if (left == 0u) {
            break;
        }
        if (entry.def == def.id && entry.count < def.maxStack) {
            const u32 fits = std::min<u32>(left, def.maxStack - entry.count);
            entry.count += fits;
            left        -= fits;
            if (firstRecord == kNoItem) {
                firstRecord = entry.id;
            }
        }
    }
    while (left > 0u && holder.entries.size() < kMaxEntries) {
        const u32 fits = std::min<u32>(left, def.maxStack);
        holder.entries.push_back(CarriedItem{m_nextItem++, def.id, fits, EquipSlot::None});
        left -= fits;
        if (firstRecord == kNoItem) {
            firstRecord = holder.entries.back().id;
        }
    }
    return count - left;
}

void InventoryWorld::eraseEntry(Holder& holder, ItemId item) noexcept {
    for (usize i = 0; i < holder.entries.size(); ++i) {
        if (holder.entries[i].id == item) {
            holder.entries.erase(holder.entries.begin() + static_cast<std::ptrdiff_t>(i)); // the order of acquisition stays
            return;
        }
    }
}

AddResult InventoryWorld::add(HolderId id, DefId defId, u32 count) {
    AddResult result{};
    Holder* holder = find(id);
    if (holder == nullptr) {
        return result;
    }
    const ItemDef* def = m_catalog.find(defId);
    if (def == nullptr) {
        result.status = AddStatus::UnknownDefinition;
        return result;
    }
    if (count == 0u || count > kMaxAddCount) {
        result.status = AddStatus::InvalidCount;
        return result;
    }
    if (def->maxStack > 1u) {
        result.added = stackInto(*holder, *def, count, result.item);
    } else {
        while (result.added < count && holder->entries.size() < kMaxEntries) {
            holder->entries.push_back(CarriedItem{m_nextItem++, def->id, 1u, EquipSlot::None});
            if (result.item == kNoItem) {
                result.item = holder->entries.back().id;
            }
            ++result.added;
        }
    }
    result.status = result.added == count ? AddStatus::Added : result.added > 0u ? AddStatus::Partial : AddStatus::Full;
    recount(*holder);
    syncBurden(*holder);
    return result;
}

u32 InventoryWorld::remove(HolderId id, ItemId item, u32 count) {
    Holder* holder     = find(id);
    CarriedItem* entry = holder != nullptr ? entryOf(*holder, item) : nullptr;
    if (entry == nullptr || count == 0u) {
        return 0;
    }
    const u32 removed = std::min(count, entry->count);
    if (removed == entry->count) {
        const EquipSlot slot = entry->slot;
        eraseEntry(*holder, item);
        if (isSlot(slot)) {
            holder->equipped[index(slot)] = kNoItem;
            syncSlot(*holder, index(slot));
        }
    } else {
        entry->count -= removed;
    }
    recount(*holder);
    syncBurden(*holder);
    return removed;
}

// ---------------------------------------------------------------------------
// The world
// ---------------------------------------------------------------------------
LooseItem* InventoryWorld::looseMut(ItemId loose) noexcept {
    const auto it = std::lower_bound(m_loose.begin(), m_loose.end(), loose,
                                     [](const LooseItem& entry, ItemId key) noexcept { return entry.id < key; });
    return (it != m_loose.end() && it->id == loose && loose != kNoItem) ? &*it : nullptr;
}

const LooseItem* InventoryWorld::loose(ItemId loose) const noexcept {
    const auto it = std::lower_bound(m_loose.begin(), m_loose.end(), loose,
                                     [](const LooseItem& entry, ItemId key) noexcept { return entry.id < key; });
    return (it != m_loose.end() && it->id == loose && loose != kNoItem) ? &*it : nullptr;
}

const LooseItem* InventoryWorld::looseOfBody(BodyHandle body) const noexcept {
    if (body.isNull()) {
        return nullptr;
    }
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_looseBodies.begin(), m_looseBodies.end(), bits,
                                      [](const BodyIndex& entry, u64 key) noexcept { return entry.body < key; });
    return (it != m_looseBodies.end() && it->body == bits) ? loose(it->item) : nullptr;
}

void InventoryWorld::indexBody(ItemId loose, BodyHandle body) {
    if (body.isNull()) {
        return;
    }
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_looseBodies.begin(), m_looseBodies.end(), bits,
                                      [](const BodyIndex& entry, u64 key) noexcept { return entry.body < key; });
    if (it != m_looseBodies.end() && it->body == bits) {
        it->item = loose;
    } else {
        m_looseBodies.insert(it, BodyIndex{bits, loose});
    }
}

void InventoryWorld::unindexBody(BodyHandle body) noexcept {
    if (body.isNull()) {
        return;
    }
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_looseBodies.begin(), m_looseBodies.end(), bits,
                                      [](const BodyIndex& entry, u64 key) noexcept { return entry.body < key; });
    if (it != m_looseBodies.end() && it->body == bits) {
        m_looseBodies.erase(it);
    }
}

void InventoryWorld::eraseLoose(ItemId loose) noexcept {
    if (LooseItem* record = looseMut(loose)) {
        unindexBody(record->body);
        m_loose.erase(m_loose.begin() + (record - m_loose.data()));
    }
}

ItemId InventoryWorld::spawnLoose(DefId defId, u32 count, BodyHandle body) {
    const ItemDef* def = m_catalog.find(defId);
    if (def == nullptr || count == 0u || count > def->maxStack) {
        return kNoItem;
    }
    const ItemId id = m_nextItem++;
    m_loose.push_back(LooseItem{id, defId, count, body}); // ids only grow: still sorted
    indexBody(id, body);
    return id;
}

bool InventoryWorld::setLooseBody(ItemId loose, BodyHandle body) {
    LooseItem* record = looseMut(loose);
    if (record == nullptr) {
        return false;
    }
    unindexBody(record->body);
    record->body = body;
    indexBody(loose, body);
    return true;
}

void InventoryWorld::clearLoose() noexcept {
    m_loose.clear();
    m_looseBodies.clear();
}

GiveResult InventoryWorld::give(HolderId fromId, HolderId toId, ItemId item, u32 count) {
    GiveResult result{};
    Holder* from = find(fromId);
    Holder* to   = find(toId);
    if (from == nullptr || to == nullptr || from == to) {
        result.status = GiveStatus::UnknownHolder;
        return result;
    }
    CarriedItem* entry = entryOf(*from, item);
    const ItemDef* def = entry != nullptr ? m_catalog.find(entry->def) : nullptr;
    if (def == nullptr) {
        return result; // NotCarried
    }
    result.def = entry->def;
    if ((def->flags & kItemBound) != 0u) {
        result.status = GiveStatus::Bound;
        return result;
    }
    if (count == 0u || count > entry->count) {
        result.status = GiveStatus::InvalidCount;
        return result;
    }
    if (def->maxStack > 1u) {
        result.given = stackInto(*to, *def, count, result.item);
        entry = entryOf(*from, item); // still there: only the receiver's records changed
        if (result.given == entry->count) {
            eraseEntry(*from, item);
        } else {
            entry->count -= result.given;
        }
    } else if (to->entries.size() < kMaxEntries) {
        const EquipSlot slot = entry->slot;
        eraseEntry(*from, item);
        if (isSlot(slot)) {
            from->equipped[index(slot)] = kNoItem;
            syncSlot(*from, index(slot));
            result.unequipped = true;
        }
        to->entries.push_back(CarriedItem{item, def->id, 1u, EquipSlot::None}); // the same individual
        result.item  = item;
        result.given = 1u;
    }
    result.status = result.given == 0u ? GiveStatus::Full : result.given < count ? GiveStatus::Partial : GiveStatus::Given;
    recount(*from);
    syncBurden(*from);
    recount(*to);
    syncBurden(*to);
    return result;
}

TakeResult InventoryWorld::take(HolderId id, ItemId looseId) {
    TakeResult result{};
    Holder* holder = find(id);
    if (holder == nullptr) {
        result.status = TakeStatus::UnknownHolder;
        return result;
    }
    LooseItem* record  = looseMut(looseId);
    const ItemDef* def = record != nullptr ? m_catalog.find(record->def) : nullptr;
    if (def == nullptr) {
        return result; // NotLoose
    }
    result.def  = record->def;
    result.body = record->body;
    if (def->maxStack > 1u) {
        result.taken = stackInto(*holder, *def, record->count, result.item);
    } else if (holder->entries.size() < kMaxEntries) {
        holder->entries.push_back(CarriedItem{record->id, record->def, 1u, EquipSlot::None}); // the same individual
        result.item  = record->id;
        result.taken = 1u;
    }
    result.left = record->count - result.taken;
    if (result.left == 0u) {
        eraseLoose(looseId);
    } else {
        record->count = result.left;
    }
    result.status = result.taken == 0u ? TakeStatus::Full : result.left > 0u ? TakeStatus::Partial : TakeStatus::Taken;
    recount(*holder);
    syncBurden(*holder);
    return result;
}

DropResult InventoryWorld::drop(HolderId id, ItemId item, u32 count) {
    DropResult result{};
    Holder* holder = find(id);
    if (holder == nullptr) {
        result.status = DropStatus::UnknownHolder;
        return result;
    }
    CarriedItem* entry = entryOf(*holder, item);
    const ItemDef* def = entry != nullptr ? m_catalog.find(entry->def) : nullptr;
    if (def == nullptr) {
        return result; // NotCarried
    }
    result.def = entry->def;
    if ((def->flags & kItemBound) != 0u) {
        result.status = DropStatus::Bound;
        return result;
    }
    if (count == 0u || count > entry->count) {
        result.status = DropStatus::InvalidCount;
        return result;
    }
    const bool whole     = count == entry->count;
    const EquipSlot slot = entry->slot;
    // The whole record leaves with its identity; part of a stack is a new record.
    const ItemId looseId = whole ? entry->id : m_nextItem++;
    if (whole) {
        eraseEntry(*holder, item);
        if (isSlot(slot)) {
            holder->equipped[index(slot)] = kNoItem;
            syncSlot(*holder, index(slot));
            result.unequipped = true;
        }
    } else {
        entry->count -= count;
    }
    const auto at = std::lower_bound(m_loose.begin(), m_loose.end(), looseId,
                                     [](const LooseItem& record, ItemId key) noexcept { return record.id < key; });
    m_loose.insert(at, LooseItem{looseId, result.def, count, BodyHandle{}});
    result.status = DropStatus::Dropped;
    result.loose  = looseId;
    result.count  = count;
    recount(*holder);
    syncBurden(*holder);
    return result;
}

// ---------------------------------------------------------------------------
// Equipment
// ---------------------------------------------------------------------------
EquipResult InventoryWorld::equip(HolderId id, ItemId item) {
    EquipResult result{};
    Holder* holder = find(id);
    if (holder == nullptr) {
        result.status = EquipStatus::UnknownHolder;
        return result;
    }
    CarriedItem* entry = entryOf(*holder, item);
    const ItemDef* def = entry != nullptr ? m_catalog.find(entry->def) : nullptr;
    if (def == nullptr) {
        return result; // NotCarried
    }
    if (!isSlot(def->slot)) {
        result.status = EquipStatus::NotEquippable;
        return result;
    }
    const usize slot = index(def->slot);
    result.slot      = def->slot;
    if (holder->equipped[slot] == item) {
        result.status = EquipStatus::AlreadyEquipped;
        return result;
    }
    result.replaced = holder->equipped[slot];
    if (CarriedItem* previous = entryOf(*holder, result.replaced)) {
        previous->slot = EquipSlot::None;
    }
    holder->equipped[slot] = item;
    entry->slot            = def->slot;
    syncSlot(*holder, slot);
    result.status = EquipStatus::Equipped;
    return result;
}

bool InventoryWorld::unequip(HolderId id, EquipSlot slot) {
    Holder* holder = find(id);
    if (holder == nullptr || !isSlot(slot) || holder->equipped[index(slot)] == kNoItem) {
        return false;
    }
    if (CarriedItem* entry = entryOf(*holder, holder->equipped[index(slot)])) {
        entry->slot = EquipSlot::None;
    }
    holder->equipped[index(slot)] = kNoItem;
    syncSlot(*holder, index(slot));
    return true;
}

ItemId InventoryWorld::equipped(HolderId id, EquipSlot slot) const noexcept {
    const Holder* holder = find(id);
    return (holder != nullptr && isSlot(slot)) ? holder->equipped[index(slot)] : kNoItem;
}

const ItemDef* InventoryWorld::equippedDef(HolderId id, EquipSlot slot) const noexcept {
    const CarriedItem* entry = item(id, equipped(id, slot));
    return entry != nullptr ? m_catalog.find(entry->def) : nullptr;
}

// ---------------------------------------------------------------------------
// Use
// ---------------------------------------------------------------------------
UseResult InventoryWorld::use(HolderId id, ItemId item) {
    UseResult result{};
    Holder* holder = find(id);
    if (holder == nullptr) {
        result.status = UseStatus::UnknownHolder;
        return result;
    }
    CarriedItem* entry = entryOf(*holder, item);
    const ItemDef* def = entry != nullptr ? m_catalog.find(entry->def) : nullptr;
    if (def == nullptr) {
        return result; // NotCarried
    }
    result.def  = def->id;
    result.left = entry->count;
    if (def->kind != ItemKind::Consumable) {
        result.status = UseStatus::NotUsable;
        return result;
    }
    if (holder->world == nullptr || !holder->world->exists(holder->combatant)) {
        result.status = UseStatus::NoCombatant;
        return result;
    }
    rpg::RpgWorld& world             = *holder->world;
    const rpg::CombatantHandle who   = holder->combatant;
    if (!world.isAlive(who)) {
        result.status = UseStatus::Dead;
        return result;
    }
    const ConsumableProps& c = def->consumable;
    // Nothing is wasted: a draught that would give back nothing, and does
    // nothing else, stays in the bag.
    bool room = false;
    for (usize r = 0; r < kResourceCount; ++r) {
        const auto resource = static_cast<rpg::Resource>(r);
        room = room || (c.restore[r] > 0.0f && world.resourceMax(who, resource) - world.resource(who, resource) > kRestoreEpsilon);
    }
    if (!room && c.magnitude == 0.0f) {
        result.status = UseStatus::NothingToDo;
        return result;
    }
    if (c.magnitude != 0.0f) {
        rpg::EffectDesc effect{};
        effect.target    = who;
        effect.source    = who;
        effect.group     = kConsumedGroupBase | (def->id & 0x00FFFFFFu);
        effect.stat      = c.stat;
        effect.op        = c.op;
        effect.rule      = rpg::StackRule::Replace; // another of the same starts it again: it does not pile up
        effect.flags     = static_cast<u8>(c.effectFlags & static_cast<u8>(~rpg::kEffectWorn));
        effect.magnitude = c.magnitude;
        effect.duration  = c.duration;
        result.effectApplied = !world.addEffect(effect).isNull();
        if (!result.effectApplied && !room) {
            result.status = UseStatus::NothingToDo;
            return result;
        }
    }
    for (usize r = 0; r < kResourceCount; ++r) {
        if (c.restore[r] > 0.0f) {
            result.restored[r] = world.restore(who, static_cast<rpg::Resource>(r), c.restore[r]);
        }
    }
    result.left   = entry->count - 1u;
    result.status = UseStatus::Used;
    remove(id, item, 1u);
    return result;
}

// ---------------------------------------------------------------------------
// Knowledge
// ---------------------------------------------------------------------------
u32 InventoryWorld::knownFacts(HolderId id, ItemId item) const noexcept {
    const Holder* holder = find(id);
    return holder != nullptr ? knownOf(*holder, item) : 0u;
}

RevealStatus InventoryWorld::reveal(HolderId id, ItemId item, u8 fact) {
    Holder* holder = find(id);
    if (holder == nullptr) {
        return RevealStatus::UnknownHolder;
    }
    DefId defId              = kNoDef;
    const CarriedItem* entry = entryOf(*holder, item);
    if (entry != nullptr) {
        defId = entry->def;
    } else if (const LooseItem* record = loose(item)) {
        defId = record->def;
    }
    const ItemDef* def = m_catalog.find(defId);
    if (def == nullptr) {
        return RevealStatus::UnknownItem;
    }
    if (fact >= kMaxFacts || (Catalog::factMask(*def) & bitOf(fact)) == 0u) {
        return RevealStatus::NoSuchFact;
    }
    auto it = std::lower_bound(holder->known.begin(), holder->known.end(), item,
                               [](const Known& known, ItemId key) noexcept { return known.item < key; });
    if (it == holder->known.end() || it->item != item) {
        if (holder->known.size() >= kMaxKnown) {
            return RevealStatus::Full;
        }
        it = holder->known.insert(it, Known{item, defId, 0u});
    }
    if ((it->facts & bitOf(fact)) != 0u) {
        return RevealStatus::AlreadyKnown;
    }
    it->facts |= bitOf(fact);
    if (entry != nullptr && isSlot(entry->slot)) {
        syncSlot(*holder, index(entry->slot)); // a latent property that hung on this fact wakes up
    }
    return RevealStatus::Revealed;
}

Presentation InventoryWorld::project(const ItemDef& def, u32 known) noexcept {
    Presentation shown{};
    shown.valid       = true;
    shown.def         = &def;
    shown.name        = def.name;
    shown.description = def.description;
    for (const FactDef& fact : def.facts) {
        const bool knows = (known & bitOf(fact.bit)) != 0u;
        if (!knows) {
            ++shown.undiscovered;
            continue;
        }
        if (fact.kind == FactKind::Name && !def.trueName.empty()) {
            shown.name = def.trueName;
        }
        // What was believed and has since been corrected is not repeated.
        bool corrected = false;
        for (const FactDef& other : def.facts) {
            corrected = corrected || (other.supersedes == fact.bit && (known & bitOf(other.bit)) != 0u);
        }
        if (!corrected && shown.factCount < kMaxFacts) {
            shown.facts[shown.factCount++] = &fact;
        }
    }
    for (const Modifier& modifier : def.modifiers) {
        if ((modifier.fact == kNoFact || (known & bitOf(modifier.fact)) != 0u) && shown.modifierCount < kMaxModifiers) {
            shown.modifiers[shown.modifierCount++] = modifier;
        }
    }
    return shown;
}

Presentation InventoryWorld::present(HolderId viewer, ItemId item) const noexcept {
    DefId defId = kNoDef;
    if (const CarriedItem* entry = this->item(viewer, item)) {
        defId = entry->def;
    } else if (const LooseItem* record = loose(item)) {
        defId = record->def;
    }
    const ItemDef* def = m_catalog.find(defId);
    return def != nullptr ? project(*def, knownFacts(viewer, item)) : Presentation{};
}

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------
// Layout, little-endian (version 1):
//   u32 magic, u16 version, u16 reserved (0), u64 holder, u64 next item id
//   u16 records    then per record: u64 item, u32 definition, u32 count, u8 slot (255: not worn)
//   u16 known      then per individual: u64 item, u32 definition, u32 fact bits
//   u64 FNV-1a of everything before it
// Definitions are named by their stable ids and facts by their bits, never by
// position: the catalog may grow and be reordered between a save and a load.
bool InventoryWorld::save(HolderId id, std::vector<u8>& out) const {
    out.clear();
    const Holder* holder = find(id);
    if (holder == nullptr) {
        return false;
    }
    put32(out, kSaveMagic);
    put16(out, kSaveVersion);
    put16(out, 0u);
    put64(out, holder->id);
    put64(out, m_nextItem);
    put16(out, static_cast<u16>(holder->entries.size()));
    for (const CarriedItem& entry : holder->entries) {
        put64(out, entry.id);
        put32(out, entry.def);
        put32(out, entry.count);
        put8(out, static_cast<u8>(entry.slot));
    }
    put16(out, static_cast<u16>(holder->known.size()));
    for (const Known& known : holder->known) {
        put64(out, known.item);
        put32(out, known.def);
        put32(out, known.facts);
    }
    put64(out, checksum(out));
    return true;
}

RestoreResult InventoryWorld::restore(std::span<const u8> data, std::vector<BodyHandle>* displaced) {
    RestoreResult result{};
    constexpr usize kHeader = 4 + 2 + 2 + 8 + 8;
    if (data.size() < kHeader + 2 + 2 + 8) {
        return result; // TooShort
    }
    const auto fail = [&result](RestoreStatus status) {
        result.status = status;
        return result;
    };
    Reader in{data.first(data.size() - 8)};
    if (in.get32() != kSaveMagic) {
        return fail(RestoreStatus::BadMagic);
    }
    if (in.get16() != kSaveVersion) {
        return fail(RestoreStatus::BadVersion);
    }
    Reader tail{data.last(8)};
    if (tail.get64() != checksum(data.first(data.size() - 8))) {
        return fail(RestoreStatus::BadChecksum);
    }
    if (in.get16() != 0u) {
        return fail(RestoreStatus::BadLayout);
    }
    const HolderId holderId = in.get64();
    const ItemId nextItem   = in.get64();
    if (holderId == kNoHolder) {
        return fail(RestoreStatus::BadHolder);
    }
    if (nextItem == kNoItem) {
        return fail(RestoreStatus::InvalidValue);
    }

    // Everything is read and checked into these before the world is touched.
    std::vector<CarriedItem> entries;
    std::vector<Known> known;
    std::array<ItemId, kEquipSlotCount> worn{};

    const u16 entryCount = in.get16();
    if (entryCount > kMaxEntries || !in.has(static_cast<usize>(entryCount) * 17u)) {
        return fail(RestoreStatus::BadLayout);
    }
    entries.reserve(std::max<usize>(entryCount, 64u));
    for (u16 i = 0; i < entryCount; ++i) {
        CarriedItem entry{};
        entry.id      = in.get64();
        entry.def     = in.get32();
        entry.count   = in.get32();
        const u8 slot = in.get8();
        const ItemDef* def = m_catalog.find(entry.def);
        if (def == nullptr) {
            return fail(RestoreStatus::UnknownDefinition);
        }
        if (entry.id == kNoItem || entry.id >= nextItem || entry.count == 0u || entry.count > def->maxStack) {
            return fail(RestoreStatus::InvalidValue);
        }
        for (const CarriedItem& other : entries) {
            if (other.id == entry.id) {
                return fail(RestoreStatus::Duplicate);
            }
        }
        if (slot != kSlotNone) {
            if (slot >= kEquipSlotCount || static_cast<u8>(def->slot) != slot) {
                return fail(RestoreStatus::InvalidValue);
            }
            if (worn[slot] != kNoItem) {
                return fail(RestoreStatus::Duplicate);
            }
            worn[slot] = entry.id;
        }
        entry.slot = static_cast<EquipSlot>(slot);
        entries.push_back(entry);
    }

    const u16 knownCount = in.get16();
    if (knownCount > kMaxKnown || !in.has(static_cast<usize>(knownCount) * 16u)) {
        return fail(RestoreStatus::BadLayout);
    }
    known.reserve(std::max<usize>(knownCount, 16u));
    for (u16 i = 0; i < knownCount; ++i) {
        Known record{};
        record.item  = in.get64();
        record.def   = in.get32();
        record.facts = in.get32();
        const ItemDef* def = m_catalog.find(record.def);
        if (def == nullptr) {
            return fail(RestoreStatus::UnknownDefinition);
        }
        if (record.item == kNoItem || record.item >= nextItem || (record.facts & ~Catalog::factMask(*def)) != 0u) {
            return fail(RestoreStatus::InvalidValue);
        }
        for (const Known& other : known) {
            if (other.item == record.item) {
                return fail(RestoreStatus::Duplicate);
            }
        }
        for (const CarriedItem& entry : entries) {
            if (entry.id == record.item && entry.def != record.def) {
                return fail(RestoreStatus::InvalidValue); // knowledge about one thing, filed under another
            }
        }
        known.push_back(record);
    }
    if (!in.ok || in.at != in.data.size()) {
        return fail(RestoreStatus::BadLayout);
    }

    // Valid: from here on nothing fails.
    std::sort(known.begin(), known.end(), [](const Known& a, const Known& b) noexcept { return a.item < b.item; });
    Holder* holder = find(holderId);
    if (holder == nullptr) {
        createHolder(holderId);
        holder = find(holderId);
    }
    holder->entries  = std::move(entries);
    holder->known    = std::move(known);
    holder->equipped = worn;
    m_nextItem       = std::max(m_nextItem, nextItem);
    // A thing is in one place: what the bytes say is carried does not also
    // lie in the world, nor sit in another holder's bag.
    for (const CarriedItem& entry : holder->entries) {
        if (const LooseItem* record = loose(entry.id)) {
            if (displaced != nullptr && !record->body.isNull()) {
                displaced->push_back(record->body);
            }
            eraseLoose(entry.id);
        }
        for (Holder& other : m_holders) {
            if (other.id == holderId) {
                continue;
            }
            if (CarriedItem* theirs = entryOf(other, entry.id)) {
                const EquipSlot slot = theirs->slot;
                eraseEntry(other, entry.id);
                if (isSlot(slot)) {
                    other.equipped[index(slot)] = kNoItem;
                    syncSlot(other, index(slot));
                }
                recount(other);
                syncBurden(other);
            }
        }
    }
    recount(*holder);
    syncAll(*holder);
    result.status = RestoreStatus::Ok;
    result.holder = holderId;
    return result;
}

} // namespace agi::inventory
