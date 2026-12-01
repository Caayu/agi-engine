// First Playable (v0.7.1): the conversations of the village played through the
// game the executable runs (VillageYardHarness): the real .scene, the real
// society and inventory, E on a person as the game decides it, choices taken
// as the UI takes them (ArcanaGame::chooseDialogue).
//
//   people    the five inhabitants are persons of the society, where the .scene puts them
//   guard     Torvald is hurt; a potion handed over in the conversation is a real help,
//             and what he says next depends on knowing it; the hook to the shrine
//   smith     Eirik's goods taken before his eyes: he knows, he says so, and taking
//             them back through the conversation is a real return
//   quiet     a conversation without a hand-over changes nothing in the social record
//
// `--report` prints the lines.
#include "VillageYardHarness.hpp"

namespace {

using identity::CharacterId;

[[nodiscard]] VillageSociety& society(Yard& y) { return y.game.society(); }
[[nodiscard]] const SocialPerson& personOf(Yard& y, CharacterId id) { return *society(y).person(id); }
[[nodiscard]] Vec3 feetOf(Yard& y, CharacterId id) { return y.body(personOf(y, id).body).position; }
[[nodiscard]] bool has(std::string_view text, std::string_view words) { return text.find(words) != std::string_view::npos; }

void loadBook(Yard& y) {
    std::string err;
    AGI_EXPECT(y.game.dialogue().load(findVillageAssetsDir(), &err));
    if (!err.empty()) std::cerr << err << "\n";
}

// In front of the person, looking at its chest, as a player who walked up to it.
void standBefore(Yard& y, CharacterId id, f32 distance = 1.5f) {
    const Vec3 at = feetOf(y, id);
    const Vec3 f  = personOf(y, id).forward;
    y.stand({at.x + f.x * distance, at.y + 0.05f, at.z + f.z * distance});
    y.lookAt(at + Vec3{0.0f, 0.4f, 0.0f});
    y.tick();
}

// The choice whose text starts so; -1 when it is not shown.
[[nodiscard]] i32 choiceStarting(Yard& y, std::string_view start) {
    const DialogueSession& s = y.game.dialogue().session();
    for (usize i = 0; i < s.choiceCount(); ++i) {
        if (s.choice(i).text.rfind(start, 0) == 0) return static_cast<i32>(i);
    }
    return -1;
}
bool choose(Yard& y, std::string_view start) {
    const i32 i = choiceStarting(y, start);
    AGI_EXPECT(i >= 0);
    const bool ok = i >= 0 && y.game.chooseDialogue(static_cast<usize>(i));
    report(std::format("   > {}\n     {}", start, y.game.dialogue().session().line()));
    return ok;
}

void testPeople() {
    report("== people ==");
    Yard y;
    loadBook(y);
    const CharacterId inhabitants[] = {person::Eirik, person::Ragnhild, person::Torvald, person::Solveig, person::Halvard};
    for (const CharacterId id : inhabitants) {
        const SocialPerson* p = society(y).person(id);
        AGI_EXPECT(p != nullptr && y.game.rpg().isAlive(p->combatant) && y.game.dialogue().available(id));
        AGI_EXPECT(y.game.dialogue().book().find(id) != nullptr);
        if (p != nullptr) report(std::format("   {} at ({:.1f}, {:.1f}, {:.1f})", society(y).registry().nameOf(id), feetOf(y, id).x, feetOf(y, id).y, feetOf(y, id).z));
    }
    // The yard's persons have no book: E keeps doing what it did for them.
    AGI_EXPECT(!y.game.dialogue().available(person::Bjorn) && society(y).person(person::Bjorn) != nullptr);
    // Torvald came back hurt.
    const SocialPerson& t = personOf(y, person::Torvald);
    AGI_EXPECT(y.game.rpg().resource(t.combatant, rpg::Resource::Health) < y.game.rpg().resourceMax(t.combatant, rpg::Resource::Health));
    // Each one is found by the crosshair from in front.
    for (const CharacterId id : inhabitants) {
        standBefore(y, id);
        AGI_EXPECT(y.game.aimedPerson() == id);
    }
}

void testGuard() {
    report("== guard ==");
    Yard y;
    loadBook(y);
    standBefore(y, person::Torvald);
    AGI_EXPECT(y.game.aimedPerson() == person::Torvald);
    AGI_EXPECT(y.game.openDialogue(person::Torvald));
    report("   " + std::string(y.game.dialogue().session().line()));
    AGI_EXPECT(has(y.game.dialogue().session().line(), "perna ainda está aberta"));
    AGI_EXPECT(choiceStarting(y, "Tome, beba isto") < 0); // nothing to give
    AGI_EXPECT(choose(y, "O que aconteceu com a sua perna?"));
    AGI_EXPECT(has(y.game.dialogue().session().line(), "poção de cura"));
    y.game.dialogue().close();

    // With a potion in the bag the conversation offers it; handing it over is the society's help.
    AGI_EXPECT(y.game.inventory().add(kPlayerHolder, item::HealthPotion).added == 1u);
    const usize eventsBefore = society(y).world().events().size();
    AGI_EXPECT(y.game.openDialogue(person::Torvald));
    AGI_EXPECT(choose(y, "Tome, beba isto"));
    AGI_EXPECT(society(y).world().events().size() == eventsBefore + 1u);
    AGI_EXPECT(society(y).world().events().back().kind == social::kHelp);
    AGI_EXPECT(has(y.game.message(), "Você deu"));
    AGI_EXPECT(y.game.inventory().countOf(kPlayerHolder, item::HealthPotion) == 0u);
    // He knows who helped him, and says so: then the truth about the north road.
    AGI_EXPECT(y.game.dialogue().knowsPlayerDid(person::Torvald, "ajuda"));
    AGI_EXPECT(has(y.game.dialogue().session().line(), "Pelos antigos"));
    AGI_EXPECT(choose(y, "O que você viu na trilha?"));
    AGI_EXPECT(has(y.game.dialogue().session().line(), "corvo de prata"));
    AGI_EXPECT(choose(y, "Eu vou investigar o santuário"));
    AGI_EXPECT(y.game.dialogue().memory().has("gancho.estrada_norte"));
    AGI_EXPECT(choose(y, "Combinado"));
    y.game.dialogue().close();
    AGI_EXPECT(!y.game.dialogue().session().isOpen() && y.game.dialogue().memory().has("visitou:torvald"));
    // Coming back, he greets the one who helped; the scholar has heard of it through the player.
    AGI_EXPECT(y.game.openDialogue(person::Torvald) && has(y.game.dialogue().session().line(), "graças àquele frasco"));
    y.game.dialogue().close();
    AGI_EXPECT(y.game.openDialogue(person::Halvard) && has(y.game.dialogue().session().line(), "Torvald falou com você"));
    AGI_EXPECT(choose(y, "Torvald viu homens"));
    AGI_EXPECT(has(y.game.dialogue().session().line(), "Tirar a centelha"));
    AGI_EXPECT(choose(y, "Pode contar comigo"));
    AGI_EXPECT(!y.game.dialogue().session().isOpen() && y.game.dialogue().memory().has("gancho.santuario"));
}

void testSmith() {
    report("== smith ==");
    Yard y;
    loadBook(y);
    // His axe, taken in front of him.
    const Vec3 eirik     = feetOf(y, person::Eirik);
    const BodyHandle axe = y.find("item_iron_axe_1");
    AGI_EXPECT(!axe.isNull());
    const Vec3 at = y.body(axe).position;
    Vec3 toward   = Vec3{eirik.x - at.x, 0.0f, eirik.z - at.z};
    toward        = toward.normalized();
    y.stand({at.x - toward.z * 1.2f, 0.05f, at.z + toward.x * 1.2f}); // beside the axe, in his sight
    y.lookAt(at);
    y.run(0.1f);
    y.press(&PlayerCommands::takeItem);
    report("   " + y.game.message());
    const bool taken = y.game.inventory().countOf(kPlayerHolder, item::IronAxe) == 1u;
    AGI_EXPECT(taken);
    AGI_EXPECT(y.game.dialogue().knowsPlayerDid(person::Eirik, "roubo"));
    standBefore(y, person::Eirik);
    AGI_EXPECT(y.game.openDialogue(person::Eirik));
    report("   " + std::string(y.game.dialogue().session().line()));
    AGI_EXPECT(has(y.game.dialogue().session().line(), "minha bancada"));
    AGI_EXPECT(choose(y, "Tome. Isto é seu."));
    AGI_EXPECT(y.game.inventory().countOf(kPlayerHolder, item::IronAxe) == 0u && y.game.inventory().countOf(person::Eirik, item::IronAxe) == 1u);
    AGI_EXPECT(society(y).world().events().back().kind == social::kPropertyReturn);
    AGI_EXPECT(has(y.game.dialogue().session().line(), "decência"));
}

void testQuiet() {
    report("== quiet ==");
    Yard y;
    loadBook(y);
    std::vector<u8> before, after;
    society(y).save(before);
    const CharacterId all[] = {person::Eirik, person::Ragnhild, person::Torvald, person::Solveig, person::Halvard};
    for (const CharacterId id : all) {
        AGI_EXPECT(y.game.openDialogue(id));
        // Walk every first-level topic that does not hand anything over, and come back.
        for (int round = 0; round < 3 && y.game.dialogue().session().isOpen(); ++round) {
            const DialogueSession& s = y.game.dialogue().session();
            usize pick = s.choiceCount() - 1;
            for (usize i = 0; i < s.choiceCount(); ++i) {
                if (!s.choice(i).hand && s.choice(i).target != "fim") { pick = i; break; }
            }
            AGI_EXPECT(y.game.chooseDialogue(pick));
        }
        y.game.dialogue().close();
    }
    society(y).save(after);
    AGI_EXPECT(before == after); // talking is not an act
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) g_report |= std::string_view(argv[i]) == "--report";
    testPeople();
    testGuard();
    testSmith();
    testQuiet();
    if (g_failures == 0) std::cout << "agi_dialogue_village_tests: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
