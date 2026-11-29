#pragma once

#include "agi/Engine.hpp"

#include <span>
#include <string_view>

namespace agi::sandbox {

// The experimental items of the village (v0.6.4): what the inventory system
// is tried with, not content of the game. Names, numbers, the old sword and
// everything said about it are provisional and none of it is canon.
//
// Three tables, kept apart as the engine keeps them apart:
//   definitions   what each kind of thing is (inventory::ItemDef), by stable id;
//   visuals       what represents it (ItemVisual), by stable VisualId: today an
//                 archetype of the .scene and a plain box for a world with no
//                 models; later whatever AGI Forge produces;
//   scene keys    how the .scene names an item it places (`item_<key>`).
// Ids are for ever: saves name definitions by them. Do not renumber or reuse.
namespace item {
// Weapons
inline constexpr inventory::DefId SteelSword     = 1001;
inline constexpr inventory::DefId NullifierSword = 1002;
inline constexpr inventory::DefId ReflectorSword = 1003;
inline constexpr inventory::DefId AbsorberSword  = 1004;
inline constexpr inventory::DefId IronAxe        = 1010;
inline constexpr inventory::DefId IronMace       = 1011;
inline constexpr inventory::DefId Dagger         = 1012;
inline constexpr inventory::DefId OldSword       = 1020; // an object with a history (Legacies, IDEA-0025)
// Armour
inline constexpr inventory::DefId LeatherCap     = 1100;
inline constexpr inventory::DefId IronHelm       = 1101;
inline constexpr inventory::DefId LeatherJerkin  = 1110;
inline constexpr inventory::DefId IronCuirass    = 1111;
inline constexpr inventory::DefId RuneCloak      = 1112;
inline constexpr inventory::DefId IronGauntlets  = 1120;
inline constexpr inventory::DefId LeatherBoots   = 1130;
// Consumables
inline constexpr inventory::DefId HealthPotion   = 1200;
inline constexpr inventory::DefId ManaPotion     = 1201;
inline constexpr inventory::DefId StaminaDraught = 1202;
inline constexpr inventory::DefId Bread          = 1203;
inline constexpr inventory::DefId StrengthElixir = 1204;
// Other things
inline constexpr inventory::DefId IronIngot      = 1300;
inline constexpr inventory::DefId CoinPouch      = 1301;
inline constexpr inventory::DefId Anvil          = 1302;
} // namespace item

// inventory::WeaponProps::technique, as this game numbers it: which artifact
// the blade is, if it is one.
namespace technique {
inline constexpr u32 None      = 0;
inline constexpr u32 Nullifier = 1;
inline constexpr u32 Reflector = 2;
inline constexpr u32 Absorber  = 3;
} // namespace technique

// Facts of the old sword (bits are its identity inside the definition).
namespace oldsword {
inline constexpr u8 Craft      = 0;
inline constexpr u8 Maker      = 1;
inline constexpr u8 CoastGuess = 2; // a first belief about where it comes from
inline constexpr u8 Highlands  = 3; // corrects it
inline constexpr u8 Name       = 4;
inline constexpr u8 Edge       = 5; // a property that acts unseen
inline constexpr u8 Resolve    = 6; // a property that sleeps until it is known
} // namespace oldsword

// What represents an item. `archetype` is an archetype of the village .scene
// (a dropped item is instantiated from it); `halfExtents` is the body an item
// gets where there are no models (the headless tests).
struct ItemVisual {
    inventory::VisualId id{inventory::kNoVisual};
    std::string_view    archetype;
    math::Vec3          halfExtents{0.1f, 0.1f, 0.1f};
};

// Scale every item model is placed with (the .scene uses the same number): a
// dagger at its real size is hard to see on the ground and harder to aim at.
inline constexpr f32 kItemModelScale = 1.3f;

// Registers every definition. False if any was refused.
bool registerInventoryContent(inventory::Catalog& catalog);
[[nodiscard]] const ItemVisual* itemVisual(inventory::VisualId id) noexcept;
// The definition a .scene object named `item_<key>`, `item_<key>_<n>` or
// `item_<key>_x<count>[_<n>]` places, and how many of it (kNoDef: not an item).
[[nodiscard]] inventory::DefId itemOfSceneName(std::string_view objectName, u32& count) noexcept;
[[nodiscard]] std::string_view itemSceneKey(inventory::DefId def) noexcept;
// What the bench character starts with: the four swords of v0.6, nothing else.
[[nodiscard]] std::span<const inventory::DefId> startingKit() noexcept;

} // namespace agi::sandbox
