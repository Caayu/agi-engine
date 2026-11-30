#include "ProgressionContent.hpp"

namespace agi::sandbox {

namespace {

using namespace agi::progression;
using rpg::Stat;

// What practising each skill improves, and nothing else: no aspect is given
// to every skill. perLevel and limit are experimental.
//
//   skill        develops      improves with its level
//   Telekinesis  Will          sustain -5%/level (to 50%), force +5%/level (to 150%)
//   Gravity      Will          cost -4% (to 60%), duration +6% (to 160%)
//   Enhancement  Constitution  cost -3% (to 70%), duration +8% (to 180%)
//   EnergySlash  Intelligence  cost -4% (to 60%), intensity +3% (to 130%)
//   Fire, Frost, Lightning, Wind
//                Intelligence  cost -4% (to 60%), intensity +3% (to 130%)
//   Water        Intelligence  cost -4% (to 60%)
//   Blade        Strength      attack stamina -3% (to 70%), guard stamina -3% (to 70%)
//   Artifacts    Will          capacity of the absorbing sword +8% (to 180%)
//   Athletics    Vigor         running stamina -4% (to 60%)
struct SkillRow {
    DefId       id;
    const char* key;
    const char* name;
    Stat        attribute;
    f32         share;
    AspectRule  aspects[2];
    u8          aspectCount;
};
constexpr SkillRow kSkills[] = {
    {skill::Telekinesis, "skill.telekinesis", "Telecinese", Stat::Will, 0.5f,
     {{Aspect::Sustain, -0.05f, 0.5f}, {Aspect::Intensity, 0.05f, 1.5f}}, 2},
    {skill::Gravity, "skill.gravity", "Gravidade", Stat::Will, 0.5f,
     {{Aspect::Cost, -0.04f, 0.6f}, {Aspect::Duration, 0.06f, 1.6f}}, 2},
    {skill::Enhancement, "skill.enhancement", "Aprimoramento", Stat::Constitution, 0.5f,
     {{Aspect::Cost, -0.03f, 0.7f}, {Aspect::Duration, 0.08f, 1.8f}}, 2},
    {skill::EnergySlash, "skill.energy_slash", "Corte de energia", Stat::Intelligence, 0.5f,
     {{Aspect::Cost, -0.04f, 0.6f}, {Aspect::Intensity, 0.03f, 1.3f}}, 2},
    {skill::Fire, "skill.fire", "Fogo", Stat::Intelligence, 0.5f,
     {{Aspect::Cost, -0.04f, 0.6f}, {Aspect::Intensity, 0.03f, 1.3f}}, 2},
    {skill::Frost, "skill.frost", "Frio", Stat::Intelligence, 0.5f,
     {{Aspect::Cost, -0.04f, 0.6f}, {Aspect::Intensity, 0.03f, 1.3f}}, 2},
    {skill::Lightning, "skill.lightning", "Eletricidade", Stat::Intelligence, 0.5f,
     {{Aspect::Cost, -0.04f, 0.6f}, {Aspect::Intensity, 0.03f, 1.3f}}, 2},
    {skill::Water, "skill.water", "Água", Stat::Intelligence, 0.5f, {{Aspect::Cost, -0.04f, 0.6f}, {}}, 1},
    {skill::Wind, "skill.wind", "Vento", Stat::Intelligence, 0.5f,
     {{Aspect::Cost, -0.04f, 0.6f}, {Aspect::Intensity, 0.03f, 1.3f}}, 2},
    {skill::Blade, "skill.blade", "Espada", Stat::Strength, 0.5f,
     {{Aspect::Cost, -0.03f, 0.7f}, {Aspect::Sustain, -0.03f, 0.7f}}, 2},
    {skill::Artifacts, "skill.artifacts", "Artefatos de antimagia", Stat::Will, 0.25f, {{Aspect::Capacity, 0.08f, 1.8f}, {}}, 1},
    {skill::Athletics, "skill.athletics", "Atletismo", Stat::Vigor, 0.5f, {{Aspect::Sustain, -0.04f, 0.6f}, {}}, 1},
};

struct TechniqueRow {
    DefId       id;
    const char* key;
    const char* name;
    DefId       skill;
    DefId       unlock;
    u8          minLevel;
};
constexpr TechniqueRow kTechniques[] = {
    {knowledge::Telekinesis, "technique.telekinesis", "Telecinese", skill::Telekinesis, kNoDef, 0},
    {knowledge::GravityField, "technique.gravity_field", "Campo gravitacional", skill::Gravity, kNoDef, 0},
    {knowledge::EnergySlash, "technique.energy_slash", "Corte de energia", skill::EnergySlash, kNoDef, 0},
    {knowledge::Enhancement, "technique.enhancement", "Aprimoramento físico", skill::Enhancement, kNoDef, 0},
    {knowledge::Fire, "technique.fire", "Fogo", skill::Fire, kNoDef, 0},
    {knowledge::Frost, "technique.frost", "Gelo", skill::Frost, kNoDef, 0},
    {knowledge::Lightning, "technique.lightning", "Raio", skill::Lightning, kNoDef, 0},
    {knowledge::Water, "technique.water", "Água", skill::Water, kNoDef, 0},
    {knowledge::Wind, "technique.wind", "Vento", skill::Wind, kNoDef, 0},
    // Control of gravity at level 1, and more mana than the bench character has.
    {knowledge::Singularity, "technique.singularity", "Singularidade", skill::Gravity, kNoDef, 1},
    // Practises Fire or Frost, whichever is anchored: it belongs to no skill of its own.
    {knowledge::AnchoredZone, "technique.anchored_zone", "Zona ancorada", kNoDef, unlock::Anchoring, 0},
    // v0.6.7C: a technique of gravity, with nothing asked beyond knowing it.
    {knowledge::Reorientation, "technique.reorientation", "Reorientação gravitacional", skill::Gravity, kNoDef, 0},
};

constexpr DefId kLessons[]  = {source::LessonGravity,   source::LessonEnhancement, source::LessonSlash, source::LessonFire,
                               source::LessonFrost,     source::LessonLightning,   source::LessonWater, source::LessonWind,
                               source::LessonSingularity, source::LessonEconomy};
constexpr DefId kParcels[]  = {source::ParcelA, source::ParcelB, source::ParcelC};
constexpr DefId kTraining[] = {source::Conditioning};
constexpr DefId kVestiges[] = {source::Vestige};

constexpr StationInfo kStations[] = {
    {"progress_station_knowledge", "Estação de ensinamentos", SourceKind::Knowledge, kLessons},
    {"progress_station_training", "Estação de treinamento", SourceKind::Training, kTraining},
    {"progress_station_capacity", "Estação de ressonância", SourceKind::Capacity, kParcels},
    {"progress_station_unique", "Estação do vestígio", SourceKind::Unique, kVestiges},
};

[[nodiscard]] SourceDef lesson(DefId id, const char* key, const char* name, DefId teaches) {
    SourceDef def{};
    def.id   = id;
    def.key  = key;
    def.name = name;
    def.kind = SourceKind::Knowledge;
    def.grant(grantKnowledge(teaches));
    return def;
}

} // namespace

std::span<const StationInfo> progressionStations() noexcept { return kStations; }

std::string_view profileName(Profile profile) noexcept {
    switch (profile) {
        case Profile::Bench:    return "bancada";
        case Profile::Novice:   return "iniciante";
        case Profile::Veteran:  return "experiente";
        case Profile::Restored: return "restaurado";
    }
    return "?";
}

bool registerProgressionContent(Catalog& catalog) {
    bool ok = true;
    for (const SkillRow& row : kSkills) {
        SkillDef def{};
        def.id             = row.id;
        def.key            = row.key;
        def.name           = row.name;
        def.hasAttribute   = true;
        def.attribute      = row.attribute;
        def.attributeShare = row.share;
        for (u8 i = 0; i < row.aspectCount; ++i) {
            def.aspect(row.aspects[i].aspect, row.aspects[i].perLevel, row.aspects[i].limit);
        }
        ok = catalog.addSkill(def) && ok;
    }

    ok = catalog.addUnlock({unlock::Anchoring, "unlock.anchoring", "Ancoragem"}) && ok;

    for (const TechniqueRow& row : kTechniques) {
        KnowledgeDef def{};
        def.id       = row.id;
        def.key      = row.key;
        def.name     = row.name;
        def.kind     = KnowledgeKind::Technique;
        def.skill    = row.skill;
        def.unlock   = row.unlock;
        def.minLevel = row.minLevel;
        ok = catalog.addKnowledge(def) && ok;
    }
    KnowledgeDef economy{};
    economy.id     = knowledge::SustainEconomy;
    economy.key    = "principle.sustain_economy";
    economy.name   = "Princípio da economia de sustentação";
    economy.kind   = KnowledgeKind::Principle;
    economy.skill  = skill::Telekinesis;
    economy.aspect = Aspect::Sustain;
    economy.bonus  = -0.10f; // 10% less to hold, inside the skill's own limit
    ok = catalog.addKnowledge(economy) && ok;

    // Lessons. Some ask for control of something first: learning has an order
    // that practice opens, not a global level.
    SourceDef gravity = lesson(source::LessonGravity, "lesson.gravity", "Lição: campo gravitacional", knowledge::GravityField);
    gravity.require(requireLevel(skill::Telekinesis, 1));
    SourceDef slash = lesson(source::LessonSlash, "lesson.energy_slash", "Lição: corte de energia", knowledge::EnergySlash);
    slash.require(requireLevel(skill::Blade, 1));
    SourceDef lightning = lesson(source::LessonLightning, "lesson.lightning", "Lição: raio", knowledge::Lightning);
    lightning.require(requireLevel(skill::Fire, 1));
    SourceDef singularity = lesson(source::LessonSingularity, "lesson.singularity", "Lição: singularidade", knowledge::Singularity);
    singularity.require(requireKnowledge(knowledge::GravityField));
    SourceDef economyLesson = lesson(source::LessonEconomy, "lesson.sustain_economy", "Lição: economia de sustentação", knowledge::SustainEconomy);
    economyLesson.require(requireLevel(skill::Telekinesis, 2));
    ok = catalog.addSource(gravity) && ok;
    ok = catalog.addSource(lesson(source::LessonEnhancement, "lesson.enhancement", "Lição: aprimoramento físico", knowledge::Enhancement)) && ok;
    ok = catalog.addSource(slash) && ok;
    ok = catalog.addSource(lesson(source::LessonFire, "lesson.fire", "Lição: fogo", knowledge::Fire)) && ok;
    ok = catalog.addSource(lesson(source::LessonFrost, "lesson.frost", "Lição: gelo", knowledge::Frost)) && ok;
    ok = catalog.addSource(lightning) && ok;
    ok = catalog.addSource(lesson(source::LessonWater, "lesson.water", "Lição: água", knowledge::Water)) && ok;
    ok = catalog.addSource(lesson(source::LessonWind, "lesson.wind", "Lição: vento", knowledge::Wind)) && ok;
    ok = catalog.addSource(singularity) && ok;
    ok = catalog.addSource(economyLesson) && ok;

    // Three parcels of capacity, each once: 15 points of maximum mana.
    const char* const parcelKeys[] = {"capacity.parcel.a", "capacity.parcel.b", "capacity.parcel.c"};
    for (usize i = 0; i < std::size(kParcels); ++i) {
        SourceDef parcel{};
        parcel.id   = kParcels[i];
        parcel.key  = parcelKeys[i];
        parcel.name = "Parcela de ressonância";
        parcel.kind = SourceKind::Capacity;
        parcel.grant(grantGrowth(Stat::MaxMana, 15.0f));
        ok = catalog.addSource(parcel) && ok;
    }

    // Training of the body: five times at most, each one after more practice
    // than the one before (60 points earned, then 120, 180, ...). One point
    // of Will and five of maximum mana each.
    SourceDef conditioning{};
    conditioning.id      = source::Conditioning;
    conditioning.key     = "training.conditioning";
    conditioning.name    = "Condicionamento arcano";
    conditioning.kind    = SourceKind::Training;
    conditioning.maxUses = 5;
    conditioning.require(requirePractice(60.0f, 60.0f));
    conditioning.grant(grantGrowth(Stat::Will, 1.0f));
    conditioning.grant(grantGrowth(Stat::MaxMana, 5.0f));
    ok = catalog.addSource(conditioning) && ok;

    // The unique capability, and the technique that comes with it.
    SourceDef vestige{};
    vestige.id   = source::Vestige;
    vestige.key  = "unique.vestige.anchoring";
    vestige.name = "Vestígio de bancada";
    vestige.kind = SourceKind::Unique;
    vestige.grant(grantUnlock(unlock::Anchoring));
    vestige.grant(grantKnowledge(knowledge::AnchoredZone));
    ok = catalog.addSource(vestige) && ok;
    return ok;
}

bool profileAttributes(Profile profile, std::array<f32, rpg::kStatCount>& origin) noexcept {
    if (profile != Profile::Novice) {
        return false;
    }
    // A commoner: an able body and little of what magic asks for. Maximum
    // mana 88, recovering 4.4 a second.
    origin = rpg::defaultBaseStats();
    origin[static_cast<usize>(Stat::Strength)]     = 11.0f;
    origin[static_cast<usize>(Stat::Vigor)]        = 11.0f;
    origin[static_cast<usize>(Stat::Intelligence)] = 8.0f;
    origin[static_cast<usize>(Stat::Will)]         = 8.0f;
    return true;
}

void applyProfile(ProgressionWorld& world, CharacterId character, Profile profile) {
    const auto teachAll = [&](std::span<const DefId> what) {
        for (const DefId id : what) {
            world.teach(character, id);
        }
    };
    constexpr DefId kNine[] = {knowledge::Telekinesis, knowledge::GravityField, knowledge::EnergySlash, knowledge::Enhancement,
                               knowledge::Fire,        knowledge::Frost,        knowledge::Lightning,   knowledge::Water,
                               knowledge::Wind};
    switch (profile) {
        case Profile::Bench:
        case Profile::Restored:
            teachAll(kNine);
            world.teach(character, knowledge::Reorientation); // v0.6.7C: the bench tries it
            break;
        case Profile::Novice:
            world.teach(character, knowledge::Telekinesis);
            break;
        case Profile::Veteran: {
            teachAll(kNine);
            world.teach(character, knowledge::Reorientation);
            world.teach(character, knowledge::Singularity);
            world.teach(character, knowledge::SustainEconomy);
            // Practised: a level in the middle of each skill it uses most.
            struct LevelRow {
                DefId id;
                u8    level;
            };
            constexpr LevelRow kLevels[] = {
                {skill::Telekinesis, 4}, {skill::Gravity, 3}, {skill::Enhancement, 2}, {skill::EnergySlash, 3},
                {skill::Fire, 3},        {skill::Frost, 2},   {skill::Lightning, 2},   {skill::Water, 1},
                {skill::Wind, 1},        {skill::Blade, 4},   {skill::Artifacts, 2},   {skill::Athletics, 3}};
            for (const LevelRow& row : kLevels) {
                const f32 from = world.pointsForLevel(row.level);
                const f32 to   = world.pointsForLevel(static_cast<u8>(row.level + 1u));
                world.setPoints(character, row.id, from + 0.25f * (to - from));
            }
            // Developed: what years of it would have left in the body.
            world.grow(character, Stat::Will, 3.0f);
            world.grow(character, Stat::Intelligence, 2.0f);
            world.grow(character, Stat::Strength, 1.0f);
            world.grow(character, Stat::Vigor, 1.0f);
            // The three parcels of capacity, by the path anybody takes them:
            // they are spent for this character, and its station says so.
            for (const DefId parcel : kParcels) {
                world.acquire(character, parcel);
            }
            break;
        }
    }
}

} // namespace agi::sandbox
