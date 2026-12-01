#pragma once

#include "agi/core/Types.hpp"
#include "agi/identity/Identity.hpp"

#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace agi::sandbox {

// Authored conversations (First Playable, v0.7.1). What a person says is data
// (assets/village/dialogue/*.dlg, Portuguese, versioned with the game); which
// line and which choices show depends on what is true now: what that person
// knows and thinks, the law, a wound, what the player carries, what was said
// before. Nothing here decides a rule of another system or changes one: a
// conversation reads the world and remembers itself. No generator, no
// quest system: a node is a line and its choices, a choice leads to a node.
//
// The format, one directive per line ('#' starts a comment):
//
//   pessoa <key>                 starts a speaker; <key> is social_person_<key> in the .scene
//   id <n>                       its CharacterId (the society's, for ever)
//   nome <text>                  shown name
//   oficio <text>                occupation, under the name
//   no <name>                    starts a node; every speaker has "inicio"
//   fala [cond] <text>           the first fala whose condition holds is the line
//   + <text>                     continues the previous fala (a new paragraph)
//   opcao [cond] <text> -> <node|fim> {efeito ...}
//
// A condition is a list of atoms, all of which must hold; '!' negates one:
//   flag:<f>  visitou:<key>  sabe:<roubo|agressao|morte|dano|devolucao|ajuda>
//   ferido  crimes  opiniao<x  opiniao>x  tem:<item key>
//   pode_devolver  pode_curar   (what E on that person would do: give back, heal)
// Effects: marca:<f>  desmarca:<f>, and acao:entregar: the host hands over what
// the society says is due (VillageSociety::interact: give back, else heal)
// before the next node is entered, so its line already knows. Ending the first
// conversation with someone marks visitou:<key>.

// What a condition asks of the world, answered by whoever hosts the
// conversation (VillageDialogue in the game, a fake in tests). Read only.
class DialogueFacts {
public:
    virtual ~DialogueFacts() = default;
    [[nodiscard]] virtual bool flag(std::string_view name) const = 0;
    // The speaker knows (sees as true or likely) that the player did a thing of this kind.
    [[nodiscard]] virtual bool knowsPlayerDid(identity::CharacterId who, std::string_view kind) const = 0;
    [[nodiscard]] virtual bool hurt(identity::CharacterId who) const = 0;
    [[nodiscard]] virtual bool playerHasCrimes() const = 0;
    [[nodiscard]] virtual f32 opinion(identity::CharacterId who) const = 0; // -1 .. 1, of the player
    [[nodiscard]] virtual bool playerCarries(std::string_view itemKey) const = 0;
    [[nodiscard]] virtual bool canReturn(identity::CharacterId who) const = 0; // the player holds something of theirs
    [[nodiscard]] virtual bool canHeal(identity::CharacterId who) const = 0;   // hurt, and the player carries a cure
};

// Where flags live: remembered for the session (saved with nothing yet).
class DialogueMemory {
public:
    [[nodiscard]] bool has(std::string_view name) const noexcept;
    void set(std::string_view name);
    void clear(std::string_view name) noexcept;
    void reset() noexcept { m_flags.clear(); }
    [[nodiscard]] std::span<const std::string> flags() const noexcept { return m_flags; }

private:
    std::vector<std::string> m_flags;
};

struct DialogueAtom {
    enum class Kind : u8 { Flag, Visited, Knows, Hurt, Crimes, OpinionBelow, OpinionAbove, Carries, CanReturn, CanHeal };
    Kind        kind{Kind::Flag};
    bool        negated{false};
    std::string text;   // flag, person key, event kind, item key
    f32         value{0.0f};
};

struct DialogueCondition {
    std::vector<DialogueAtom> atoms; // all must hold; none: always
};

struct DialogueEffect {
    bool        set{true};
    std::string flag;
};

struct DialogueLine {
    DialogueCondition condition;
    std::string       text; // paragraphs separated by '\n'
};

struct DialogueOption {
    DialogueCondition           condition;
    std::string                 text;
    std::string                 target; // a node of the same speaker, or "fim"
    std::vector<DialogueEffect> effects;
    bool                        hand{false}; // acao:entregar
};

struct DialogueNode {
    std::string                 name;
    std::vector<DialogueLine>   lines;
    std::vector<DialogueOption> options;
};

struct DialogueSpeaker {
    std::string               key;
    identity::CharacterId     id{identity::kNoCharacter};
    std::string               name;
    std::string               occupation;
    std::vector<DialogueNode> nodes;
    [[nodiscard]] const DialogueNode* node(std::string_view name) const noexcept;
};

class DialogueBook {
public:
    // Parses and validates (every speaker has an id, a name and "inicio",
    // every target exists, every node has a line that always holds and a way
    // out). False with the first error, "file:line: why", and an empty book.
    bool parse(std::string_view text, std::string_view sourceName, std::string* error);
    bool load(const std::filesystem::path& file, std::string* error);

    [[nodiscard]] const DialogueSpeaker* find(identity::CharacterId id) const noexcept;
    [[nodiscard]] const DialogueSpeaker* find(std::string_view key) const noexcept;
    [[nodiscard]] std::span<const DialogueSpeaker> speakers() const noexcept { return m_speakers; }

private:
    std::vector<DialogueSpeaker> m_speakers;
};

[[nodiscard]] bool holds(const DialogueCondition& condition, identity::CharacterId who, const DialogueFacts& facts);

// One conversation at a time: who, which node, the line shown and the choices
// that hold now (evaluated when the node is entered, so a choice that changes
// a flag does not reshuffle the list under the cursor).
class DialogueSession {
public:
    static constexpr usize kMaxChoices = 8;

    // Opens at "inicio". False (and stays closed) for a person without a book entry.
    bool open(const DialogueBook& book, identity::CharacterId who, const DialogueFacts& facts, DialogueMemory& memory);
    // Takes the choice shown at this index: applies its effects, then enters
    // its node or ends the conversation. False when the index is not shown.
    bool choose(usize index, const DialogueFacts& facts);
    // Leaving on one's own (Esc). The same as a choice that leads to "fim".
    void close();

    [[nodiscard]] bool isOpen() const noexcept { return m_speaker != nullptr; }
    [[nodiscard]] const DialogueSpeaker* speaker() const noexcept { return m_speaker; }
    [[nodiscard]] const DialogueNode* node() const noexcept { return m_node; }
    [[nodiscard]] std::string_view line() const noexcept { return m_line; }
    [[nodiscard]] usize choiceCount() const noexcept { return m_count; }
    [[nodiscard]] const DialogueOption& choice(usize index) const noexcept { return *m_choices[index]; }
    // Conversations finished in this session (tests, the HUD's memory of who was met).
    [[nodiscard]] u32 finished() const noexcept { return m_finished; }

private:
    void enter(const DialogueNode& node, const DialogueFacts& facts);
    void end();

    const DialogueSpeaker* m_speaker{nullptr};
    const DialogueNode*    m_node{nullptr};
    DialogueMemory*        m_memory{nullptr};
    std::string_view       m_line;
    std::array<const DialogueOption*, kMaxChoices> m_choices{};
    usize m_count{0};
    u32   m_finished{0};
};

} // namespace agi::sandbox
