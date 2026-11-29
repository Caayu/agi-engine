#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// AGI Identity (v0.6.5): who somebody is, for as long as the game exists.
//
// A character is named by a CharacterId chosen by the game (or read from a
// save) and never reused for somebody else. It is not a runtime handle: the
// combatant that plays a character (rpg::CombatantHandle), the bodies that
// represent it (BodyHandle) and the number it acts under (rpg::ActorId) are of
// the moment and are made again on a reload; the character goes on. The
// progression of a character (progression::CharacterId is this type), what it
// carries (an inventory::HolderId that is a character is its CharacterId) and
// what it knows of others (agi::social) are all named by it.
//
// The registry holds what identity is and nothing else: a kind, a display
// name, the groups a character belongs to, whether it is still in the world,
// and the actor number of the combatant that plays it now. Life state here is
// about the identity, not about health: a Deceased character no longer sees,
// speaks or learns, but what is known of it and by it stays; a Removed one is
// a tombstone (the id still resolves, so events that name it keep their
// meaning, and it is never issued again).
//
// Depends on core only. Main thread only.
namespace agi::identity {

using CharacterId = u64;
inline constexpr CharacterId kNoCharacter = 0;

// A group a character belongs to: a community, an authority, a faction, a
// family. Chosen by the game; stable across saves. 0: none.
using GroupId = u32;
inline constexpr GroupId kNoGroup = 0;

enum class Kind : u8 { Person, Creature };
enum class LifeState : u8 { Active, Deceased, Removed };
enum class GroupKind : u8 { Community, Authority, Faction, Family };

[[nodiscard]] std::string_view lifeStateName(LifeState state) noexcept;

inline constexpr usize kMaxGroupsPerCharacter = 4;

struct CharacterDesc {
    CharacterId id{kNoCharacter};
    Kind        kind{Kind::Person};
    std::string name; // as shown; content, not identity
    std::array<GroupId, kMaxGroupsPerCharacter> groups{};
};

struct Character {
    CharacterId id{kNoCharacter};
    Kind        kind{Kind::Person};
    LifeState   state{LifeState::Active};
    std::string name;
    std::array<GroupId, kMaxGroupsPerCharacter> groups{}; // kNoGroup-terminated
    u32         actor{0}; // the rpg::ActorId of the combatant that plays it now (0: none)

    [[nodiscard]] bool inGroup(GroupId group) const noexcept;
    [[nodiscard]] bool active() const noexcept { return state == LifeState::Active; }
};

struct GroupDesc {
    GroupId     id{kNoGroup};
    GroupKind   kind{GroupKind::Community};
    std::string name;
};

class Registry final : public NonCopyable {
public:
    // False, and nothing changes, for id 0, an id registered before (also a
    // removed one: ids are never reused), an empty name, or a group that was
    // not defined.
    bool add(const CharacterDesc& desc);
    // False for group 0, a repeated id or an empty name.
    bool defineGroup(const GroupDesc& desc);

    // Null for an id never registered. A removed character still resolves.
    [[nodiscard]] const Character* find(CharacterId id) const noexcept;
    [[nodiscard]] const GroupDesc* group(GroupId id) const noexcept;
    [[nodiscard]] bool exists(CharacterId id) const noexcept { return find(id) != nullptr; }
    [[nodiscard]] bool isActive(CharacterId id) const noexcept;
    [[nodiscard]] std::string_view nameOf(CharacterId id) const noexcept;
    [[nodiscard]] std::span<const Character> characters() const noexcept { return m_characters; }
    [[nodiscard]] std::span<const GroupDesc> groups() const noexcept { return m_groups; }

    // Life state. Removed is final: false for any change away from it.
    bool setState(CharacterId id, LifeState state) noexcept;
    // Joins or leaves a group (at most kMaxGroupsPerCharacter). False for an
    // unknown character or group, a removed character, or no room.
    bool join(CharacterId id, GroupId group) noexcept;
    bool leave(CharacterId id, GroupId group) noexcept;

    // The actor number of the combatant that plays the character now. Actor
    // numbers are never reused (RpgWorld issues them counting up), so the
    // link answers for whoever acted under it. 0 unlinks.
    bool setActor(CharacterId id, u32 actor) noexcept;
    // kNoCharacter for actor 0 or a number no character plays.
    [[nodiscard]] CharacterId byActor(u32 actor) const noexcept;

    static constexpr usize kMaxCharacters = 4096;

private:
    [[nodiscard]] Character* findMut(CharacterId id) noexcept;

    std::vector<Character> m_characters; // sorted by id
    std::vector<GroupDesc> m_groups;     // sorted by id
};

} // namespace agi::identity
