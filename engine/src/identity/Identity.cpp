#include "agi/identity/Identity.hpp"

#include <algorithm>

namespace agi::identity {

std::string_view lifeStateName(LifeState state) noexcept {
    switch (state) {
        case LifeState::Active: return "ativo";
        case LifeState::Deceased: return "morto";
        case LifeState::Removed: return "removido";
    }
    return "?";
}

bool Character::inGroup(GroupId group) const noexcept {
    if (group == kNoGroup) {
        return false;
    }
    for (const GroupId g : groups) {
        if (g == group) {
            return true;
        }
    }
    return false;
}

bool Registry::add(const CharacterDesc& desc) {
    if (desc.id == kNoCharacter || desc.name.empty() || m_characters.size() >= kMaxCharacters || find(desc.id) != nullptr) {
        return false;
    }
    Character c{};
    c.id   = desc.id;
    c.kind = desc.kind;
    c.name = desc.name;
    usize n = 0;
    for (const GroupId g : desc.groups) {
        if (g == kNoGroup) {
            continue;
        }
        if (group(g) == nullptr) {
            return false;
        }
        bool repeated = false;
        for (usize i = 0; i < n; ++i) {
            repeated |= c.groups[i] == g;
        }
        if (!repeated) {
            c.groups[n++] = g;
        }
    }
    const auto at = std::lower_bound(m_characters.begin(), m_characters.end(), desc.id,
                                     [](const Character& a, CharacterId id) noexcept { return a.id < id; });
    m_characters.insert(at, std::move(c));
    return true;
}

bool Registry::defineGroup(const GroupDesc& desc) {
    if (desc.id == kNoGroup || desc.name.empty() || group(desc.id) != nullptr) {
        return false;
    }
    const auto at = std::lower_bound(m_groups.begin(), m_groups.end(), desc.id,
                                     [](const GroupDesc& a, GroupId id) noexcept { return a.id < id; });
    m_groups.insert(at, desc);
    return true;
}

const Character* Registry::find(CharacterId id) const noexcept {
    const auto at = std::lower_bound(m_characters.begin(), m_characters.end(), id,
                                     [](const Character& a, CharacterId v) noexcept { return a.id < v; });
    return at != m_characters.end() && at->id == id && id != kNoCharacter ? &*at : nullptr;
}

Character* Registry::findMut(CharacterId id) noexcept { return const_cast<Character*>(static_cast<const Registry*>(this)->find(id)); }

const GroupDesc* Registry::group(GroupId id) const noexcept {
    const auto at = std::lower_bound(m_groups.begin(), m_groups.end(), id,
                                     [](const GroupDesc& a, GroupId v) noexcept { return a.id < v; });
    return at != m_groups.end() && at->id == id && id != kNoGroup ? &*at : nullptr;
}

bool Registry::isActive(CharacterId id) const noexcept {
    const Character* c = find(id);
    return c != nullptr && c->active();
}

std::string_view Registry::nameOf(CharacterId id) const noexcept {
    const Character* c = find(id);
    return c != nullptr ? std::string_view{c->name} : std::string_view{"alguém"};
}

bool Registry::setState(CharacterId id, LifeState state) noexcept {
    Character* c = findMut(id);
    if (c == nullptr || (c->state == LifeState::Removed && state != LifeState::Removed)) {
        return false;
    }
    c->state = state;
    if (state == LifeState::Removed) {
        c->actor = 0; // a tombstone plays nobody
    }
    return true;
}

bool Registry::join(CharacterId id, GroupId g) noexcept {
    Character* c = findMut(id);
    if (c == nullptr || c->state == LifeState::Removed || group(g) == nullptr) {
        return false;
    }
    if (c->inGroup(g)) {
        return true;
    }
    for (GroupId& slot : c->groups) {
        if (slot == kNoGroup) {
            slot = g;
            return true;
        }
    }
    return false;
}

bool Registry::leave(CharacterId id, GroupId g) noexcept {
    Character* c = findMut(id);
    if (c == nullptr || c->state == LifeState::Removed || !c->inGroup(g)) {
        return false;
    }
    usize n = 0;
    for (const GroupId slot : c->groups) {
        if (slot != kNoGroup && slot != g) {
            c->groups[n++] = slot;
        }
    }
    for (; n < c->groups.size(); ++n) {
        c->groups[n] = kNoGroup;
    }
    return true;
}

bool Registry::setActor(CharacterId id, u32 actor) noexcept {
    Character* c = findMut(id);
    if (c == nullptr || (c->state == LifeState::Removed && actor != 0u)) {
        return false;
    }
    if (actor != 0u) {
        for (Character& other : m_characters) {
            if (other.actor == actor && other.id != id) {
                other.actor = 0; // one actor plays one character
            }
        }
    }
    c->actor = actor;
    return true;
}

CharacterId Registry::byActor(u32 actor) const noexcept {
    if (actor == 0u) {
        return kNoCharacter;
    }
    for (const Character& c : m_characters) {
        if (c.actor == actor) {
            return c.id;
        }
    }
    return kNoCharacter;
}

} // namespace agi::identity
