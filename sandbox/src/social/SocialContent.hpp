#pragma once

#include "agi/identity/Identity.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/social/Social.hpp"

#include <span>
#include <string_view>

namespace agi::sandbox {

// The experimental society of the village (v0.6.5): who stands in the social
// yard, what each one cares about, which groups there are, the law of the
// village, who owns what the .scene places, and who talks to whom when the
// bench asks for a round of conversation. Names, values, laws and numbers are
// provisional and none of it is canon. The people of the yard are
// representations for trying the system (a box with a face); since the First
// Playable five inhabitants of the village share the same rules.
//
// Ids are for ever: saves name characters and groups by them. Do not renumber
// or reuse. The player is progression's kPlayerCharacter (1).
namespace person {
inline constexpr identity::CharacterId Ingrid = 101; // of the Jarl's guard: the law's eyes
inline constexpr identity::CharacterId Leif   = 102; // a villager, where a blow can be seen
inline constexpr identity::CharacterId Astrid = 103; // talks to everybody, sees little
inline constexpr identity::CharacterId Ulf    = 104; // an outlaw: despises the village and its law
inline constexpr identity::CharacterId Bjorn  = 105; // the smith: owns the goods laid out in the yard
inline constexpr identity::CharacterId Hilda  = 106; // hurt: somebody to help
inline constexpr identity::CharacterId Sigrid = 107; // would see Tove, but for the house
inline constexpr identity::CharacterId Tove   = 108; // stands with her back to the yard
// The inhabitants of the village (First Playable, v0.7.1): characters with
// conversations (assets/village/dialogue/vilarejo.dlg), not bench pieces.
inline constexpr identity::CharacterId Eirik    = 109; // the smith, at the forge west of the square
inline constexpr identity::CharacterId Ragnhild = 110; // keeps the inn in the great hall
inline constexpr identity::CharacterId Torvald  = 111; // of the Jarl's guard, at the south road; hurt
inline constexpr identity::CharacterId Solveig  = 112; // the herbalist, in the garden east of the square
inline constexpr identity::CharacterId Halvard  = 113; // studies the runes, by the north terrace
} // namespace person

namespace group {
inline constexpr identity::GroupId Village  = 1;
inline constexpr identity::GroupId Guard    = 2; // the authority of the village's law
inline constexpr identity::GroupId Outlaws  = 3;
} // namespace group

// The village is one place with rules today; the contract takes more.
inline constexpr social::RegionId kVillageRegion = 1;

struct PersonInfo {
    identity::CharacterId id;
    std::string_view      sceneName; // social_person_<key> in the .scene
    std::string_view      name;
    std::string_view      role;
    identity::GroupId     groups[2];
    social::Values        values;
    f32                   sightRange;
    f32                   identifyRange;
    f32                   healthShare;   // at the start of every experiment (Hilda is hurt)
};

[[nodiscard]] std::span<const PersonInfo> socialPeople() noexcept;
[[nodiscard]] const PersonInfo* findPerson(identity::CharacterId id) noexcept;

// Who owns what the .scene places, by object name.
struct OwnedObject {
    std::string_view      sceneName;
    identity::CharacterId owner;
};
[[nodiscard]] std::span<const OwnedObject> socialOwnedObjects() noexcept;

// A round of conversation on the bench: each pair, in order, speaker first.
struct Conversation {
    identity::CharacterId speaker;
    identity::CharacterId listener;
};
[[nodiscard]] std::span<const Conversation> socialConversations() noexcept;

// The place with rules a position is in.
[[nodiscard]] social::RegionId regionAt(const math::Vec3& position) noexcept;

// Registers the groups, the people (and the player), the regard between groups
// and the law. True when every piece was accepted.
bool registerSocialContent(identity::Registry& registry, social::SocialWorld& world, identity::CharacterId player);

} // namespace agi::sandbox
