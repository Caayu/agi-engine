// First Playable (v0.7.1): authored conversations without a window or a game.
// The format and its refusals, conditions against a fake world, a session from
// start to end, and the real book of the village checked for what the
// executable needs of it: every speaker a person of the society, every node
// reachable, every word drawable by the UI's Latin-1 font, every choice short
// enough for one line of the panel.
#include "../sandbox/src/dialogue/Dialogue.hpp"
#include "../sandbox/src/social/SocialContent.hpp"

#include <filesystem>
#include <format>
#include <iostream>
#include <set>
#include <string>

namespace {

using namespace agi;
using namespace agi::sandbox;

int  g_failures = 0;
bool g_report   = false;
void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)
void report(const std::string& text) {
    if (g_report) std::cout << text << "\n";
}

// A world answered by hand.
struct FakeFacts final : DialogueFacts {
    DialogueMemory*            memory{nullptr};
    std::set<std::string>      known;   // kinds the speaker knows the player did
    bool                       wounded{false}, guilty{false}, giveBack{false}, cure{false};
    f32                        regard{0.0f};
    std::set<std::string>      bag;
    bool flag(std::string_view n) const override { return memory != nullptr && memory->has(n); }
    bool knowsPlayerDid(identity::CharacterId, std::string_view k) const override { return known.count(std::string(k)) > 0; }
    bool hurt(identity::CharacterId) const override { return wounded; }
    bool playerHasCrimes() const override { return guilty; }
    f32 opinion(identity::CharacterId) const override { return regard; }
    bool playerCarries(std::string_view k) const override { return bag.count(std::string(k)) > 0; }
    bool canReturn(identity::CharacterId) const override { return giveBack; }
    bool canHeal(identity::CharacterId) const override { return cure; }
};

constexpr std::string_view kSmall = R"(# a tiny book
pessoa ana
id 7
nome Ana
oficio padeira
no inicio
fala [sabe:roubo] Ladrão!
fala [visitou:ana] De volta?
fala Bom dia.
+ Pão quente.
opcao [tem:bread] Que pão bom. -> pao {marca:pao}
opcao [pode_curar] Tome. {acao:entregar} -> inicio
opcao Tchau. -> fim
no pao
fala [flag:pao] Obrigada!
fala Hm.
opcao Voltar. -> inicio
)";

void testFormat() {
    report("== format ==");
    DialogueBook book;
    std::string err;
    AGI_EXPECT(book.parse(kSmall, "small", &err));
    report("   " + (err.empty() ? std::string("ok") : err));
    const DialogueSpeaker* ana = book.find(7);
    AGI_EXPECT(ana != nullptr && ana == book.find("ana") && ana->name == "Ana" && ana->occupation == "padeira");
    AGI_EXPECT(ana != nullptr && ana->nodes.size() == 2 && ana->node("inicio")->lines.size() == 3);
    AGI_EXPECT(ana != nullptr && ana->node("inicio")->lines[2].text == "Bom dia.\nPão quente.");
    AGI_EXPECT(ana != nullptr && ana->node("inicio")->options[0].effects.size() == 1 && ana->node("inicio")->options[0].target == "pao");
    AGI_EXPECT(ana != nullptr && ana->node("inicio")->options[1].hand && ana->node("inicio")->options[1].text == "Tome.");

    // Refusals say where and why, and leave nothing half-read.
    const struct { std::string_view text, why; } bad[] = {
        {"pessoa a\nid 1\nnome A\nno inicio\nfala oi\nopcao x -> nada\n", "destino 'nada'"},
        {"pessoa a\nid 1\nnome A\nno outro\nfala oi\nopcao x -> fim\n", "sem nó 'inicio'"},
        {"pessoa a\nid 1\nnome A\nno inicio\nfala [voa] oi\nopcao x -> fim\n", "condição desconhecida"},
        {"pessoa a\nid 1\nnome A\nno inicio\nfala [sabe:voar] oi\nopcao x -> fim\n", "tipo de acontecimento"},
        {"pessoa a\nid 1\nnome A\nno inicio\nfala [ferido] oi\nopcao x -> fim\n", "última fala"},
        {"pessoa a\nid 1\nnome A\nno inicio\nfala oi\nopcao [ferido] x -> fim\n", "nenhuma opção vale sempre"},
        {"pessoa a\nid 1\nnome A\nno inicio\nfala oi\nopcao x fim\n", "sem '->'"},
        {"fala oi\n", "antes de 'pessoa'"},
        {"pessoa a\nnome A\nno inicio\nfala oi\nopcao x -> fim\n", "sem id"},
    };
    for (const auto& b : bad) {
        DialogueBook broken;
        std::string why;
        AGI_EXPECT(!broken.parse(b.text, "b", &why) && broken.speakers().empty());
        AGI_EXPECT(why.find(b.why) != std::string::npos);
        report("   refused: " + why);
    }
}

void testSession() {
    report("== session ==");
    DialogueBook book;
    std::string err;
    AGI_EXPECT(book.parse(kSmall, "small", &err));
    DialogueMemory memory;
    FakeFacts facts;
    facts.memory = &memory;
    DialogueSession s;
    AGI_EXPECT(!s.open(book, 99, facts, memory) && !s.isOpen()); // nobody by that id

    // First time: the plain greeting, one way out.
    AGI_EXPECT(s.open(book, 7, facts, memory));
    AGI_EXPECT(s.line() == "Bom dia.\nPão quente." && s.choiceCount() == 1 && s.choice(0).text == "Tchau.");
    AGI_EXPECT(!s.choose(3, facts) && s.isOpen());
    AGI_EXPECT(s.choose(0, facts) && !s.isOpen() && memory.has("visitou:ana") && s.finished() == 1);

    // Second time, carrying bread and able to heal: the line and the choices follow.
    facts.bag.insert("bread");
    facts.cure = true;
    AGI_EXPECT(s.open(book, 7, facts, memory) && s.line() == "De volta?" && s.choiceCount() == 3);
    AGI_EXPECT(s.choose(0, facts) && memory.has("pao") && s.node()->name == "pao" && s.line() == "Obrigada!");
    AGI_EXPECT(s.choose(0, facts) && s.node()->name == "inicio");
    // What the speaker knows comes before anything else.
    facts.known.insert("roubo");
    AGI_EXPECT(s.open(book, 7, facts, memory) && s.line() == "Ladrão!");
    s.close();
    AGI_EXPECT(!s.isOpen() && s.finished() == 3);
    // Negation, opinion, crimes, wounds, giving back.
    DialogueCondition c;
    c.atoms.push_back({DialogueAtom::Kind::OpinionBelow, false, {}, -0.2f});
    c.atoms.push_back({DialogueAtom::Kind::Hurt, true, {}, 0.0f});
    facts.regard = -0.5f;
    AGI_EXPECT(holds(c, 7, facts));
    facts.wounded = true;
    AGI_EXPECT(!holds(c, 7, facts));
    DialogueCondition law;
    law.atoms.push_back({DialogueAtom::Kind::Crimes, false, {}, 0.0f});
    law.atoms.push_back({DialogueAtom::Kind::CanReturn, false, {}, 0.0f});
    AGI_EXPECT(!holds(law, 7, facts));
    facts.guilty = facts.giveBack = true;
    AGI_EXPECT(holds(law, 7, facts));
}

[[nodiscard]] std::filesystem::path findBook() {
    std::filesystem::path p = std::filesystem::current_path();
    for (int i = 0; i < 4; ++i, p = p.parent_path()) {
        const auto f = p / "assets" / "village" / "dialogue" / "vilarejo.dlg";
        if (std::filesystem::exists(f)) return f;
    }
    return "assets/village/dialogue/vilarejo.dlg";
}

// Code points of UTF-8 text; false at the first one the UI's font cannot draw (above Latin-1).
[[nodiscard]] bool latin1(std::string_view s, std::string& bad) {
    for (usize i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        u32 cp = c;
        usize n = 1;
        if (c >= 0xF0) { n = 4; } else if (c >= 0xE0) { n = 3; } else if (c >= 0xC0) { n = 2; cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu); }
        if (n > 2 || cp > 0xFF) { bad = std::string(s.substr(i, n)); return false; }
        i += n;
    }
    return true;
}

void testVillageBook() {
    report("== the village's book ==");
    DialogueBook book;
    std::string err;
    AGI_EXPECT(book.load(findBook(), &err));
    if (!err.empty()) std::cerr << err << "\n";
    AGI_EXPECT(book.speakers().size() == 5);
    usize nodes = 0, choices = 0, words = 0;
    for (const DialogueSpeaker& s : book.speakers()) {
        // The same identity as the society's person of that name, for ever.
        const PersonInfo* p = findPerson(s.id);
        AGI_EXPECT(p != nullptr && p->sceneName == "social_person_" + s.key && p->name == s.name);
        // Every node can be reached from the start (conditions aside).
        std::set<std::string> seen{"inicio"};
        std::vector<std::string> open{"inicio"};
        while (!open.empty()) {
            const DialogueNode* n = s.node(open.back());
            open.pop_back();
            for (const DialogueOption& o : n->options) {
                if (o.target != "fim" && seen.insert(o.target).second) open.push_back(o.target);
            }
        }
        AGI_EXPECT(seen.size() == s.nodes.size());
        for (const DialogueNode& n : s.nodes) {
            ++nodes;
            AGI_EXPECT(n.options.size() <= DialogueSession::kMaxChoices);
            for (const DialogueLine& l : n.lines) {
                std::string bad;
                AGI_EXPECT(latin1(l.text, bad));
                AGI_EXPECT(l.text.size() < 900); // a panel, not a page
                if (!bad.empty()) std::cerr << s.key << "/" << n.name << ": '" << bad << "'\n";
                words += l.text.size();
            }
            for (const DialogueOption& o : n.options) {
                ++choices;
                std::string bad;
                AGI_EXPECT(latin1(o.text, bad));
                AGI_EXPECT(o.text.size() <= 70); // one line of the panel
                if (o.text.size() > 70) std::cerr << s.key << "/" << n.name << ": long choice '" << o.text << "'\n";
            }
        }
        // Somebody one can always leave, and the start says something without conditions.
        AGI_EXPECT(!s.node("inicio")->lines.back().text.empty());
    }
    // A hook for an adventure exists and is reachable: the shrine, from the guard and the scholar.
    const DialogueSpeaker* torvald = book.find(person::Torvald);
    const DialogueSpeaker* halvard = book.find(person::Halvard);
    AGI_EXPECT(torvald != nullptr && torvald->node("promessa") != nullptr && halvard != nullptr && halvard->node("gancho") != nullptr);
    report(std::format("   {} speakers, {} nodes, {} choices, {} bytes of lines", book.speakers().size(), nodes, choices, words));
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) g_report |= std::string_view(argv[i]) == "--report";
    testFormat();
    testSession();
    testVillageBook();
    if (g_failures == 0) std::cout << "agi_dialogue_tests: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
