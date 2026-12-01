#include "Dialogue.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <sstream>

namespace agi::sandbox {
namespace {

constexpr std::string_view kEnd     = "fim";
constexpr std::string_view kStart   = "inicio";
constexpr std::string_view kVisited = "visitou:";

[[nodiscard]] std::string_view trim(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

[[nodiscard]] bool startsWith(std::string_view s, std::string_view p) noexcept { return s.substr(0, p.size()) == p; }

constexpr std::string_view kKinds[] = {"roubo", "agressao", "morte", "dano", "devolucao", "ajuda"};

// "[a !b c<1]" at the front of `rest`: parsed into `out`, `rest` left after it.
bool parseCondition(std::string_view& rest, DialogueCondition& out, std::string& why) {
    rest = trim(rest);
    if (rest.empty() || rest.front() != '[') {
        return true;
    }
    const usize close = rest.find(']');
    if (close == std::string_view::npos) {
        why = "condição sem ']'";
        return false;
    }
    std::string_view body = rest.substr(1, close - 1);
    rest                  = trim(rest.substr(close + 1));
    while (!(body = trim(body)).empty()) {
        const usize sp       = body.find_first_of(" \t");
        std::string_view tok = body.substr(0, sp);
        body                 = sp == std::string_view::npos ? std::string_view{} : body.substr(sp);
        DialogueAtom atom{};
        if (!tok.empty() && tok.front() == '!') {
            atom.negated = true;
            tok.remove_prefix(1);
        }
        auto number = [&](std::string_view s) {
            f32 v{};
            const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
            if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) {
                why = std::format("número inválido em '{}'", tok);
                return false;
            }
            atom.value = v;
            return true;
        };
        if (startsWith(tok, "flag:")) {
            atom.kind = DialogueAtom::Kind::Flag;
            atom.text = std::string(tok.substr(5));
        } else if (startsWith(tok, kVisited)) {
            atom.kind = DialogueAtom::Kind::Visited;
            atom.text = std::string(tok.substr(kVisited.size()));
        } else if (startsWith(tok, "sabe:")) {
            atom.kind = DialogueAtom::Kind::Knows;
            atom.text = std::string(tok.substr(5));
            if (std::find(std::begin(kKinds), std::end(kKinds), atom.text) == std::end(kKinds)) {
                why = std::format("tipo de acontecimento desconhecido '{}'", atom.text);
                return false;
            }
        } else if (tok == "ferido") {
            atom.kind = DialogueAtom::Kind::Hurt;
        } else if (tok == "crimes") {
            atom.kind = DialogueAtom::Kind::Crimes;
        } else if (tok == "pode_devolver") {
            atom.kind = DialogueAtom::Kind::CanReturn;
        } else if (tok == "pode_curar") {
            atom.kind = DialogueAtom::Kind::CanHeal;
        } else if (startsWith(tok, "opiniao<")) {
            atom.kind = DialogueAtom::Kind::OpinionBelow;
            if (!number(tok.substr(8))) return false;
        } else if (startsWith(tok, "opiniao>")) {
            atom.kind = DialogueAtom::Kind::OpinionAbove;
            if (!number(tok.substr(8))) return false;
        } else if (startsWith(tok, "tem:")) {
            atom.kind = DialogueAtom::Kind::Carries;
            atom.text = std::string(tok.substr(4));
        } else {
            why = std::format("condição desconhecida '{}'", tok);
            return false;
        }
        if (atom.text.empty() && (atom.kind == DialogueAtom::Kind::Flag || atom.kind == DialogueAtom::Kind::Visited ||
                                  atom.kind == DialogueAtom::Kind::Carries)) {
            why = std::format("condição sem nome '{}'", tok);
            return false;
        }
        out.atoms.push_back(std::move(atom));
    }
    return true;
}

[[nodiscard]] bool alwaysHolds(const DialogueCondition& c) noexcept { return c.atoms.empty(); }

} // namespace

// ---------------------------------------------------------------- memory

bool DialogueMemory::has(std::string_view name) const noexcept {
    return std::find(m_flags.begin(), m_flags.end(), name) != m_flags.end();
}

void DialogueMemory::set(std::string_view name) {
    if (!has(name)) {
        m_flags.emplace_back(name);
    }
}

void DialogueMemory::clear(std::string_view name) noexcept {
    const auto it = std::find(m_flags.begin(), m_flags.end(), name);
    if (it != m_flags.end()) {
        m_flags.erase(it);
    }
}

// ---------------------------------------------------------------- book

const DialogueNode* DialogueSpeaker::node(std::string_view n) const noexcept {
    for (const DialogueNode& d : nodes) {
        if (d.name == n) return &d;
    }
    return nullptr;
}

const DialogueSpeaker* DialogueBook::find(identity::CharacterId id) const noexcept {
    for (const DialogueSpeaker& s : m_speakers) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const DialogueSpeaker* DialogueBook::find(std::string_view key) const noexcept {
    for (const DialogueSpeaker& s : m_speakers) {
        if (s.key == key) return &s;
    }
    return nullptr;
}

bool DialogueBook::load(const std::filesystem::path& file, std::string* error) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        if (error) *error = std::format("{}: não abre", file.string());
        m_speakers.clear();
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return parse(ss.str(), file.filename().string(), error);
}

bool DialogueBook::parse(std::string_view text, std::string_view sourceName, std::string* error) {
    m_speakers.clear();
    std::vector<DialogueSpeaker> speakers;
    DialogueSpeaker* sp = nullptr;
    DialogueNode*    nd = nullptr;
    DialogueLine*    ln = nullptr;
    usize lineNo        = 0;
    auto fail = [&](std::string_view why) {
        if (error) *error = std::format("{}:{}: {}", sourceName, lineNo, why);
        return false;
    };
    if (startsWith(text, "\xEF\xBB\xBF")) text.remove_prefix(3); // UTF-8 BOM
    while (!text.empty()) {
        const usize eol      = text.find('\n');
        std::string_view raw = text.substr(0, eol);
        text                 = eol == std::string_view::npos ? std::string_view{} : text.substr(eol + 1);
        ++lineNo;
        std::string_view line = trim(raw);
        if (line.empty() || line.front() == '#') continue;
        const usize sp0          = line.find_first_of(" \t");
        const std::string_view k = line.substr(0, sp0);
        std::string_view rest    = sp0 == std::string_view::npos ? std::string_view{} : trim(line.substr(sp0));
        if (k == "pessoa") {
            if (rest.empty()) return fail("pessoa sem chave");
            speakers.emplace_back();
            sp      = &speakers.back();
            sp->key = std::string(rest);
            nd = nullptr; ln = nullptr;
            continue;
        }
        if (sp == nullptr) return fail(std::format("'{}' antes de 'pessoa'", k));
        if (k == "id") {
            u32 v{};
            const auto r = std::from_chars(rest.data(), rest.data() + rest.size(), v);
            if (r.ec != std::errc{} || v == 0) return fail("id inválido");
            sp->id = v;
        } else if (k == "nome") {
            sp->name = std::string(rest);
        } else if (k == "oficio") {
            sp->occupation = std::string(rest);
        } else if (k == "no") {
            if (rest.empty()) return fail("nó sem nome");
            if (sp->node(rest) != nullptr) return fail(std::format("nó '{}' repetido", rest));
            sp->nodes.emplace_back();
            nd       = &sp->nodes.back();
            nd->name = std::string(rest);
            ln       = nullptr;
        } else if (k == "fala") {
            if (nd == nullptr) return fail("fala fora de um nó");
            DialogueLine l{};
            std::string why;
            if (!parseCondition(rest, l.condition, why)) return fail(why);
            if (rest.empty()) return fail("fala vazia");
            l.text = std::string(rest);
            nd->lines.push_back(std::move(l));
            ln = &nd->lines.back();
        } else if (k == "+") {
            if (ln == nullptr) return fail("'+' sem fala antes");
            ln->text += '\n';
            ln->text += rest;
        } else if (k == "opcao") {
            if (nd == nullptr) return fail("opção fora de um nó");
            DialogueOption o{};
            std::string why;
            if (!parseCondition(rest, o.condition, why)) return fail(why);
            // {effects} may stand before or after "-> target".
            std::string_view effects;
            std::string      joined;
            if (const usize b = rest.find('{'); b != std::string_view::npos) {
                const usize e = rest.find('}', b);
                if (e == std::string_view::npos) return fail("efeito sem '}'");
                effects = rest.substr(b + 1, e - b - 1);
                joined  = std::string(trim(rest.substr(0, b))) + " " + std::string(trim(rest.substr(e + 1)));
                rest    = trim(joined);
            }
            const usize arrow = rest.rfind("->");
            if (arrow == std::string_view::npos) return fail("opção sem '->'");
            o.text   = std::string(trim(rest.substr(0, arrow)));
            o.target = std::string(trim(rest.substr(arrow + 2)));
            if (o.text.empty() || o.target.empty()) return fail("opção sem texto ou destino");
            while (!(effects = trim(effects)).empty()) {
                const usize s0       = effects.find_first_of(" \t");
                std::string_view tok = effects.substr(0, s0);
                effects              = s0 == std::string_view::npos ? std::string_view{} : effects.substr(s0);
                DialogueEffect ef{};
                if (tok == "acao:entregar") {
                    o.hand = true;
                    continue;
                }
                if (startsWith(tok, "marca:")) {
                    ef.flag = std::string(tok.substr(6));
                } else if (startsWith(tok, "desmarca:")) {
                    ef.set  = false;
                    ef.flag = std::string(tok.substr(9));
                } else {
                    return fail(std::format("efeito desconhecido '{}'", tok));
                }
                if (ef.flag.empty()) return fail("efeito sem nome");
                o.effects.push_back(std::move(ef));
            }
            nd->options.push_back(std::move(o));
            if (nd->options.size() > DialogueSession::kMaxChoices) return fail("mais de 8 opções num nó");
        } else {
            return fail(std::format("diretiva desconhecida '{}'", k));
        }
    }
    // Whole-book checks.
    lineNo = 0;
    for (const DialogueSpeaker& s : speakers) {
        if (s.id == identity::kNoCharacter || s.name.empty()) return fail(std::format("pessoa '{}' sem id ou nome", s.key));
        if (s.node(kStart) == nullptr) return fail(std::format("pessoa '{}' sem nó 'inicio'", s.key));
        for (const DialogueSpeaker& t : speakers) {
            if (&t != &s && (t.key == s.key || t.id == s.id)) return fail(std::format("pessoa '{}' repetida", s.key));
        }
        for (const DialogueNode& n : s.nodes) {
            if (n.lines.empty() || !alwaysHolds(n.lines.back().condition))
                return fail(std::format("{}/{}: a última fala precisa valer sempre", s.key, n.name));
            bool exit = false;
            for (const DialogueOption& o : n.options) {
                if (o.target != kEnd && s.node(o.target) == nullptr)
                    return fail(std::format("{}/{}: destino '{}' não existe", s.key, n.name, o.target));
                exit |= alwaysHolds(o.condition);
            }
            if (!exit) return fail(std::format("{}/{}: nenhuma opção vale sempre", s.key, n.name));
        }
    }
    m_speakers = std::move(speakers);
    return true;
}

// ---------------------------------------------------------------- conditions

bool holds(const DialogueCondition& condition, identity::CharacterId who, const DialogueFacts& facts) {
    for (const DialogueAtom& a : condition.atoms) {
        bool v = false;
        switch (a.kind) {
            case DialogueAtom::Kind::Flag:         v = facts.flag(a.text); break;
            case DialogueAtom::Kind::Visited:      v = facts.flag(std::string(kVisited) + a.text); break;
            case DialogueAtom::Kind::Knows:        v = facts.knowsPlayerDid(who, a.text); break;
            case DialogueAtom::Kind::Hurt:         v = facts.hurt(who); break;
            case DialogueAtom::Kind::Crimes:       v = facts.playerHasCrimes(); break;
            case DialogueAtom::Kind::OpinionBelow: v = facts.opinion(who) < a.value; break;
            case DialogueAtom::Kind::OpinionAbove: v = facts.opinion(who) > a.value; break;
            case DialogueAtom::Kind::Carries:      v = facts.playerCarries(a.text); break;
            case DialogueAtom::Kind::CanReturn:    v = facts.canReturn(who); break;
            case DialogueAtom::Kind::CanHeal:      v = facts.canHeal(who); break;
        }
        if (v == a.negated) return false;
    }
    return true;
}

// ---------------------------------------------------------------- session

bool DialogueSession::open(const DialogueBook& book, identity::CharacterId who, const DialogueFacts& facts, DialogueMemory& memory) {
    close();
    const DialogueSpeaker* s = book.find(who);
    if (s == nullptr) return false;
    m_speaker = s;
    m_memory  = &memory;
    enter(*s->node(kStart), facts);
    return true;
}

void DialogueSession::enter(const DialogueNode& node, const DialogueFacts& facts) {
    m_node  = &node;
    m_line  = node.lines.back().text;
    for (const DialogueLine& l : node.lines) {
        if (holds(l.condition, m_speaker->id, facts)) {
            m_line = l.text;
            break;
        }
    }
    m_count = 0;
    for (const DialogueOption& o : node.options) {
        if (m_count < kMaxChoices && holds(o.condition, m_speaker->id, facts)) {
            m_choices[m_count++] = &o;
        }
    }
}

bool DialogueSession::choose(usize index, const DialogueFacts& facts) {
    if (!isOpen() || index >= m_count) return false;
    const DialogueOption& o = *m_choices[index];
    for (const DialogueEffect& e : o.effects) {
        if (e.set) m_memory->set(e.flag);
        else m_memory->clear(e.flag);
    }
    if (o.target == kEnd) {
        end();
    } else {
        enter(*m_speaker->node(o.target), facts);
    }
    return true;
}

void DialogueSession::end() {
    if (m_speaker != nullptr && m_memory != nullptr) {
        m_memory->set(std::string(kVisited) + m_speaker->key);
        ++m_finished;
    }
    m_speaker = nullptr;
    m_node    = nullptr;
    m_line    = {};
    m_count   = 0;
}

void DialogueSession::close() { end(); }

} // namespace agi::sandbox
