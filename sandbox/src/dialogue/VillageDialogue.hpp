#pragma once

#include "Dialogue.hpp"
#include "../social/VillageSociety.hpp"

#include <filesystem>
#include <string>

namespace agi::sandbox {

// The village's conversations (First Playable): the book of assets/village/
// dialogue/vilarejo.dlg, one session at a time and what was said, answered
// from the society (what each person knows and thinks, the law, a wound) and
// from what the player carries. Read only towards both: talking changes no
// knowledge, opinion or item; giving back and healing stay VillageSociety's
// (E on a person who has something to receive does that, not this).
class VillageDialogue final : public DialogueFacts {
public:
    static constexpr std::string_view kBookFile = "dialogue/vilarejo.dlg";

    VillageDialogue(const VillageSociety& society, const inventory::InventoryWorld& inventory, inventory::HolderId player) noexcept
        : m_society(&society), m_inventory(&inventory), m_player(player) {}

    // The book under the village's assets directory. False keeps the old book (none at first).
    bool load(const std::filesystem::path& villageAssetsDir, std::string* error);
    [[nodiscard]] bool loaded() const noexcept { return !m_book.speakers().empty(); }

    // Whether E on this person opens a conversation: in the book and able to
    // answer (not fallen). Giving back and healing are choices inside it.
    [[nodiscard]] bool available(identity::CharacterId who) const noexcept;
    bool open(identity::CharacterId who);
    bool choose(usize index);
    void close() { m_session.close(); }

    [[nodiscard]] const DialogueSession& session() const noexcept { return m_session; }
    [[nodiscard]] const DialogueBook& book() const noexcept { return m_book; }
    [[nodiscard]] DialogueMemory& memory() noexcept { return m_memory; }
    [[nodiscard]] const DialogueMemory& memory() const noexcept { return m_memory; }

    // DialogueFacts
    [[nodiscard]] bool flag(std::string_view name) const override { return m_memory.has(name); }
    [[nodiscard]] bool knowsPlayerDid(identity::CharacterId who, std::string_view kind) const override;
    [[nodiscard]] bool hurt(identity::CharacterId who) const override;
    [[nodiscard]] bool playerHasCrimes() const override;
    [[nodiscard]] f32 opinion(identity::CharacterId who) const override;
    [[nodiscard]] bool playerCarries(std::string_view itemKey) const override;
    [[nodiscard]] bool canReturn(identity::CharacterId who) const override { return m_society->offerFor(who) == SocialAction::Returned; }
    [[nodiscard]] bool canHeal(identity::CharacterId who) const override { return m_society->offerFor(who) == SocialAction::Helped; }

private:
    const VillageSociety*            m_society;
    const inventory::InventoryWorld* m_inventory;
    inventory::HolderId              m_player;
    DialogueBook                     m_book;
    DialogueMemory                   m_memory;
    DialogueSession                  m_session;
};

} // namespace agi::sandbox
