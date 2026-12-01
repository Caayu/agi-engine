#pragma once

#include "agi/Engine.hpp"

#include <span>
#include <string_view>

namespace agi::sandbox {

// The experimental progression content of the village (v0.6.3): which skills
// there are, what practising each of them improves, what can be learned,
// acquired and trained, and from where. The engine (agi::progression) knows
// none of this: it is data registered once in a Catalog.
//
// Every name here is a bench placeholder and every number an experimental
// default. Nothing in this file is canon: no teacher, place, vestige or
// entity of the game's world is named, and the stations of the yard stand for
// kinds of source, not for content that exists.
//
// The numbers below are identities that saves name. Never renumber or reuse
// one; a definition that goes away leaves its number unused.

// The one character of the village: the player. An identity, not a handle.
inline constexpr progression::CharacterId kPlayerCharacter = 1;

namespace skill {
inline constexpr progression::DefId Telekinesis = 1001;
inline constexpr progression::DefId Gravity     = 1002;
inline constexpr progression::DefId Enhancement = 1003;
inline constexpr progression::DefId EnergySlash = 1004;
inline constexpr progression::DefId Fire        = 1005;
inline constexpr progression::DefId Frost       = 1006;
inline constexpr progression::DefId Lightning   = 1007;
inline constexpr progression::DefId Water       = 1008;
inline constexpr progression::DefId Wind        = 1009;
inline constexpr progression::DefId Blade       = 1010; // attacking and guarding with a weapon
inline constexpr progression::DefId Artifacts   = 1011; // the antimagic swords: apart from conventional magic
inline constexpr progression::DefId Athletics   = 1012;
inline constexpr u32 kCount = 12;
} // namespace skill

// What can be known. The first nine are the abilities of v0.6 to v0.6.2; the
// rest are what v0.6.3 adds to show knowledge apart from capacity.
namespace knowledge {
inline constexpr progression::DefId Telekinesis  = 2001;
inline constexpr progression::DefId GravityField = 2002;
inline constexpr progression::DefId EnergySlash  = 2003;
inline constexpr progression::DefId Enhancement  = 2004;
inline constexpr progression::DefId Fire         = 2005;
inline constexpr progression::DefId Frost        = 2006;
inline constexpr progression::DefId Lightning    = 2007;
inline constexpr progression::DefId Water        = 2008;
inline constexpr progression::DefId Wind         = 2009;
// A technique of gravity that asks more mana than a beginner's reserve holds,
// and some control: known is not the same as usable.
inline constexpr progression::DefId Singularity  = 2010;
// A technique that only exists for who acquired the capability below.
inline constexpr progression::DefId AnchoredZone = 2011;
// v0.6.7C: the character's own gravity turned to the surface it aims at.
inline constexpr progression::DefId Reorientation = 2012;
// A principle: an understanding that makes holding by telekinesis cheaper.
inline constexpr progression::DefId SustainEconomy = 2020;
} // namespace knowledge

namespace unlock {
inline constexpr progression::DefId Anchoring = 3001; // casting a zone of fire or cold where one looks, with no bolt
} // namespace unlock

namespace source {
// Lessons (SourceKind::Knowledge), in the order the teaching station offers them.
inline constexpr progression::DefId LessonGravity     = 4001;
inline constexpr progression::DefId LessonEnhancement = 4002;
inline constexpr progression::DefId LessonSlash       = 4003;
inline constexpr progression::DefId LessonFire        = 4004;
inline constexpr progression::DefId LessonFrost       = 4005;
inline constexpr progression::DefId LessonLightning   = 4006;
inline constexpr progression::DefId LessonWater       = 4007;
inline constexpr progression::DefId LessonWind        = 4008;
inline constexpr progression::DefId LessonSingularity = 4009;
inline constexpr progression::DefId LessonEconomy     = 4010;
// Parcels of capacity (SourceKind::Capacity): three, each acquired once.
inline constexpr progression::DefId ParcelA = 4101;
inline constexpr progression::DefId ParcelB = 4102;
inline constexpr progression::DefId ParcelC = 4103;
// Training of the body (SourceKind::Training): several times, each asking more practice.
inline constexpr progression::DefId Conditioning = 4201;
// A unique capability (SourceKind::Unique).
inline constexpr progression::DefId Vestige = 4301;
} // namespace source

// A fixture of the yard that stands for a kind of source. Each use offers the
// first of its sources the character can still acquire from.
struct StationInfo {
    std::string_view                  sceneName; // of the object in the .scene
    std::string_view                  title;     // as shown
    progression::SourceKind           kind;
    std::span<const progression::DefId> sources;
};
[[nodiscard]] std::span<const StationInfo> progressionStations() noexcept;

// Starting points to try the rules from (test bench). Not classes.
enum class Profile : u8 {
    Bench,    // the character of v0.6.2: knows the nine abilities, has practised nothing
    Novice,   // a commoner: a smaller reserve, and telekinesis alone
    Veteran,  // practised, taught, with a larger reserve
    Restored  // whatever a save held
};
inline constexpr u32 kProfileCount = 3; // the ones the bench cycles through

[[nodiscard]] std::string_view profileName(Profile profile) noexcept;

// Registers every definition above. Call once, on an empty catalog. False if
// any of them was refused (a mistake in this file).
bool registerProgressionContent(progression::Catalog& catalog);

// Gives a character that was just reset what a profile starts with: what it
// knows, how practised it is, what it already acquired. Attributes (the
// origin) are set by the caller before.
void applyProfile(progression::ProgressionWorld& world, progression::CharacterId character, Profile profile);

// Fundamental attributes a profile starts from, when it has its own (Novice).
// False: use the bench's attribute set.
[[nodiscard]] bool profileAttributes(Profile profile, std::array<f32, rpg::kStatCount>& origin) noexcept;

} // namespace agi::sandbox
