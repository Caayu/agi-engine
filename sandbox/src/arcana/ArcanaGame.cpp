#include "ArcanaGame.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace agi::sandbox {

namespace {

using namespace agi::arcana;
using math::Quat;
using math::Vec3;
using rpg::CombatantHandle;
using rpg::DamageStatus;
using rpg::Resource;
using rpg::Stat;

constexpr usize kMaxFeedback = 96;

// Groups of the effects this game puts on combatants (rpg::EffectDesc::group).
constexpr u32 kEnhancementGroup = 1u;   // the Arcana enhancement, while its manifestation lives
constexpr u32 kWardGroup        = 2u;   // the warded target's protection
constexpr u32 kChillGroup       = 3u;   // slowed by cold, while its matter is below the chill threshold (v0.6.2)
constexpr u32 kShockGroup       = 4u;   // slowed for a moment by a pulse of charge (v0.6.2)
constexpr u32 kBenchGroupBase   = 100u; // + index into kBenchEffects

// Identity of a hit (rpg::DamageRequest::hitKey): the source kind in the top
// bits, what names the hit below. One blow of one fighter, one manifestation,
// one striking body.
constexpr u64 kMeleeKey   = 0x1000000000000000ull;
constexpr u64 kSlashKey   = 0x2000000000000000ull;
constexpr u64 kImpactKey  = 0x4000000000000000ull;
constexpr u64 kFallKey    = 0x8000000000000001ull;
// v0.6.2. Exposure: the kind, who it is on and the pulse of its matter (counts
// up, never repeats). A discharge: the pulse of the ElementWorld, so that one
// pulse is one damage per combatant by however many ways it arrived.
constexpr u64 kExposureKey = 0x3000000000000000ull;
constexpr u64 kColdBit     = 0x0800000000000000ull;
constexpr u64 kPulseKey    = 0x5000000000000000ull;
constexpr u64 kKeyPayload = 0x0FFFFFFFFFFFFFFFull;
constexpr f32 kBlowWindow = 1.5f; // s: longer than any attack's active window; attack numbers never repeat

// ---- Progression (v0.6.3) ---------------------------------------------------
// Identity of an action for practice (progression::PracticeReport::action):
// the kind in the top bits, what names the action below. Every report of one
// cast, one hold or one blow carries the same number, so that one action
// gives no more than one action can. Manifestation serials and attack numbers
// never repeat in a process.
constexpr u64 kActManifestation = 0x1000000000000000ull; // | serial of the manifestation
constexpr u64 kActBlow          = 0x2000000000000000ull; // | number of the attack
constexpr u64 kActVictim        = 0x3000000000000000ull; // | actor number of who was hurt << 8 | by what
constexpr u64 kActSprint        = 0x4000000000000000ull; // | which bout of running
constexpr u64 kActGuard         = 0x5000000000000000ull; // | what was stopped (its hit key)
constexpr u64 kActArtifact      = 0x6000000000000000ull; // | count of the wielder's artifact results
constexpr u64 kActImpact        = 0x7000000000000000ull; // | the body that struck
constexpr u64 kActPayload       = 0x0FFFFFFFFFFFFFFFull;

using progression::Aspect;
using progression::PracticeStage;

// Inventory & equipment (v0.6.4).
constexpr f32 kMinItemBodyMass = 0.5f; // kg: a body lighter than this is not worth the solver's trouble

// The four swords of v0.6 are items now: which definition each of them is.
[[nodiscard]] constexpr inventory::DefId swordItem(Sword sword) noexcept {
    switch (sword) {
        case Sword::Steel:     return item::SteelSword;
        case Sword::Nullifier: return item::NullifierSword;
        case Sword::Reflector: return item::ReflectorSword;
        case Sword::Absorber:  return item::AbsorberSword;
    }
    return inventory::kNoDef;
}
// And which artifact a weapon is, from what its definition says it can do.
[[nodiscard]] constexpr Sword swordOfTechnique(u32 kind) noexcept {
    return kind == technique::Nullifier ? Sword::Nullifier
         : kind == technique::Reflector ? Sword::Reflector
         : kind == technique::Absorber ? Sword::Absorber : Sword::Steel;
}

// What each ability is to progression: what has to be known to use it, the
// skill that using it practises, and where a menu would list it.
struct AbilityRow {
    progression::DefId knowledge;
    progression::DefId skill;
    AbilityCategory    category;
};
constexpr AbilityRow kAbilityRows[kAbilityTotal] = {
    {knowledge::Telekinesis, skill::Telekinesis, AbilityCategory::Motion},
    {knowledge::GravityField, skill::Gravity, AbilityCategory::Motion},
    {knowledge::EnergySlash, skill::EnergySlash, AbilityCategory::Weapon},
    {knowledge::Enhancement, skill::Enhancement, AbilityCategory::Body},
    {knowledge::Fire, skill::Fire, AbilityCategory::Elements},
    {knowledge::Frost, skill::Frost, AbilityCategory::Elements},
    {knowledge::Lightning, skill::Lightning, AbilityCategory::Elements},
    {knowledge::Water, skill::Water, AbilityCategory::Elements},
    {knowledge::Wind, skill::Wind, AbilityCategory::Elements},
    {knowledge::Singularity, skill::Gravity, AbilityCategory::Motion},
    {knowledge::AnchoredZone, skill::Fire, AbilityCategory::Elements}, // fire or cold: see ArcanaGame::skillOf
    {knowledge::Reorientation, skill::Gravity, AbilityCategory::Motion},
};

[[nodiscard]] progression::DefId elementSkill(Element element) noexcept {
    switch (element) {
        case Element::Fire:      return skill::Fire;
        case Element::Frost:     return skill::Frost;
        case Element::Lightning: return skill::Lightning;
        case Element::Water:     return skill::Water;
    }
    return skill::Fire;
}

// A few letters for a skill, for the one line that lists them all.
[[nodiscard]] const char* skillTag(progression::DefId id) noexcept {
    switch (id) {
        case skill::Telekinesis: return "Tel";
        case skill::Gravity:     return "Grav";
        case skill::Enhancement: return "Aprim";
        case skill::EnergySlash: return "Corte";
        case skill::Fire:        return "Fogo";
        case skill::Frost:       return "Frio";
        case skill::Lightning:   return "Eletr";
        case skill::Water:       return "Água";
        case skill::Wind:        return "Vento";
        case skill::Blade:       return "Espada";
        case skill::Artifacts:   return "Artef";
        case skill::Athletics:   return "Atlet";
        default:                 return "?";
    }
}

struct BenchEffect {
    const char*     name; // as announced
    const char*     tag;  // as listed among the active effects
    Stat            stat;
    rpg::ModifierOp op;
    f32             magnitude;
};
constexpr BenchEffect kBenchEffects[] = {
    {"força +8 (golpes mais fortes)", "força+8", Stat::Strength, rpg::ModifierOp::Flat, 8.0f},
    {"pele de pedra (defesa física +100)", "pele de pedra", Stat::Armor, rpg::ModifierOp::Flat, 100.0f},
    {"proteção arcana (resistência arcana +50%)", "proteção arcana", Stat::ResistArcane, rpg::ModifierOp::Flat, 0.5f},
    {"vulnerabilidade arcana (resistência arcana -50%)", "vulnerab. arcana", Stat::ResistArcane, rpg::ModifierOp::Flat, -0.5f},
    {"regeneração (+4 de vida por segundo)", "regeneração", Stat::HealthRegen, rpg::ModifierOp::Flat, 4.0f},
    {"fôlego (stamina volta 100% mais rápido)", "fôlego", Stat::StaminaRegen, rpg::ModifierOp::Percent, 1.0f},
};
constexpr u32 kBenchEffectCount = static_cast<u32>(std::size(kBenchEffects));

struct BuildPreset {
    f32 strength, vigor, constitution, intelligence, will;
};
constexpr BuildPreset kBuilds[kBuildCount] = {
    {10.0f, 10.0f, 10.0f, 10.0f, 10.0f}, // Balanced
    {18.0f, 16.0f, 14.0f, 6.0f, 6.0f},   // Physical
    {6.0f, 8.0f, 8.0f, 18.0f, 16.0f},    // Arcane
};

[[nodiscard]] bool startsWith(const std::string& text, std::string_view prefix) noexcept {
    return text.compare(0, prefix.size(), prefix) == 0;
}

[[nodiscard]] bool isFinite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

constexpr std::string_view kArcanaTarget  = "arcana_target_";
constexpr std::string_view kElementTarget = "element_target_";

// What the scene's training targets are, by the end of their name.
[[nodiscard]] TargetProfile profileOf(const std::string& name, bool dynamic) noexcept {
    if (dynamic) {
        return TargetProfile::Plain;
    }
    if (startsWith(name, kElementTarget)) {
        const std::string_view number = std::string_view(name).substr(kElementTarget.size());
        if (number == "2") return TargetProfile::Fireproof;
        if (number == "3") return TargetProfile::FrostWeak;
        if (number == "4") return TargetProfile::Grounded;
        if (number == "5") return TargetProfile::Wooden;
        return TargetProfile::Common;
    }
    const std::string_view suffix = std::string_view(name).substr(kArcanaTarget.size());
    if (suffix == "1") return TargetProfile::Armoured;
    if (suffix == "3") return TargetProfile::Warded;
    if (suffix == "4") return TargetProfile::Vulnerable;
    if (suffix == "5") return TargetProfile::Immune;
    return TargetProfile::Common;
}

[[nodiscard]] bool isElemental(Ability ability) noexcept { return static_cast<u32>(ability) >= kFirstElementalAbility; }

[[nodiscard]] Element elementOf(Ability ability) noexcept {
    switch (ability) {
        case Ability::Frost:     return Element::Frost;
        case Ability::Lightning: return Element::Lightning;
        case Ability::Water:     return Element::Water;
        default:                 return Element::Fire;
    }
}

[[nodiscard]] Element elementOf(EmitterMode mode) noexcept {
    switch (mode) {
        case EmitterMode::Frost:     return Element::Frost;
        case EmitterMode::Lightning: return Element::Lightning;
        case EmitterMode::Water:     return Element::Water;
        default:                     return Element::Fire;
    }
}

[[nodiscard]] const char* boltName(Element element) noexcept {
    switch (element) {
        case Element::Fire:      return "projétil de fogo";
        case Element::Frost:     return "projétil de gelo";
        case Element::Lightning: return "raio";
        case Element::Water:     return "orbe de água";
    }
    return "projétil";
}

[[nodiscard]] std::string textBar(f32 value, f32 maximum) {
    constexpr int kCells = 10;
    const f32 fraction   = maximum > 0.0f ? std::clamp(value / maximum, 0.0f, 1.0f) : 0.0f;
    const int filled     = static_cast<int>(std::lround(fraction * static_cast<f32>(kCells)));
    std::string bar      = "[";
    bar.append(static_cast<usize>(filled), '#');
    bar.append(static_cast<usize>(kCells - filled), '-');
    bar += ']';
    return bar;
}

} // namespace

std::string_view abilityName(Ability ability) noexcept {
    switch (ability) {
        case Ability::Telekinesis:  return "Telecinese";
        case Ability::GravityField: return "Campo gravitacional";
        case Ability::EnergySlash:  return "Corte de energia";
        case Ability::Enhancement:  return "Aprimoramento físico";
        case Ability::Fire:         return "Fogo";
        case Ability::Frost:        return "Gelo";
        case Ability::Lightning:    return "Raio";
        case Ability::Water:        return "Água";
        case Ability::Wind:         return "Vento";
        case Ability::Singularity:  return "Singularidade";
        case Ability::Reorientation: return "Reorientação gravitacional";
        case Ability::AnchoredZone: return "Zona ancorada";
    }
    return "?";
}

std::string_view abilityCategoryName(AbilityCategory category) noexcept {
    switch (category) {
        case AbilityCategory::Motion:   return "Movimento e gravidade";
        case AbilityCategory::Body:     return "Corpo";
        case AbilityCategory::Weapon:   return "Armas";
        case AbilityCategory::Elements: return "Elementos";
    }
    return "?";
}

AbilityCategory abilityCategory(Ability ability) noexcept {
    return static_cast<u32>(ability) < kAbilityTotal ? kAbilityRows[static_cast<usize>(ability)].category : AbilityCategory::Motion;
}

std::string_view emitterModeName(EmitterMode mode) noexcept {
    switch (mode) {
        case EmitterMode::Slash:     return "cortes de energia";
        case EmitterMode::Fire:      return "fogo";
        case EmitterMode::Frost:     return "gelo";
        case EmitterMode::Lightning: return "raios";
        case EmitterMode::Water:     return "água";
    }
    return "?";
}

std::string_view fieldVariantName(FieldVariant variant) noexcept {
    switch (variant) {
        case FieldVariant::Light:      return "gravidade reduzida";
        case FieldVariant::Heavy:      return "gravidade aumentada";
        case FieldVariant::Weightless: return "gravidade zero";
        case FieldVariant::Inverted:   return "gravidade invertida";
        case FieldVariant::Sideways:   return "gravidade redirecionada";
        case FieldVariant::Attract:    return "atração";
        case FieldVariant::Repel:      return "repulsão";
    }
    return "?";
}

std::string_view swordName(Sword sword) noexcept {
    switch (sword) {
        case Sword::Steel:     return "Lâmina de aço";
        case Sword::Nullifier: return "Espada de anulação";
        case Sword::Reflector: return "Espada de reflexão";
        case Sword::Absorber:  return "Espada de absorção";
    }
    return "?";
}

std::string_view targetProfileName(TargetProfile profile) noexcept {
    switch (profile) {
        case TargetProfile::Plain:      return "objeto";
        case TargetProfile::Common:     return "alvo comum";
        case TargetProfile::Armoured:   return "alvo blindado";
        case TargetProfile::Warded:     return "alvo protegido";
        case TargetProfile::Vulnerable: return "alvo vulnerável";
        case TargetProfile::Immune:     return "alvo imune";
        case TargetProfile::Emitter:    return "emissor";
        case TargetProfile::Fireproof:  return "alvo resistente a fogo";
        case TargetProfile::FrostWeak:  return "alvo vulnerável a frio";
        case TargetProfile::Grounded:   return "alvo imune a eletricidade";
        case TargetProfile::Wooden:     return "boneco de madeira";
    }
    return "?";
}

std::string_view buildName(Build build) noexcept {
    switch (build) {
        case Build::Balanced: return "equilibrado";
        case Build::Physical: return "físico";
        case Build::Arcane:   return "arcano";
    }
    return "?";
}

ArtifactKind artifactOf(Sword sword) noexcept {
    switch (sword) {
        case Sword::Steel:     return ArtifactKind::None;
        case Sword::Nullifier: return ArtifactKind::Nullifier;
        case Sword::Reflector: return ArtifactKind::Reflector;
        case Sword::Absorber:  return ArtifactKind::Absorber;
    }
    return ArtifactKind::None;
}

ArcanaGame::ArcanaGame(PhysicsWorld& world, const ArcanaGameConfig& config)
    : m_world(&world), m_config(config), m_elements(world), m_arcana(world), m_progression(config.progression),
      m_inventory(config.inventory), m_society(world, m_rpg, m_inventory, kPlayerCharacter) {
    m_feedback.reserve(kMaxFeedback);
    m_queryScratch.reserve(64);
    // The solid sword is settled in lateTick(), after the character and the physics moved (v0.6.7A).
    m_fighter.setDeferredSettle(true);
    m_arcana.setElements(&m_elements); // what an elemental manifestation acts on
    // One modifier system: the enhancement's scales reach the character
    // through the RPG core's effects, not through Arcana writing them too.
    m_arcana.config().driveCharacterModifiers = false;
    // There is a player from the start, also before any scene is bound.
    m_player       = m_rpg.create();
    m_playerCaster = m_rpg.actorOf(m_player);
    elements::ActorDesc matter{};
    matter.actor   = m_playerCaster;
    m_playerMatter = m_elements.createActor(matter);
    // The player's progression: the definitions, once, and a character that
    // is not this combatant. bind() makes new combatants; the character stays.
    [[maybe_unused]] const bool registered = registerProgressionContent(m_progression.catalog());
    m_progression.createCharacter(kPlayerCharacter);
    applyProfile(m_progression, kPlayerCharacter, Profile::Bench);
    m_progression.bind(kPlayerCharacter, m_rpg, m_player);
    // What the character carries: the definitions, once, and the four swords
    // of v0.6 with the steel one in the hand. Like progression, it is the
    // character's and outlives every combatant.
    [[maybe_unused]] const bool items = registerInventoryContent(m_inventory.catalog());
    m_inventory.createHolder(kPlayerHolder);
    for (const inventory::DefId def : startingKit()) {
        m_inventory.add(kPlayerHolder, def);
    }
    if (const inventory::CarriedItem* steel = m_inventory.firstOf(kPlayerHolder, item::SteelSword)) {
        m_inventory.equip(kPlayerHolder, steel->id);
    }
    m_inventory.bind(kPlayerHolder, m_rpg, m_player);
    m_displaced.reserve(16);
    refreshWeapon();
}

std::string_view ArcanaGame::bodyName(BodyHandle body) const noexcept {
    const u64 bits = body.bits();
    const auto it  = std::lower_bound(m_names.begin(), m_names.end(), bits,
                                      [](const NamedBody& entry, u64 key) noexcept { return entry.body < key; });
    return (it != m_names.end() && it->body == bits) ? std::string_view(it->name) : std::string_view{};
}

// A combatant's body as matter: one object for all of its bodies, reported
// (its exposure becomes damage), under the combatant's own number. A fixture
// with health stands for a creature, so it is flesh whatever its model looks
// like, unless the scene made it of wood or of flesh itself.
void ArcanaGame::bindMatter(BodyHandle body, CombatantHandle combatant) {
    const RigidBody* rigid = m_world->getBody(body);
    const u32 actor        = m_rpg.actorOf(combatant);
    if (rigid == nullptr || actor == rpg::kNoActor) {
        return;
    }
    const std::span<const elements::ElementObject> all = m_elements.objects();
    for (usize i = 0; i < all.size(); ++i) {
        if (all[i].actor == actor) {
            m_elements.addBody(m_elements.objectAt(i), body);
            return;
        }
    }
    elements::BindDesc desc{};
    desc.reportExposure = true;
    desc.actor          = actor;
    if (rigid->material.substance != Substance::Wood && rigid->material.substance != Substance::Flesh) {
        desc.setSubstance = true;
        desc.substance    = Substance::Flesh;
    }
    m_elements.bind(body, desc);
}

void ArcanaGame::say(std::string text) {
    m_message    = std::move(text);
    m_messageAge = 0.0f;
}

// An action that did not happen for want of a resource: said at once and
// marked on that resource, so it never reads as a command that got lost.
void ArcanaGame::refuse(Resource resource, std::string text) {
    m_refusalAge[static_cast<usize>(resource)] = 0.0f;
    say(std::move(text));
    push(Feedback::Kind::Refused, m_aim.eye + m_aim.direction * 0.9f, m_aim.direction, 0.0f);
}

void ArcanaGame::push(Feedback::Kind kind, const Vec3& position, const Vec3& direction, f32 magnitude) {
    if (m_feedback.size() < kMaxFeedback) { // nobody drawing: keep it bounded
        m_feedback.push_back({kind, position, direction, magnitude});
    }
}

TrainingTarget* ArcanaGame::targetOf(BodyHandle body) noexcept {
    for (TrainingTarget& target : m_targets) {
        if (target.body == body) {
            return &target;
        }
    }
    // A target made of several bodies is still one target (v0.6.7C-R1: a
    // standing stone is a plinth, a slab and a pointed top): any of them is it.
    const std::string_view name = bodyName(body);
    if (!name.empty()) {
        for (TrainingTarget& target : m_targets) {
            if (target.name == name) {
                return &target;
            }
        }
    }
    return nullptr;
}

TrainingTarget* ArcanaGame::targetOf(CombatantHandle combatant) noexcept {
    if (combatant.isNull()) {
        return nullptr;
    }
    for (TrainingTarget& target : m_targets) {
        if (target.combatant == combatant) {
            return &target;
        }
    }
    return nullptr;
}

std::string ArcanaGame::nameOf(CombatantHandle combatant) const {
    if (combatant == m_player && !combatant.isNull()) {
        return "você";
    }
    if (const identity::CharacterId who = m_society.characterOf(combatant); who != identity::kNoCharacter) {
        return std::string(m_society.registry().nameOf(who)); // a person of the social yard (v0.6.5)
    }
    for (const TrainingTarget& target : m_targets) {
        if (target.combatant == combatant && !combatant.isNull()) {
            return target.label;
        }
    }
    return "ninguém";
}

f32 ArcanaGame::absorbRoom() const noexcept {
    return m_sword == Sword::Absorber ? std::max(absorberCapacity() - m_charge, 0.0f) : 0.0f;
}

void ArcanaGame::takeCharge(f32 energy) noexcept {
    if (energy > 0.0f) {
        m_charge = std::min(m_charge + energy, absorberCapacity());
    }
}

// The pivot of the sword arm. Since v0.6.7A the sword that is drawn is the
// sword that collides, so this point is also what the first person sees the
// sword turn about: 30 cm under the eye, 20 cm to the right and 15 cm ahead,
// level (it goes with the body, not with where the head looks). That puts the
// guard at rest where the view model of v0.6 to v0.6.6 had it, and keeps the
// pivot 10 cm inside the character's capsule (radius 35 cm) on every side: a
// character standing against a wall still has room for the hilt (9.5 cm).
combat::SwordFrame ArcanaGame::swordFrame(const AimFrame& aim, const CharacterController& character) noexcept {
    combat::SwordFrame frame = swordFrame(aim);
    frame.feet               = character.position();
    frame.bodyHeight         = character.height();
    frame.bodyRadius         = character.radius();
    return frame;
}

combat::SwordFrame ArcanaGame::swordFrame(const AimFrame& aim) noexcept {
    Vec3 level = aim.direction - aim.up * Vec3::dot(aim.direction, aim.up);
    if (level.lengthSquared() < 1.0e-4f) {
        // Looking straight along up: the way the body faces is the camera's yaw.
        const Vec3 facing = aim.facing();
        level = facing - aim.up * Vec3::dot(facing, aim.up);
    }
    level            = level.lengthSquared() > 1.0e-8f ? level.normalized() : Vec3::unitZ();
    const Vec3 right = Vec3::cross(aim.up, level);
    return {aim.eye - aim.up * 0.22f + right * 0.20f + level * 0.15f, aim.direction, aim.up};
}

// ---------------------------------------------------------------------------
// Combatants
// ---------------------------------------------------------------------------
void ArcanaGame::applyBuild() {
    const BuildPreset& preset = kBuilds[static_cast<usize>(m_build)];
    // The attribute set is where the character starts from (its origin).
    // What it developed since stays on top of it, and progression writes the
    // sum to the combatant: the base has one writer.
    m_progression.setOrigin(kPlayerCharacter, Stat::Strength, preset.strength);
    m_progression.setOrigin(kPlayerCharacter, Stat::Vigor, preset.vigor);
    m_progression.setOrigin(kPlayerCharacter, Stat::Constitution, preset.constitution);
    m_progression.setOrigin(kPlayerCharacter, Stat::Intelligence, preset.intelligence);
    m_progression.setOrigin(kPlayerCharacter, Stat::Will, preset.will);
}

// The warded target's protection is an effect, and a magical one: that is what
// lets the nullifying sword take it away.
void ArcanaGame::applyWards() {
    for (const TrainingTarget& target : m_targets) {
        if (target.profile != TargetProfile::Warded) {
            continue;
        }
        rpg::EffectDesc ward{};
        ward.target    = target.combatant;
        ward.source    = target.combatant;
        ward.group     = kWardGroup;
        ward.stat      = Stat::ResistArcane;
        ward.op        = rpg::ModifierOp::Flat;
        ward.rule      = rpg::StackRule::Replace;
        ward.flags     = rpg::kEffectMagical;
        ward.magnitude = m_config.rules.wardedTargetResistance;
        m_rpg.addEffect(ward);
    }
}

// The character's proxies are the player's bodies. They are recreated when the
// world is cleared, so the link is checked every tick (four comparisons).
void ArcanaGame::linkPlayerBodies(CharacterController& character) {
    const std::span<const BodyHandle> proxies = character.proxyBodies();
    bool same = true;
    for (usize i = 0; i < m_playerBodies.size(); ++i) {
        same = same && (i < proxies.size() ? proxies[i] : BodyHandle{}) == m_playerBodies[i];
    }
    if (same) {
        return;
    }
    for (usize i = 0; i < m_playerBodies.size(); ++i) {
        m_rpg.unlinkBody(m_playerBodies[i]);
        m_elements.removeBody(m_playerBodies[i]);
        m_playerBodies[i] = i < proxies.size() ? proxies[i] : BodyHandle{};
        if (RigidBody* body = m_world->getBodyMut(m_playerBodies[i])) {
            body->reportImpacts = true;
            m_rpg.linkBody(m_player, m_playerBodies[i]);
            m_elements.addBody(m_playerMatter, m_playerBodies[i]); // charge and water that reach a proxy reach the player
        }
    }
    m_society.setPlayerBodies(m_playerBodies); // what the player does is not hidden by the player's own body
}

void ArcanaGame::noteMover(BodyHandle body, CombatantHandle by, progression::DefId skillId) noexcept {
    if (body.isNull() || by.isNull()) {
        return;
    }
    Mover* place = &m_movers[0];
    for (Mover& mover : m_movers) {
        if (mover.body == body) {
            place = &mover;
            break;
        }
        if (mover.remaining < place->remaining) {
            place = &mover; // the free one, or the one closest to being forgotten
        }
    }
    *place = {body, by, m_config.rules.moverMemory, skillId};
}

progression::DefId ArcanaGame::moverSkill(BodyHandle body) const noexcept {
    for (const Mover& mover : m_movers) {
        if (mover.remaining > 0.0f && mover.body == body) {
            return mover.skill;
        }
    }
    return progression::kNoDef;
}

CombatantHandle ArcanaGame::moverOf(BodyHandle body) const noexcept {
    for (const Mover& mover : m_movers) {
        if (mover.remaining > 0.0f && mover.body == body) {
            return mover.by;
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// Yard
// ---------------------------------------------------------------------------
void ArcanaGame::bind(std::span<const SceneBodyInfo> bodies, std::span<const SceneWaterDesc> waters) {
    m_arcana.clear();
    m_elements.clear(); // the world it described was cleared: every binding, state and puddle goes
    m_fighter.reset();
    m_dodgeWait  = 0.0f; // v0.6.7D: no dodge waiting, no attack held for the end of one
    m_heldAttack = combat::AttackKind::None;
    m_rpg.clear();
    m_names.clear();
    m_stations.clear();
    m_fieldWatch = {};
    m_notice.clear();
    m_wasSprinting = false;
    m_targets.clear();
    m_emitters.clear();
    m_levitators.clear();
    m_props.clear();
    m_feedback.clear();
    m_hold         = {};
    m_aimed        = {};
    m_charge       = 0.0f;
    m_strength     = 1.0f;
    m_swordPending = false;
    m_time         = 0.0f;
    m_message.clear();
    m_messageAge = 1000.0f;
    m_inventory.clearLoose(); // the world the loose items lay in was cleared; what is carried stays
    m_aimedItem      = inventory::kNoItem;
    m_dropsSinceTick = 0;

    m_player       = m_rpg.create();
    m_playerCaster = m_rpg.actorOf(m_player);
    // The combatant is new; the character is who it was. Its permanent values
    // (the attributes it started with and everything it developed) are
    // written to the new combatant: nothing is granted again on the way.
    m_progression.bind(kPlayerCharacter, m_rpg, m_player);
    // And it wears what the character wears (before the rest below, so that it
    // is born full at the maxima its gear gives).
    m_inventory.bind(kPlayerHolder, m_rpg, m_player);
    refreshWeapon();
    // A new combatant is born rested, at the maxima the character has: the
    // one moment a larger reserve comes full (it is a birth, not a growth).
    m_rpg.reset(m_player);
    elements::ActorDesc playerMatter{};
    playerMatter.actor = m_playerCaster;
    m_playerMatter     = m_elements.createActor(playerMatter);
    m_playerBodies   = {};
    m_movers         = {};
    m_lastDealt      = {};
    m_lastTaken      = {};
    m_refusalAge.fill(1000.0f);
    m_wasAlive       = true;
    m_sprintSpent    = false;
    m_enhanced       = false;
    m_enhancedSerial = 0;
    m_benchEffect    = 0;

    const CombatRules& rules = m_config.rules;
    // What a fixture is as a combatant. None of them mends itself, so the
    // numbers a test reads stay where the last hit left them.
    const auto makeFixture = [&](TargetProfile profile) {
        rpg::CombatantDesc desc{};
        desc.base[static_cast<usize>(Stat::HealthRegen)] = -1000.0f;
        switch (profile) {
            case TargetProfile::Armoured:
                desc.base[static_cast<usize>(Stat::Armor)] = rules.armouredTargetArmor;
                break;
            case TargetProfile::Vulnerable:
                desc.base[static_cast<usize>(Stat::ResistSlashing)] = -rules.vulnerableTargetWeakness;
                break;
            case TargetProfile::Immune:
                desc.immunities = rpg::immunityBit(rpg::DamageType::Arcane);
                break;
            case TargetProfile::Emitter:
                desc.base[static_cast<usize>(Stat::MaxHealth)] = rules.emitterHealth - 100.0f; // the formula gives 100
                break;
            case TargetProfile::Fireproof:
                desc.base[static_cast<usize>(Stat::ResistFire)] = rules.fireproofResistance;
                break;
            case TargetProfile::FrostWeak:
                desc.base[static_cast<usize>(Stat::ResistFrost)] = -rules.frostWeakness;
                break;
            case TargetProfile::Grounded:
                desc.immunities = rpg::immunityBit(rpg::DamageType::Electric);
                break;
            case TargetProfile::Plain:
            case TargetProfile::Common:
            case TargetProfile::Warded:
            case TargetProfile::Wooden:
                break;
        }
        return m_rpg.create(desc);
    };
    const auto listen = [&](BodyHandle body, CombatantHandle combatant) {
        m_rpg.linkBody(combatant, body);
        if (RigidBody* edit = m_world->getBodyMut(body)) {
            edit->reportImpacts = true; // what strikes it is heard
        }
        bindMatter(body, combatant); // and what heats, chills or charges it is reported
    };

    m_names.reserve(bodies.size());
    for (const SceneBodyInfo& info : bodies) {
        if (m_world->isAlive(info.body)) {
            m_names.push_back({info.body.bits(), info.name});
        }
    }
    std::sort(m_names.begin(), m_names.end(), [](const NamedBody& a, const NamedBody& b) noexcept { return a.body < b.body; });
    bindItems(bodies);

    for (const SceneBodyInfo& info : bodies) {
        const RigidBody* body = m_world->getBody(info.body);
        if (body == nullptr) {
            continue;
        }
        // The bounds of the object, whatever number of bodies it is made of
        // (its first body is where it is found; its size is all of them).
        AABB bounds = body->collider.computeWorldAABB(body->position, body->rotation);
        if (info.colliderIndex == 0u) {
            for (const SceneBodyInfo& other : bodies) {
                const RigidBody* part = other.colliderIndex != 0u && other.name == info.name ? m_world->getBody(other.body) : nullptr;
                if (part != nullptr) {
                    const AABB b = part->collider.computeWorldAABB(part->position, part->rotation);
                    bounds.min   = {std::min(bounds.min.x, b.min.x), std::min(bounds.min.y, b.min.y), std::min(bounds.min.z, b.min.z)};
                    bounds.max   = {std::max(bounds.max.x, b.max.x), std::max(bounds.max.y, b.max.y), std::max(bounds.max.z, b.max.z)};
                }
            }
        }
        if (info.colliderIndex == 0u && (startsWith(info.name, kArcanaTarget) || startsWith(info.name, kElementTarget))) {
            TrainingTarget target{};
            target.body    = info.body;
            target.name    = info.name;
            target.profile = profileOf(info.name, info.role == SceneObjectRole::Dynamic);
            target.label   = target.profile == TargetProfile::Plain ? info.name : std::string(targetProfileName(target.profile));
            if (target.profile != TargetProfile::Plain) {
                target.combatant = makeFixture(target.profile);
                listen(info.body, target.combatant);
            }
            m_targets.push_back(std::move(target));
        } else if (info.colliderIndex == 0u && startsWith(info.name, "arcana_emitter_")) {
            Emitter emitter{};
            emitter.body      = info.body;
            emitter.name      = info.name;
            emitter.combatant = makeFixture(TargetProfile::Emitter);
            emitter.caster    = m_rpg.actorOf(emitter.combatant); // the number it casts under is its own
            Vec3 forward   = body->rotation.rotate({0.0f, 0.0f, 1.0f});
            forward.y      = 0.0f;
            emitter.forward = forward.lengthSquared() > 1.0e-6f ? forward.normalized() : Vec3{0.0f, 0.0f, 1.0f};
            const f32 depth = body->collider.type == ColliderType::Box ? body->collider.halfExtents.z : body->collider.radius;
            emitter.muzzle  = Vec3{body->position.x, bounds.min.y + 1.35f, body->position.z} + emitter.forward * (depth + 0.75f);
            emitter.sealed  = startsWith(info.name, "arcana_emitter_sealed");
            emitter.timer   = m_config.emitterFirstShot;
            listen(info.body, emitter.combatant);
            // What a reflected slash comes back to: it has health, and counts the hits it takes.
            TrainingTarget target{};
            target.body      = info.body;
            target.name      = info.name;
            target.profile   = TargetProfile::Emitter;
            target.label     = emitter.sealed ? "emissor lacrado" : "emissor";
            target.combatant = emitter.combatant;
            m_emitters.push_back(std::move(emitter));
            m_targets.push_back(std::move(target));
        } else if (info.colliderIndex == 0u && startsWith(info.name, "arcana_levitator_")) {
            Levitator levitator{};
            levitator.body   = info.body;
            levitator.name   = info.name;
            levitator.caster = m_rpg.issueActor(); // it acts, but is nobody's opponent: a number, no combatant
            levitator.anchor = {body->position.x, bounds.max.y + 0.2f, body->position.z};
            levitator.timer  = 1.0f;
            m_levitators.push_back(std::move(levitator));
        } else if (info.colliderIndex == 0u && startsWith(info.name, "progress_station_")) {
            // A stone that stands for a kind of source. Which sources is the
            // definition's business: the stone is only where they stand.
            const std::span<const StationInfo> all = progressionStations();
            for (usize i = 0; i < all.size(); ++i) {
                if (info.name == all[i].sceneName) {
                    Station station{};
                    station.body = info.body;
                    station.info = static_cast<u32>(i);
                    station.top  = {body->position.x, bounds.max.y + 0.35f, body->position.z};
                    m_stations.push_back(station);
                }
            }
        }
        if (info.role == SceneObjectRole::Dynamic &&
            (startsWith(info.name, "arcana_") || startsWith(info.name, "arcane_") || startsWith(info.name, "element_"))) {
            m_props.push_back({info.body, body->position, body->rotation});
        }
    }
    // The scene's water: puddles, and sheets of ice where it says below zero.
    for (const SceneWaterDesc& water : waters) {
        m_elements.addPatch(water.position, water.radius, water.depth * math::kPi * water.radius * water.radius, water.conductivity,
                            water.temperature, true);
    }
    // A fixture made of several bodies is still one combatant: a blow that
    // touches two of them is one blow.
    for (const SceneBodyInfo& info : bodies) {
        if (info.colliderIndex == 0u || !m_world->isAlive(info.body)) {
            continue;
        }
        for (const TrainingTarget& target : m_targets) {
            if (target.name == info.name && !target.combatant.isNull()) {
                listen(info.body, target.combatant);
            }
        }
    }
    for (Levitator& levitator : m_levitators) {
        const std::string wanted = "arcana_levitated_" + levitator.name.substr(std::string_view("arcana_levitator_").size());
        for (const SceneBodyInfo& info : bodies) {
            const RigidBody* prop = m_world->getBody(info.body);
            if (prop != nullptr && info.role == SceneObjectRole::Dynamic && info.name == wanted) {
                levitator.prop      = info.body;
                levitator.holdPoint = prop->position + Vec3{0.0f, m_config.levitatorHeight, 0.0f};
            }
        }
    }
    // The persons of the social yard (v0.6.5): combatants like the rest, with
    // matter and impacts; who they are is the society's.
    for (const VillageSociety::Created& made : m_society.bind(bodies, m_player)) {
        listen(made.body, made.combatant);
    }
    applyWards();
}

void ArcanaGame::resetExperiment() {
    m_arcana.clear();
    m_elements.reset(); // fires out, the burnt and the melted whole again, the ground as the scene had it
    m_fighter.reset();
    m_dodgeWait  = 0.0f; // v0.6.7D: no dodge waiting, no attack held for the end of one
    m_heldAttack = combat::AttackKind::None;
    m_feedback.clear();
    m_hold         = {};
    m_aimed        = {};
    m_charge       = 0.0f;
    m_swordPending = false;
    m_fieldWatch   = {}; // the fields ended. Progression is the character's: a reset of the yard does not touch it
    for (const Prop& prop : m_props) {
        if (m_world->teleportBody(prop.body, prop.position, prop.rotation)) {
            RigidBody* body       = m_world->getBodyMut(prop.body);
            body->linearVelocity  = Vec3::zero();
            body->angularVelocity = Vec3::zero();
        }
    }
    for (TrainingTarget& target : m_targets) {
        target.hits        = 0;
        target.lastImpulse = 0.0f;
        target.sinceHit    = 1000.0f;
        target.lastBy.clear();
        target.lastDamage = 0.0f;
        target.lastStatus = DamageStatus::NoDamage;
    }
    for (Emitter& emitter : m_emitters) {
        emitter.active = false;
        emitter.timer  = m_config.emitterFirstShot;
        emitter.fired  = 0;
    }
    for (Levitator& levitator : m_levitators) {
        levitator.link  = {};
        levitator.timer = 1.0f;
    }
    // Every combatant alive and rested, with nothing on it: the only
    // resurrection there is. Attributes are fundamental values and stay.
    for (usize i = 0; i < m_rpg.count(); ++i) {
        m_rpg.reset(m_rpg.handleAt(i));
    }
    applyWards();
    m_society.reset(); // persons stand again where the experiment starts; what they know stays
    m_movers         = {};
    m_lastDealt      = {};
    m_lastTaken      = {};
    m_refusalAge.fill(1000.0f);
    m_wasAlive       = true;
    m_sprintSpent    = false;
    m_enhanced       = false;
    m_enhancedSerial = 0;
    m_benchEffect    = 0;
    m_strength       = m_rpg.stat(m_player, Stat::PhysicalPower);
    say("experimentação reiniciada: manifestações encerradas, matéria em repouso, objetos no lugar, todos de pé e descansados (a progressão do personagem é mantida)");
}

// ---------------------------------------------------------------------------
// Damage
// ---------------------------------------------------------------------------
// Every hit of the game ends here: the RPG core decides what it does, and what
// it did is told (the target's record, the HUD's last hits, a message, a
// burst). The result is the authority; the telling may be lost.
rpg::DamageResult ArcanaGame::resolve(const rpg::DamageRequest& request, const Vec3& position, const Vec3& direction,
                                      std::string_view what) {
    rpg::DamageRequest asked = request;
    if (asked.guarded && asked.target == m_player) {
        asked.guardCostScale = factor(skill::Blade, Aspect::Sustain); // a practised guard costs less to hold; it stops the same
    }
    const rpg::DamageResult result = m_rpg.applyDamage(asked);
    if (result.status == DamageStatus::InvalidTarget || result.status == DamageStatus::InvalidRequest ||
        result.status == DamageStatus::Duplicate) {
        return result; // nothing happened that anybody should hear of
    }
    m_society.onDamage(request, result, position); // a blow between persons is a social fact (v0.6.5)
    const bool onPlayer    = request.target == m_player;
    const bool byPlayer    = request.instigator == m_player && !onPlayer;
    if (onPlayer && request.guarded && result.blocked > 0.0f) {
        // Defending with the blade is practice of the blade: what it stopped is the measure.
        practise(skill::Blade, PracticeStage::Result, result.blocked / std::max(m_config.practice.damageReference, 0.1f), 1.0f,
                 kActGuard | (request.hitKey & kActPayload), 0x100u | static_cast<u32>(request.cause), "golpe aparado");
    }
    TrainingTarget* target = targetOf(request.target);
    if (target != nullptr) {
        target->lastDamage = result.applied;
        target->lastStatus = result.status;
    }
    HitReport report{};
    report.amount      = result.applied;
    report.blocked     = result.blocked;
    report.type        = result.type;
    report.status      = result.status;
    report.cause       = request.cause;
    report.killed      = result.killed;
    report.guardBroken = result.guardBroken;
    report.age         = 0.0f;

    if (result.applied > 0.0f) {
        push(Feedback::Kind::Damage, position, direction, result.applied);
    }
    if (result.guardBroken) {
        push(Feedback::Kind::GuardBreak, position, direction, result.applied);
    }
    if (result.killed) {
        push(Feedback::Kind::Defeated, position, direction, result.applied);
    }

    const f32 maximum = m_rpg.resourceMax(request.target, Resource::Health);
    if (onPlayer) {
        if (result.status == DamageStatus::TargetDead) {
            return result;
        }
        report.who  = std::string(what);
        m_lastTaken = report;
        if (result.killed) {
            return result; // onPlayerDefeated() says it
        }
        if (request.guarded) {
            say(std::format("defesa contra {}: {:.0f} bloqueados por {:.0f} de stamina, {:.0f} de dano{}", what, result.blocked,
                            result.staminaSpent, result.applied,
                            result.guardBroken ? " — GUARDA ROMPIDA: faltou stamina" : ""));
        } else if (result.applied > 0.0f) {
            say(std::format("{}: {:.0f} de dano {} (vida {:.0f}/{:.0f})", what, result.applied, rpg::damageTypeName(result.type),
                            result.healthAfter, maximum));
        } else {
            say(std::format("{}: sem dano{}", what, result.status == DamageStatus::Immune ? " (imune)" : ""));
        }
        return result;
    }

    const std::string label = target != nullptr ? target->label : nameOf(request.target);
    if (byPlayer) {
        report.who  = label;
        m_lastDealt = report;
    }
    switch (result.status) {
        case DamageStatus::Applied: {
            std::string note;
            if (result.mitigated > 0.05f) {
                note = std::format(", resistiu a {:.0f}", result.mitigated);
            } else if (result.mitigated < -0.05f) {
                note = std::format(", vulnerável: +{:.0f}", -result.mitigated);
            }
            say(std::format("{}: {} tirou {:.0f} ({}{}) · vida {:.0f}/{:.0f}{}", label, what, result.applied,
                            rpg::damageTypeName(result.type), note, result.healthAfter, maximum,
                            result.killed ? " · DERROTADO" : ""));
            break;
        }
        case DamageStatus::Immune:
            say(std::format("{}: IMUNE a dano {} ({} não fez nada)", label, rpg::damageTypeName(result.type), what));
            break;
        case DamageStatus::NoDamage:
            say(std::format("{}: {} não causou dano", label, what));
            break;
        case DamageStatus::TargetDead:
            say(std::format("{}: já derrotado ({} só o empurra)", label, what));
            break;
        case DamageStatus::Duplicate:
        case DamageStatus::InvalidTarget:
        case DamageStatus::InvalidRequest:
            break;
    }
    return result;
}

// A body that struck a combatant in the last physics step. Physics lists the
// contact; here it becomes blunt damage, by one bounded rule, if the body was
// itself coming at the combatant. The same body does not hurt the same
// combatant again inside impactHitWindow (a crate pressed against a target,
// the four proxies of the character, the substeps of one arrival).
void ArcanaGame::resolveImpacts(const CharacterController& character) {
    (void)character;
    const std::span<const ContactImpact> impacts = m_world->impacts();
    if (impacts.empty()) {
        return;
    }
    const CombatRules& rules = m_config.rules;
    const auto struck = [&](CombatantHandle victim, BodyHandle striker, f32 strikerSpeed, const ContactImpact& impact,
                            const Vec3& travel) {
        if (!(strikerSpeed >= rules.impactMinStrikerSpeed)) {
            return; // the combatant walked into it, or it was barely moving
        }
        const f32 damage = rules.impact.fromEnergy(impact.energy());
        if (!(damage > 0.0f)) {
            return;
        }
        rpg::DamageRequest request{};
        request.target     = victim;
        request.instigator = moverOf(striker); // whoever threw or struck it, if anybody did lately
        request.origin     = request.instigator;
        request.cause      = rpg::DamageCause::Impact;
        request.hitKey     = kImpactKey | (striker.bits() & kKeyPayload);
        request.hitWindow  = rules.impactHitWindow;
        request.add(rpg::DamageType::Blunt, damage);
        if (victim == m_player) {
            // A raised blade facing what comes stops part of it, as with a cut.
            request.guarded = m_fighter.isGuarding() &&
                              Vec3::dot(-travel, m_aim.direction) >= std::cos(std::clamp(m_arcana.config().guardArc, 0.0f, math::kPi));
        }
        const RigidBody* body = m_world->getBody(striker);
        const rpg::DamageResult result = resolve(request, impact.point, travel,
                std::format("impacto de {:.0f} kg a {:.1f} m/s", body != nullptr ? body->mass : 0.0f, impact.closingSpeed));
        // What was thrown, struck or pushed and then hurt somebody: practice of what set it in motion.
        practiseHit(moverSkill(striker), request, result, kActImpact | (striker.bits() & kActPayload), 0x200u, "objeto lançado que feriu");
    };
    for (const ContactImpact& impact : impacts) {
        const CombatantHandle a = m_rpg.combatantOfBody(impact.bodyA);
        const CombatantHandle b = m_rpg.combatantOfBody(impact.bodyB);
        if (a == b) {
            continue; // nobody's, or two bodies of the same combatant
        }
        if (!a.isNull()) {
            struck(a, impact.bodyB, impact.approachB, impact, -impact.normal);
        }
        if (!b.isNull()) {
            struck(b, impact.bodyA, impact.approachA, impact, impact.normal);
        }
    }
}

// The player's own landing: the energy above what legs absorb, by the same rule.
void ArcanaGame::resolveFall(const CharacterController& character) {
    const CharacterEvents& events = character.events();
    const f32 safe                = std::max(m_config.rules.fallSafeSpeed, 0.0f);
    if (!events.landed || !(events.landingSpeed > safe)) {
        return;
    }
    const f32 speed  = events.landingSpeed;
    const f32 energy = 0.5f * character.config().mass * (speed * speed - safe * safe);
    const f32 damage = m_config.rules.impact.fromEnergy(energy);
    if (!(damage > 0.0f)) {
        return;
    }
    rpg::DamageRequest request{};
    request.target    = m_player;
    request.cause     = rpg::DamageCause::Fall;
    request.hitKey    = kFallKey; // one landing is one fall, however often its event is read
    request.hitWindow = 0.25f;
    request.add(rpg::DamageType::Blunt, damage);
    resolve(request, character.position(), -character.up(), std::format("queda a {:.1f} m/s", speed));
}

// What the energy slashes reached in this tick's ArcanaWorld::update.
void ArcanaGame::resolveSlashContacts() {
    for (const SlashContact& contact : m_arcana.slashContacts()) {
        const CombatantHandle instigator = m_rpg.findByActor(contact.owner);
        const CombatantHandle origin     = m_rpg.findByActor(contact.source);
        const char* const what           = contact.reflections > 0u ? "corte refletido" : "corte de energia";
        // A cut sent back is the artifact's doing, not the caster's art.
        const bool discharged = contact.serial != 0u &&
                                std::find(m_dischargeSerials.begin(), m_dischargeSerials.end(), contact.serial) != m_dischargeSerials.end();
        const progression::DefId practised = (contact.reflections > 0u || discharged) ? skill::Artifacts : skill::EnergySlash;
        rpg::DamageRequest request{};
        request.instigator  = instigator; // the reflector answers for a reflected cut
        request.origin      = origin;     // and it still names who cast it
        request.cause       = rpg::DamageCause::Manifestation;
        request.scale       = contact.intensity;
        request.reflections = contact.reflections;
        request.hitKey      = kSlashKey | contact.serial;
        request.hitWindow   = kBlowWindow;
        request.add(rpg::DamageType::Arcane, m_config.rules.slashDamage);

        if (contact.kind == SlashContactKind::Body) {
            TrainingTarget* target = targetOf(contact.body);
            if (target != nullptr) {
                ++target->hits;
                target->lastImpulse = contact.impulse > 0.0f ? contact.impulse
                                                             : m_arcana.config().slashBodyImpulse; // nominal, per unit of intensity
                target->sinceHit    = 0.0f;
                target->lastBy      = what;
            }
            request.target = m_rpg.combatantOfBody(contact.body);
            if (request.target.isNull()) {
                // A plain body: pushed, not hurt. It now moves on the caster's account.
                if (target != nullptr) {
                    say(std::format("{}: {} ({} golpes)", target->name, target->lastBy, target->hits));
                }
                noteMover(contact.body, instigator, practised);
                if (instigator == m_player && !m_player.isNull()) {
                    // No health to take: a body pushed is a result, a wall struck is not.
                    const bool pushed = contact.impulse > 0.0f;
                    practise(practised, pushed ? PracticeStage::Result : PracticeStage::Execution,
                             pushed ? m_config.practice.objectEffort : 1.0f, pushed ? m_config.practice.objectChallenge : 0.0f,
                             kActManifestation | contact.serial, 0x300u, pushed ? "corte que empurrou um objeto" : "corte em rocha nua");
                }
                continue;
            }
            const rpg::DamageResult result = resolve(request, contact.point, contact.direction, what);
            practiseHit(practised, request, result, kActManifestation | contact.serial, 0x301u,
                        contact.reflections > 0u ? "corte refletido que feriu" : "corte que feriu");
        } else {
            request.target  = m_rpg.findByActor(contact.character);
            request.guarded = contact.kind == SlashContactKind::Parried;
            resolve(request, contact.point, contact.direction, std::format("{} de {}", what, nameOf(origin)));
        }
    }
}

// What the elemental bolts reached in this tick's ArcanaWorld::update: counted
// and told. No damage is decided here. What the bolt carried went into matter
// and comes back, if it hurt anybody, through resolveElements().
void ArcanaGame::resolveElementContacts() {
    for (const ElementContact& contact : m_arcana.elementContacts()) {
        const CombatantHandle instigator = m_rpg.findByActor(contact.owner);
        const std::string what = std::string(boltName(contact.element)) + (contact.reflections > 0u ? " refletido" : "");
        if (contact.element != Element::Lightning) { // a pulse shows itself as arcs
            push(contact.element == Element::Fire ? Feedback::Kind::Flame
                 : contact.element == Element::Frost ? Feedback::Kind::Frost : Feedback::Kind::Splash,
                 contact.point, contact.direction, contact.intensity);
        }
        if (contact.kind != SlashContactKind::Body) {
            say(std::format("{} de {} atingiu você", what, nameOf(m_rpg.findByActor(contact.source))));
            continue;
        }
        if (contact.owner == m_playerCaster) {
            practiseBolt(contact); // what it reached decides what it was worth
        }
        TrainingTarget* target = targetOf(contact.body);
        if (target == nullptr) {
            target = targetOf(m_rpg.combatantOfBody(contact.body));
        }
        if (target != nullptr) {
            ++target->hits;
            target->lastImpulse = 0.0f;
            target->sinceHit    = 0.0f;
            target->lastBy      = what;
            if (target->combatant.isNull()) {
                say(std::format("{}: {} ({} golpes)", target->name, target->lastBy, target->hits));
            }
        }
        if (contact.element == Element::Water) {
            noteMover(contact.body, instigator, contact.reflections > 0u ? skill::Artifacts : skill::Water); // it was pushed: it now moves on the caster's account
        }
    }
}

// What matter did to the combatants in this tick's ElementWorld::update. Two
// lists, both authoritative: how long each one's matter spent how far past a
// temperature, and how much charge reached it. Each entry becomes one request
// to the RPG core, with the identity Elements gave it; resistance, immunity
// and death are decided there. A body may conduct charge it is immune to, and
// be heated by a fire it resists: those are different questions.
void ArcanaGame::resolveElements() {
    const CombatRules& rules              = m_config.rules;
    const elements::ElementConfig& matter = m_elements.config();
    for (const elements::ThermalExposure& exposure : m_elements.exposures()) {
        const elements::ElementObject* object = m_elements.get(exposure.object);
        if (object == nullptr || object->actor == 0u) {
            continue;
        }
        const CombatantHandle victim = m_rpg.findByActor(object->actor);
        if (victim.isNull()) {
            continue;
        }
        const bool heat = exposure.kind == elements::ExposureKind::Heat;
        rpg::DamageRequest request{};
        request.target     = victim;
        request.instigator = m_rpg.findByActor(exposure.by.owner);  // whoever answers for the source, or lit the fire
        request.origin     = m_rpg.findByActor(exposure.by.origin);
        request.cause      = rpg::DamageCause::Exposure;
        request.hitKey     = kExposureKey | (heat ? 0ull : kColdBit) | ((static_cast<u64>(object->actor) & 0x07FFFFFFull) << 32u) | exposure.pulse;
        request.hitWindow  = 2.0f * std::max(matter.exposureInterval, 0.01f);
        request.add(heat ? rpg::DamageType::Fire : rpg::DamageType::Frost,
                    exposure.dose * std::max(heat ? rules.heatDamagePerDegreeSecond : rules.coldDamagePerDegreeSecond, 0.0f));
        const rpg::DamageResult result = resolve(request, object->position, Vec3::up(),
                                                 heat ? (exposure.burning ? "fogo no próprio corpo" : "calor") : "frio");
        // Heat or cold of something the player cast or lit is practice of that
        // element; of something it only sent back, of the artifact. One victim
        // is one action: a fire that burns on does not pay for ever.
        practiseHit(exposure.by.origin == m_playerCaster ? (heat ? skill::Fire : skill::Frost) : skill::Artifacts, request, result,
                    kActVictim | (static_cast<u64>(object->actor) << 8u) | (heat ? 1u : 2u), heat ? 0x501u : 0x502u,
                    heat ? "calor que feriu" : "frio que feriu");
        if (!heat && result.status != DamageStatus::Duplicate && m_rpg.isAlive(victim)) {
            // Cold slows, more the colder: an effect that lasts while the cold does.
            rpg::EffectDesc chill{};
            chill.target    = victim;
            chill.source    = request.instigator;
            chill.group     = kChillGroup;
            chill.stat      = Stat::MoveSpeed;
            chill.op        = rpg::ModifierOp::Percent;
            chill.rule      = rpg::StackRule::Replace;
            chill.magnitude = -std::clamp(rules.chillSlow, 0.0f, 0.9f) *
                              std::clamp((matter.chillThreshold - exposure.temperature) / std::max(rules.chillFullDepth, 1.0f), 0.2f, 1.0f);
            chill.duration  = 4.0f * std::max(matter.exposureInterval, 0.01f);
            m_rpg.addEffect(chill);
        }
    }
    for (const elements::ElectricHit& hit : m_elements.electricHits()) {
        const elements::ElementObject* object = m_elements.get(hit.object);
        if (object == nullptr || object->actor == 0u) {
            continue; // a block of metal, a puddle: charge went through it, nobody was hurt
        }
        const CombatantHandle victim = m_rpg.findByActor(object->actor);
        if (victim.isNull()) {
            continue;
        }
        rpg::DamageRequest request{};
        request.target     = victim;
        request.instigator = m_rpg.findByActor(hit.by.owner);
        request.origin     = m_rpg.findByActor(hit.by.origin);
        request.cause      = rpg::DamageCause::Discharge;
        request.hitKey     = kPulseKey | hit.pulse; // one pulse, one damage per combatant
        request.hitWindow  = 1.0f;
        request.add(rpg::DamageType::Electric, hit.level * std::max(rules.electricDamagePerCharge, 0.0f));
        const Vec3 along = hit.point - hit.from;
        const rpg::DamageResult result = resolve(request, hit.point, along.lengthSquared() > 1.0e-6f ? along.normalized() : Vec3::up(),
                                                 hit.hop == 0u ? "raio" : "descarga conduzida");
        practiseHit(hit.by.origin == m_playerCaster ? skill::Lightning : skill::Artifacts, request, result,
                    kActVictim | (static_cast<u64>(object->actor) << 8u) | 3u, hit.hop == 0u ? 0x503u : 0x513u,
                    hit.hop == 0u ? "raio que feriu" : "descarga conduzida que feriu");
        if (result.applied > 0.0f && m_rpg.isAlive(victim)) {
            rpg::EffectDesc shock{};
            shock.target    = victim;
            shock.source    = request.instigator;
            shock.group     = kShockGroup;
            shock.stat      = Stat::MoveSpeed;
            shock.op        = rpg::ModifierOp::Percent;
            shock.rule      = rpg::StackRule::Replace;
            shock.magnitude = -std::clamp(rules.shockSlow, 0.0f, 0.9f);
            shock.duration  = std::max(rules.shockSeconds, 0.05f);
            m_rpg.addEffect(shock);
        }
    }
}

// Messages and bursts for what matter did. Presentation only: Elements' list
// is bounded and drops what does not fit. What happens out of the player's
// reach is not told (the water of the Elements bench freezing while the
// player is at the tavern is not news).
void ArcanaGame::readElementEvents() {
    constexpr f32 kHeard = 20.0f;
    for (const elements::ElementEvent& event : m_elements.events()) {
        const bool heard = (event.position - m_aim.eye).lengthSquared() < kHeard * kHeard;
        const auto say   = [&](std::string text) {
            if (heard) this->say(std::move(text));
        };
        switch (event.type) {
            case elements::ElementEvent::Type::Ignited:
                push(Feedback::Kind::Flame, event.position, Vec3::up(), event.magnitude);
                say("pegou fogo: combustão comum, que continua sem a magia que a começou");
                break;
            case elements::ElementEvent::Type::Extinguished:
                push(Feedback::Kind::Smoke, event.position, Vec3::up(), event.magnitude);
                say("um fogo se apagou (resfriado, molhado ou soprado)");
                break;
            case elements::ElementEvent::Type::BurntOut:
                push(Feedback::Kind::Smoke, event.position, Vec3::up(), event.magnitude);
                say("um fogo consumiu todo o seu combustível");
                break;
            case elements::ElementEvent::Type::Froze:
                push(Feedback::Kind::Frost, event.position, Vec3::up(), event.magnitude);
                say("a água congelou: uma superfície de gelo, escorregadia");
                break;
            case elements::ElementEvent::Type::Thawed:
                push(Feedback::Kind::Splash, event.position, Vec3::up(), event.magnitude);
                say("o gelo derreteu: a água continua no chão");
                break;
            case elements::ElementEvent::Type::Melted:
                push(Feedback::Kind::Splash, event.position, Vec3::up(), event.magnitude);
                say("um bloco de gelo derreteu por inteiro");
                break;
            case elements::ElementEvent::Type::Splash:
                push(Feedback::Kind::Splash, event.position, Vec3::up(), event.magnitude);
                break;
            case elements::ElementEvent::Type::Steam:
                break;
            case elements::ElementEvent::Type::Arc:
                push(Feedback::Kind::Arc, event.position, event.other - event.position, event.magnitude);
                break;
        }
    }
    m_elements.clearEvents();
}

// Death ends what its bearer was sustaining, and only that: a field already
// cast and a cut already in flight go on without their caster.
void ArcanaGame::onPlayerDefeated() {
    m_fighter.reset();
    m_dodgeWait  = 0.0f; // v0.6.7D: no dodge waiting, no attack held for the end of one
    m_heldAttack = combat::AttackKind::None;
    m_arcana.end(m_hold, EndReason::Released, m_playerCaster);
    m_hold = {};
    m_arcana.endAll(m_playerCaster, ManifestationKind::Enhancement, EndReason::Released);
    m_arcana.endAll(m_playerCaster, ManifestationKind::GravityShift, EndReason::Released); // v0.6.7C: sustained, so it ends too
    m_shiftSeen = false;
    syncEnhancement();
    m_sprintSpent = false;
    say(std::format("VOCÊ FOI DERROTADO ({}) — reinicie a experimentação no laboratório",
                    m_lastTaken.who.empty() ? std::string("causa desconhecida") : m_lastTaken.who));
}

// ---------------------------------------------------------------------------
// Test bench
// ---------------------------------------------------------------------------
void ArcanaGame::benchCommands(const PlayerCommands& commands) {
    const CombatRules& rules = m_config.rules;
    if (commands.benchNextBuild) {
        m_build = static_cast<Build>((static_cast<u32>(m_build) + 1u) % kBuildCount);
        applyBuild();
        const rpg::Combatant& c = *m_rpg.get(m_player);
        say(std::format("bancada: atributos '{}' — Força {:.0f}, Vigor {:.0f}, Constituição {:.0f}, Inteligência {:.0f}, Vontade {:.0f}",
                        buildName(m_build), c.stat(Stat::Strength), c.stat(Stat::Vigor), c.stat(Stat::Constitution),
                        c.stat(Stat::Intelligence), c.stat(Stat::Will)));
    }
    if (commands.benchNextProfile) {
        setProfile(m_profile == Profile::Restored ? Profile::Bench
                                                  : static_cast<Profile>((static_cast<u32>(m_profile) + 1u) % kProfileCount));
    }
    if (commands.benchHeal) {
        const f32 given = m_rpg.restore(m_player, Resource::Health, rules.benchHealAmount);
        say(isDefeated() ? std::string("bancada: os derrotados não são curados (reinicie a experimentação no laboratório)")
                         : std::format("bancada: cura de {:.0f} (vida {:.0f}/{:.0f})", given, m_rpg.resource(m_player, Resource::Health),
                                       m_rpg.resourceMax(m_player, Resource::Health)));
    }
    if (commands.benchRestore) {
        for (const Resource r : {Resource::Health, Resource::Mana, Resource::Stamina}) {
            m_rpg.restore(m_player, r, 1.0e9f);
        }
        say(isDefeated() ? std::string("bancada: os derrotados não se recuperam (reinicie a experimentação no laboratório)")
                         : std::string("bancada: vida, mana e stamina restauradas"));
    }
    if (commands.benchDrain) {
        m_rpg.drain(m_player, Resource::Mana, 1.0e9f);
        m_rpg.drain(m_player, Resource::Stamina, 1.0e9f);
        say("bancada: mana e stamina esgotadas");
    }
    if (commands.benchNextEmitterMode) {
        m_emitterMode = static_cast<EmitterMode>((static_cast<u32>(m_emitterMode) + 1u) % kEmitterModeCount);
        say(std::format("bancada: os emissores agora disparam {}", emitterModeName(m_emitterMode)));
    }
    if (commands.benchNextEffect) {
        const u32 index           = m_benchEffect % kBenchEffectCount;
        const BenchEffect& chosen = kBenchEffects[index];
        rpg::EffectDesc effect{};
        effect.target    = m_player;
        effect.source    = m_player;
        effect.group     = kBenchGroupBase + index;
        effect.stat      = chosen.stat;
        effect.op        = chosen.op;
        effect.rule      = rpg::StackRule::Refresh; // the same one again starts its time over
        effect.flags     = rpg::kEffectMagical;     // the nullifying sword removes it
        effect.magnitude = chosen.magnitude;
        effect.duration  = rules.benchEffectDuration;
        if (!m_rpg.addEffect(effect).isNull()) {
            ++m_benchEffect;
            say(std::format("bancada: efeito temporário '{}' por {:.0f} s", chosen.name, effect.duration));
        } else {
            say("bancada: efeito recusado (derrotado)");
        }
    }
}

// ---------------------------------------------------------------------------
// Selection and casting
// ---------------------------------------------------------------------------
BodyHandle ArcanaGame::pickTelekinesisTarget(const AimFrame& aim, const CharacterController& character) const {
    const f32 range      = m_arcana.config().telekinesisRange;
    const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, range, character.queryFilter());
    if (hit.hit) {
        const RigidBody* body = m_world->getBody(hit.body);
        if (body != nullptr && body->hasFiniteMass()) {
            return hit.body;
        }
    }
    // Nothing movable exactly under the crosshair: the first dynamic body the
    // line of sight nearly touches, no farther than what the line itself reaches.
    const f32 reach         = hit.hit ? hit.distance : range;
    const ShapeCastHit near = m_world->sphereCast(aim.eye, m_config.aimAssistRadius, aim.direction, reach,
                                                  character.queryFilter(kQueryDynamic));
    return near.hit ? near.body : BodyHandle{};
}

Vec3 ArcanaGame::fieldCenter(const AimFrame& aim, const CharacterController& character) const {
    // On the ground the crosshair is on (props do not hide it), or a few
    // metres ahead when aiming at the sky.
    const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, m_config.fieldReach, character.queryFilter(kQueryStatic));
    const Vec3 point     = hit.hit ? hit.point : aim.eye + aim.direction * 10.0f;
    f32 lift             = 1.0f;
    if (m_variant == FieldVariant::Attract) {
        lift = 1.8f; // what it pulls gathers in the air
    } else if (m_variant == FieldVariant::Repel) {
        lift = 0.3f;
    }
    return point + aim.up * lift;
}

bool ArcanaGame::fieldPreview(Vec3& center, f32& radius) const noexcept {
    center = m_fieldPreview;
    radius = m_ability == Ability::Singularity ? m_config.singularityRadius
           : m_ability == Ability::AnchoredZone ? m_arcana.config().zoneRadius : m_config.fieldRadius;
    return m_ability == Ability::GravityField || m_ability == Ability::Singularity || m_ability == Ability::AnchoredZone;
}

// Casting is a transaction: the cast is checked as affordable, then made, and
// paid for only if a manifestation exists. Nothing between the check and the
// payment spends mana (one thread, one tick), so the payment cannot fail; a
// cast that was refused, for any reason, costs nothing.
void ArcanaGame::castSelected(const AimFrame& aim, CharacterController& character) {
    const CombatRules& rules = m_config.rules;
    // Knowing is the first question (letting go of what is held asks none).
    if (!(m_ability == Ability::Telekinesis && isHolding()) && !mayUse(m_ability)) {
        return;
    }
    switch (m_ability) {
        case Ability::Telekinesis: {
            if (isHolding()) {
                const BodyHandle held = m_arcana.get(m_hold)->target;
                m_arcana.end(m_hold, EndReason::Released, m_playerCaster);
                m_hold = {};
                noteMover(held, m_player, skill::Telekinesis); // let go while moving, it is still the player's doing
                say("telecinese: objeto solto");
                return;
            }
            const BodyHandle target = pickTelekinesisTarget(aim, character);
            const RigidBody* body   = m_world->getBody(target);
            if (body == nullptr) {
                say("telecinese: nenhum objeto que se mova na mira");
                return;
            }
            if (!canPay(Resource::Mana, rules.telekinesisMana)) {
                refuse(Resource::Mana, std::format("mana insuficiente para a telecinese ({:.0f} de {:.0f})",
                                                   m_rpg.resource(m_player, Resource::Mana), rules.telekinesisMana));
                return;
            }
            const f32 distance = std::clamp((body->position - aim.eye).length(), m_config.holdMinDistance, m_config.holdMaxDistance);
            TelekinesisDesc desc{};
            desc.target    = target;
            desc.anchor    = aim.eye;
            desc.holdPoint = aim.eye + aim.direction * distance;
            desc.intensity = castIntensity(Ability::Telekinesis); // the attribute and the proficiency, composed once
            const ManifestationHandle link = m_arcana.castTelekinesis(m_playerCaster, desc);
            if (link.isNull()) {
                say("telecinese: fora de alcance");
                return;
            }
            m_rpg.spend(m_player, Resource::Mana, rules.telekinesisMana);
            m_hold         = link;
            m_holdDistance = distance;
            m_holdLocal    = (aim.heading().conjugate() * body->rotation).normalized();
            m_holdManual   = Quat::identity();
            const f32 liftable = m_arcana.config().telekinesisMaxForce * desc.intensity / std::max(m_world->config().gravity.length(), 0.1f);
            say(body->mass > liftable
                    ? std::format("telecinese: {:.0f} kg, pesado demais para erguer (arrasta)", body->mass)
                    : std::format("telecinese: segurando {:.0f} kg", body->mass));
            return;
        }
        case Ability::GravityField: {
            const f32 cost = abilityCost(Ability::GravityField);
            if (!canPay(Resource::Mana, cost)) {
                refuse(Resource::Mana, std::format("mana insuficiente para o campo gravitacional ({:.0f} de {:.0f})",
                                                   m_rpg.resource(m_player, Resource::Mana), cost));
                return;
            }
            GravityFieldDesc desc{};
            desc.center   = fieldCenter(aim, character);
            desc.radius   = m_config.fieldRadius;
            desc.duration = abilityDuration(Ability::GravityField); // same query as the UI
            switch (m_variant) {
                case FieldVariant::Light:      desc.scale = m_config.lightScale; break;
                case FieldVariant::Heavy:      desc.scale = m_config.heavyScale; break;
                case FieldVariant::Weightless: desc.scale = 0.0f; break;
                case FieldVariant::Inverted:   desc.scale = m_config.invertedScale; break;
                case FieldVariant::Sideways: {
                    const Vec3 level = aim.direction - aim.up * Vec3::dot(aim.direction, aim.up);
                    desc.direction   = level.lengthSquared() > 1.0e-4f ? level.normalized() : Vec3{0.0f, 0.0f, 1.0f};
                    break;
                }
                case FieldVariant::Attract:
                    desc.mode     = GravityFieldMode::Attract;
                    desc.strength = m_config.attractStrength;
                    break;
                case FieldVariant::Repel:
                    desc.mode     = GravityFieldMode::Repel;
                    desc.strength = m_config.repelStrength;
                    break;
            }
            const ManifestationHandle field = m_arcana.castGravityField(m_playerCaster, desc);
            if (!field.isNull()) {
                m_rpg.spend(m_player, Resource::Mana, cost);
                practise(skill::Gravity, PracticeStage::Attempt, 1.0f, 0.0f, kActManifestation | m_arcana.get(field)->serial, 0x90Eu,
                         "campo criado: resultado ainda por vir");
                // What it does to what is inside it is read as practice while it lasts.
                watchField(field, desc.mode == GravityFieldMode::Directional
                                      ? (m_variant == FieldVariant::Sideways ? 1.4f : std::clamp(std::fabs(desc.scale - 1.0f), 0.5f, 2.0f))
                                      : std::clamp(desc.strength / 9.81f, 0.5f, 2.5f));
                say(std::format("campo de {} criado ({:.0f} s, raio {:.0f} m) por {:.0f} de mana", fieldVariantName(m_variant),
                                desc.duration, desc.radius, cost));
            }
            return;
        }
        case Ability::EnergySlash:
            return; // released by the sword: see updateSword
        case Ability::Singularity:
            castSingularity(aim, character);
            return;
        case Ability::Reorientation:
            castReorientation(aim, character);
            return;
        case Ability::AnchoredZone:
            castAnchoredZone(aim);
            return;
        case Ability::Fire:
        case Ability::Frost:
        case Ability::Lightning:
        case Ability::Water:
        case Ability::Wind:
            castElement(aim);
            return;
        case Ability::Enhancement: {
            const f32 cost = abilityCost(Ability::Enhancement);
            if (!canPay(Resource::Mana, cost)) {
                refuse(Resource::Mana, std::format("mana insuficiente para o aprimoramento ({:.0f} de {:.0f})",
                                                   m_rpg.resource(m_player, Resource::Mana), cost));
                return;
            }
            // Practice makes it last, not hit harder: its scales are what they were.
            EnhancementDesc desc = m_config.enhancement;
            desc.duration        = abilityDuration(Ability::Enhancement);
            if (!m_arcana.castEnhancement(m_playerCaster, desc).isNull()) {
                m_rpg.spend(m_player, Resource::Mana, cost);
                say(std::format("aprimoramento físico por {:.0f} s: velocidade x{:.2f}, salto x{:.2f}, golpes x{:.2f}", desc.duration,
                                desc.speedScale, desc.jumpScale, desc.strengthScale));
            }
            return;
        }
    }
}

// The elemental abilities: a bolt that carries its element to what it
// strikes, or a gust. Their intensity is the caster's ArcanePower, folded in
// here once: what the manifestation then does to matter, and what matter does
// to health, is not scaled by it again.
void ArcanaGame::castElement(const AimFrame& aim) {
    const f32 power = castIntensity(m_ability); // ArcanePower and the element's proficiency, composed once
    const f32 cost  = abilityCost(m_ability);
    if (!canPay(Resource::Mana, cost)) {
        refuse(Resource::Mana, std::format("mana insuficiente para {} ({:.0f} de {:.0f})", abilityName(m_ability),
                                           m_rpg.resource(m_player, Resource::Mana), cost));
        return;
    }
    ManifestationHandle cast{};
    if (m_ability == Ability::Wind) {
        WindGustDesc gust{};
        gust.origin    = aim.eye + aim.direction * 0.5f - aim.up * 0.35f;
        gust.direction = aim.direction;
        gust.intensity = power;
        cast           = m_arcana.castWindGust(m_playerCaster, gust);
    } else {
        // It leaves from the hand, a little below the eye, towards what the
        // crosshair is on: a bolt aimed at a spot on the ground lands on that
        // spot, not short of it by the height of the hand.
        QueryFilter sight{};
        sight.maskBits       = ~kCharacterCollisionCategory;
        const f32 range      = m_arcana.config().boltRange;
        const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, range, sight);
        ElementBoltDesc bolt{};
        bolt.element   = elementOf(m_ability);
        bolt.origin    = aim.eye + aim.direction * 0.9f - aim.up * 0.15f;
        const Vec3 to  = (hit.hit ? hit.point : aim.eye + aim.direction * range) - bolt.origin;
        bolt.direction = (hit.hit && hit.distance > 1.5f && to.lengthSquared() > 1.0e-4f) ? to.normalized() : aim.direction;
        bolt.intensity = power;
        cast           = m_arcana.castElementBolt(m_playerCaster, bolt);
    }
    if (cast.isNull()) {
        say(std::format("{}: não conjurado", abilityName(m_ability)));
        return; // refused: no mana is taken
    }
    m_rpg.spend(m_player, Resource::Mana, cost);
    // Accepted and paid for: an attempt. Whether it was practice is decided by what it reaches.
    practise(skillOf(m_ability), PracticeStage::Attempt, 1.0f, 0.0f, kActManifestation | m_arcana.get(cast)->serial, 0x40Fu,
             "conjuração aceita: resultado ainda por vir");
    if (const Manifestation* gust = m_ability == Ability::Wind ? m_arcana.get(cast) : nullptr) {
        // A gust is worth what stands in its column: moving air that moves nothing is not practice.
        QueryFilter movable{};
        movable.bodyTypes = kQueryDynamic;
        m_queryScratch.clear();
        m_world->overlapCapsule(Capsule{gust->origin, gust->origin + gust->direction * gust->range, gust->radius}, m_queryScratch, movable);
        f32 mass   = 0.0f;
        u32 bodies = 0;
        for (const BodyHandle handle : m_queryScratch) {
            const RigidBody* body = m_world->getBody(handle);
            if (body != nullptr && body->hasFiniteMass()) {
                mass += std::min(body->mass, 500.0f);
                ++bodies;
            }
        }
        const PracticeRules& how = m_config.practice;
        if (bodies > 0u) {
            practise(skill::Wind, PracticeStage::Result, std::min(how.windEffortPerBody * static_cast<f32>(bodies), 2.0f),
                     std::clamp(mass / std::max(how.windChallengeMass, 1.0f), 0.0f, 1.25f), kActManifestation | gust->serial,
                     0xA00u | std::min(bodies, 7u), "corpos sob a rajada");
        } else {
            practise(skill::Wind, PracticeStage::Execution, 1.0f, 0.0f, kActManifestation | gust->serial, 0xA0Fu, "rajada no vazio");
        }
    }
    say(m_ability == Ability::Wind
            ? std::format("vento: rajada de {:.0f} m/s por {:.0f} de mana", m_arcana.get(cast)->speed, cost)
            : std::format("{}: {} lançado por {:.0f} de mana (intensidade {:.2f})", abilityName(m_ability), boltName(elementOf(m_ability)),
                          cost, power));
}

void ArcanaGame::endSelected() {
    switch (m_ability) {
        case Ability::Telekinesis:
            if (const Manifestation* held = m_arcana.get(m_hold)) {
                const BodyHandle body = held->target;
                m_arcana.end(m_hold, EndReason::Released, m_playerCaster);
                noteMover(body, m_player, skill::Telekinesis);
                say("telecinese: objeto solto");
            }
            m_hold = {};
            return;
        case Ability::Singularity:
        case Ability::GravityField: {
            const u32 ended = m_arcana.endAll(m_playerCaster, ManifestationKind::GravityField, EndReason::Released);
            say(ended > 0u ? std::format("{} campo(s) gravitacional(is) encerrado(s)", ended) : std::string("nenhum campo seu ativo"));
            return;
        }
        case Ability::EnergySlash:
            m_arcana.endAll(m_playerCaster, ManifestationKind::EnergySlash, EndReason::Released);
            return;
        case Ability::Enhancement:
            if (m_arcana.endAll(m_playerCaster, ManifestationKind::Enhancement, EndReason::Released) > 0u) {
                say("aprimoramento encerrado");
            }
            return;
        case Ability::Reorientation:
            if (!endReorientation()) {
                say("nenhuma reorientação sua ativa");
            }
            return;
        case Ability::Fire:
        case Ability::Frost:
        case Ability::Lightning:
        case Ability::Water:
        case Ability::AnchoredZone:
        case Ability::Wind: {
            // What is magic ends. What it did to matter is not undone: a fire
            // goes on burning, water stays, what was pushed keeps moving.
            const u32 ended = m_arcana.endAll(m_playerCaster, ManifestationKind::ElementBolt, EndReason::Released) +
                              m_arcana.endAll(m_playerCaster, ManifestationKind::ElementZone, EndReason::Released) +
                              m_arcana.endAll(m_playerCaster, ManifestationKind::WindGust, EndReason::Released);
            say(ended > 0u ? std::format("{} manifestação(ões) elemental(is) encerrada(s): o que já fizeram à matéria continua", ended)
                           : std::string("nenhuma manifestação elemental sua ativa"));
            return;
        }
    }
}

void ArcanaGame::updateHold(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, f32 dt) {
    if (!isHolding()) {
        return;
    }
    if (std::isfinite(commands.distanceDelta)) {
        m_holdDistance = std::clamp(m_holdDistance + commands.distanceDelta, m_config.holdMinDistance, m_config.holdMaxDistance);
    }
    const f32 yawStep   = std::clamp(commands.rotateYaw, -1.0f, 1.0f) * m_config.rotateSpeed * dt;
    const f32 pitchStep = std::clamp(commands.rotatePitch, -1.0f, 1.0f) * m_config.rotateSpeed * dt;
    if (yawStep != 0.0f || pitchStep != 0.0f) {
        m_holdManual = (Quat::fromAxisAngle(Vec3::unitY(), yawStep) * Quat::fromAxisAngle(Vec3::unitX(), pitchStep) * m_holdManual).normalized();
    }
    // The body keeps the facing it had towards the player when taken, plus
    // what the player turned it by; the hold point is the aim at the distance.
    const Quat view = aim.heading(); // the body turns with the view's frame too: on a wall it is held as on a floor
    m_arcana.setTelekinesisHold(m_hold, aim.eye, aim.eye + aim.direction * m_holdDistance, view * m_holdManual * m_holdLocal,
                                character.velocity());
}

// Holding costs mana for as long as it lasts, more the harder the hold works
// (the force asked of it over the force it has). When the mana for a tick is
// not all there the hold ends, and what it held is a body like any other.
void ArcanaGame::sustainHold(f32 dt) {
    const Manifestation* held = m_arcana.get(m_hold);
    if (held == nullptr) {
        return;
    }
    const f32 load = std::isfinite(held->load) ? std::clamp(held->load, 0.f, 1.f) : 1.f;
    const f32 need = holdManaPerSecond(load) * dt;
    const f32 paid           = m_rpg.drain(m_player, Resource::Mana, need);
    if (paid < need * 0.999f) {
        const BodyHandle body = held->target;
        m_arcana.end(m_hold, EndReason::Exhausted, m_playerCaster);
        m_hold = {};
        noteMover(body, m_player, skill::Telekinesis);
        refuse(Resource::Mana, "mana esgotada: a telecinese cedeu e o objeto foi solto");
        return;
    }
    // Holding is practice in proportion to the work of it: the load is both
    // the effort of this tick and how hard it is for this character. The
    // whole hold is one action, so keeping a thing in the air for an hour is
    // worth what one hold is worth.
    if (const RigidBody* body = m_world->getBody(held->target)) {
        const u32 massClass = static_cast<u32>(std::lround(2.0f * std::log2(std::max(body->mass, 1.0f)))); // half octaves of mass
        practise(skill::Telekinesis, PracticeStage::Result, load * std::max(m_config.practice.telekinesisEffortPerSecond, 0.0f) * dt, load,
                 kActManifestation | held->serial, massClass, "peso sustentado");
    }
}

// Gravitational reorientation (v0.6.7C). The surface is whatever stands
// still (or is moved by a mechanism) under the crosshair within reach; the
// player's gravity goes to it, against its normal. Like every cast it is a
// transaction: nothing is paid for a cast that is refused. What the gravity
// then does to the player is the controller's business, not the spell's.
void ArcanaGame::castReorientation(const AimFrame& aim, const CharacterController& character) {
    const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, std::max(m_config.reorientReach, 0.0f),
                                            character.queryFilter(kQueryStatic | kQueryKinematic));
    if (!hit.hit || !isFinite(hit.normal) || hit.normal.lengthSquared() < 0.5f) {
        say(std::format("reorientação: nenhuma superfície firme na mira (até {:.0f} m)", m_config.reorientReach));
        return;
    }
    const Vec3 down = hit.normal.normalized() * -1.0f;
    const Vec3 felt = character.gravity();
    if (!character.isWeightless() && felt.lengthSquared() > 1.0e-6f && Vec3::dot(felt.normalized(), down) > 0.9995f) {
        say("reorientação: essa superfície já é o seu chão");
        return;
    }
    const f32 cost = abilityCost(Ability::Reorientation);
    if (!canPay(Resource::Mana, cost)) {
        refuse(Resource::Mana, std::format("mana insuficiente para a reorientação ({:.0f} de {:.0f})",
                                           m_rpg.resource(m_player, Resource::Mana), cost));
        return;
    }
    GravityShiftDesc desc{};
    desc.direction = down;
    desc.scale     = m_config.reorientScale;
    desc.duration  = abilityDuration(Ability::Reorientation);
    desc.anchor    = hit.point;
    const ManifestationHandle shift = m_arcana.castGravityShift(m_playerCaster, desc);
    if (shift.isNull()) {
        say("reorientação: não foi possível conjurar");
        return;
    }
    m_rpg.spend(m_player, Resource::Mana, cost);
    m_shiftSerial = m_arcana.get(shift)->serial;
    m_shiftSeen   = true;
    m_shiftStood  = false;
    practise(skill::Gravity, PracticeStage::Attempt, 1.0f, 0.0f, kActManifestation | m_shiftSerial, 0x5F7u,
             "gravidade reorientada: resultado ainda por vir");
    say(desc.duration > 0.0f
            ? std::format("gravidade reorientada para a superfície a {:.1f} m por {:.0f} de mana ({:.0f} s, {:.1f} mana/s)", hit.distance, cost,
                          desc.duration, reorientManaPerSecond())
            : std::format("gravidade reorientada para a superfície a {:.1f} m por {:.0f} de mana ({:.1f} mana/s)", hit.distance, cost,
                          reorientManaPerSecond()));
}

f32 ArcanaGame::reorientManaPerSecond() const noexcept {
    return std::max(m_config.rules.reorientManaPerSecond, 0.0f) * m_rpg.stat(m_player, Stat::SustainCost) *
           factor(skill::Gravity, Aspect::Sustain);
}

bool ArcanaGame::endReorientation() {
    if (m_arcana.endAll(m_playerCaster, ManifestationKind::GravityShift, EndReason::Released) == 0u) {
        return false;
    }
    m_shiftSeen = false;
    say("reorientação encerrada: a gravidade que resta é a sua de novo");
    return true;
}

// Keeping one's own gravity turned costs mana for as long as it lasts. When
// the mana for a tick is not all there it ends, and the player has the
// gravity that is left. Standing on the chosen surface is the result that
// practises gravity, once for each reorientation.
void ArcanaGame::sustainReorientation(const CharacterController& character, f32 dt) {
    const ManifestationHandle handle = reorientation();
    const Manifestation* shift       = m_arcana.get(handle);
    if (shift == nullptr) {
        if (m_shiftSeen) {
            // Ended by something else (its time, an artifact): said once, after whatever said why.
            m_shiftSeen = false;
            say("reorientação encerrada: você tem de novo a gravidade que resta");
        }
        return;
    }
    if (shift->serial != m_shiftSerial) {
        m_shiftSerial = shift->serial;
        m_shiftStood  = false;
    }
    m_shiftSeen    = true;
    const f32 need = reorientManaPerSecond() * dt;
    const f32 paid = m_rpg.drain(m_player, Resource::Mana, need);
    if (paid < need * 0.999f) {
        m_arcana.end(handle, EndReason::Exhausted, m_playerCaster);
        m_shiftSeen = false;
        refuse(Resource::Mana, "mana esgotada: a reorientação cedeu");
        return;
    }
    if (!m_shiftStood && character.isGrounded() && character.isAlignedToGravity()) {
        m_shiftStood = true;
        practise(skill::Gravity, PracticeStage::Result, 1.0f, 1.0f, kActManifestation | m_shiftSerial, 0x5F7u,
                 "de pé na superfície escolhida");
    }
}

// The enhancement is one thing with two sides: a manifestation (its magical
// life: duration, nullification, absorption) and the effects it puts on the
// player's stats. Neither goes on without the other.
void ArcanaGame::syncEnhancement() {
    const ManifestationHandle handle = m_arcana.find(m_playerCaster, ManifestationKind::Enhancement);
    const Manifestation* boost       = m_arcana.get(handle);
    if (boost != nullptr && m_enhanced && m_enhancedSerial == boost->serial && !m_rpg.hasEffect(m_player, kEnhancementGroup)) {
        // Its effects were dispelled (or their bearer died): the manifestation ends too.
        m_arcana.end(handle, EndReason::Nullified, m_playerCaster);
        boost = nullptr;
    }
    if (boost == nullptr || !m_rpg.isAlive(m_player)) {
        if (m_enhanced) {
            m_rpg.removeEffects(m_player, kEnhancementGroup);
            m_enhanced = false;
        }
        return;
    }
    if (m_enhanced && m_enhancedSerial == boost->serial) {
        return;
    }
    rpg::EffectDesc effect{};
    effect.target = m_player;
    effect.source = m_player;
    effect.group  = kEnhancementGroup;
    effect.op     = rpg::ModifierOp::Percent;
    effect.rule   = rpg::StackRule::Replace; // cast again: it takes the place of the old one, never adds to it
    effect.flags  = rpg::kEffectMagical;
    // No duration of their own: they last exactly as long as the manifestation.
    const std::pair<Stat, f32> parts[] = {{Stat::MoveSpeed, boost->speedScale - 1.0f},
                                          {Stat::JumpHeight, boost->jumpScale - 1.0f},
                                          {Stat::PhysicalPower, boost->strengthScale - 1.0f}};
    for (const auto& [stat, magnitude] : parts) {
        effect.stat      = stat;
        effect.magnitude = magnitude;
        m_rpg.addEffect(effect);
    }
    m_enhanced       = true;
    m_enhancedSerial = boost->serial;
}

// ---------------------------------------------------------------------------
// Sword
// ---------------------------------------------------------------------------
void ArcanaGame::updateSword(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, bool castSlash,
                             f32 dt) {
    const CombatRules& rules = m_config.rules;
    // What the blows cost this wielder: the rule's price, and what practice with the blade made of it.
    // And the weapon in the hand (v0.6.4): a share of that price, as its definition says.
    const f32 lightCost = blowStamina(m_weapon, false);
    const f32 heavyCost = blowStamina(m_weapon, true);
    const f32 slashCost = abilityCost(Ability::EnergySlash);
    combat::SwordInput input{};
    input.lightPressed  = commands.lightAttack;
    input.heavyPressed  = commands.heavyAttack;
    input.arcanePressed = castSlash;
    input.guardHeld     = commands.guardHeld;
    // Whether each attack can be paid for now. The fighter reads the answer
    // at the moment the attack would begin, and at most one begins per tick.
    input.lightAllowed  = canPay(Resource::Stamina, lightCost);
    input.heavyAllowed  = canPay(Resource::Stamina, heavyCost);
    input.arcaneAllowed = canPay(Resource::Mana, slashCost);
    m_fighter.update(input, swordFrame(aim, character), *m_world, character.queryFilter(), m_strength, dt);

    // The price of an attack is paid when it begins: once, and only then.
    const combat::SwordEvents& events = m_fighter.events();
    if (events.attackStarted) {
        if (events.attack != combat::AttackKind::Arcane) {
            // A blow begun and paid for: an attempt. A blade through the air stays one.
            practise(skill::Blade, PracticeStage::Attempt, 1.0f, 0.0f, kActBlow | m_fighter.attackSerial(), 0x60Fu,
                     "golpe iniciado: resultado ainda por vir");
        }
        if (events.attack == combat::AttackKind::Light) {
            m_rpg.spend(m_player, Resource::Stamina, lightCost);
        } else if (events.attack == combat::AttackKind::Heavy) {
            m_rpg.spend(m_player, Resource::Stamina, heavyCost);
        }
    }
    if (events.bladeWithdrawn) {
        say("sem espaço para a espada: o golpe foi interrompido");
    }
    if (events.commandRefused && events.noRoom) {
        // v0.6.7C-R1: nothing was asked of the player's stamina or mana.
        say("sem espaço para golpear: a espada está colada ao corpo");
    } else if (events.commandRefused) {
        if (events.refused == combat::AttackKind::Arcane) {
            refuse(Resource::Mana, std::format("mana insuficiente para o corte de energia ({:.0f} de {:.0f})",
                                               m_rpg.resource(m_player, Resource::Mana), slashCost));
        } else {
            const f32 cost = events.refused == combat::AttackKind::Heavy ? heavyCost : lightCost;
            refuse(Resource::Stamina, std::format("stamina insuficiente para o {} ({:.0f} de {:.0f})",
                                                  combat::attackKindName(events.refused), m_rpg.resource(m_player, Resource::Stamina), cost));
        }
    }

    const combat::SwordConfig& cfg = m_fighter.config();
    const ArtifactKind artifact    = artifactOf(m_sword);
    for (const combat::MeleeHit& hit : m_fighter.hits()) {
        const combat::AttackConfig& atk = hit.attack == combat::AttackKind::Heavy ? cfg.heavy
                                        : hit.attack == combat::AttackKind::Arcane ? cfg.arcane : cfg.light;
        const f32 blow = hit.impulse > 0.0f ? hit.impulse : atk.impulse * m_strength; // what it would have given
        TrainingTarget* target = targetOf(hit.body);
        if (target != nullptr) {
            ++target->hits;
            target->lastImpulse = blow;
            target->sinceHit    = 0.0f;
            target->lastBy      = combat::attackKindName(hit.attack);
        }
        push(Feedback::Kind::MeleeHit, hit.point, hit.direction, blow);

        // What was struck: a combatant (health), or a plain body (the impulse
        // it already took is all there is to it).
        const CombatantHandle struck = m_rpg.combatantOfBody(hit.body);
        if (struck.isNull()) {
            if (target != nullptr) {
                say(std::format("{}: {} de {:.0f} N·s ({} golpes)", target->name, target->lastBy, blow, target->hits));
            }
            m_society.onObjectStruck(hit.body, hit.point, m_player); // somebody's object struck (v0.6.5)
            if (hit.bodyType == BodyType::Dynamic) {
                noteMover(hit.body, m_player, skill::Blade);
                // Something sent flying: a result, if a small one. A wall struck is not.
                practise(skill::Blade, PracticeStage::Result, m_config.practice.objectEffort, m_config.practice.objectChallenge,
                         kActBlow | hit.attackSerial, 0x610u, "objeto golpeado");
            }
            continue;
        }
        rpg::DamageRequest request{};
        request.target     = struck;
        request.instigator = m_player;
        request.origin     = m_player;
        request.cause      = rpg::DamageCause::Melee;
        // One blow, one damage per combatant, however many of its bodies the
        // blade touched: the blow is named by who gave it and its number.
        request.hitKey     = kMeleeKey | ((static_cast<u64>(m_playerCaster) << 32u) & kKeyPayload) | hit.attackSerial;
        request.hitWindow  = kBlowWindow;
        // The kind of damage and its share of the rules' damage are the weapon's
        // (the fist's, with nothing in the hand). The steel sword is x 1, slashing.
        request.add(m_weapon.damage, hit.attack == combat::AttackKind::Arcane ? rules.arcaneSwingDamage * m_weapon.damageScale
                                                                              : blowDamage(m_weapon, hit.attack == combat::AttackKind::Heavy));
        const rpg::DamageResult result = resolve(request, hit.point, hit.direction, combat::attackKindName(hit.attack));
        // A blow that took health is practice of the blade: the whole blow is
        // one action, however many it touched.
        practiseHit(skill::Blade, request, result, kActBlow | hit.attackSerial, 0x600u | static_cast<u32>(hit.attack), "golpe que feriu");
        if (m_enhanced && result.applied > 0.0f) {
            practise(skill::Enhancement, PracticeStage::Result,
                     m_config.practice.enhancedShare * result.applied / std::max(m_config.practice.damageReference, 0.1f), 1.0f,
                     kActManifestation | m_enhancedSerial, 0x700u, "golpe com o corpo aprimorado");
        }
        // The nullifying blade also ends what is magical on whoever it touches.
        if (artifact == ArtifactKind::Nullifier && result.status != DamageStatus::Duplicate) {
            const u32 ended = m_rpg.dispel(struck);
            if (ended > 0u) {
                push(Feedback::Kind::Dispelled, hit.point, hit.direction, static_cast<f32>(ended));
                say(std::format("anulação: {} efeito(s) mágico(s) removido(s) de {}", ended, nameOf(struck)));
                practise(skill::Artifacts, PracticeStage::Result, 0.5f * m_config.practice.artifactForeignEffort, 1.0f,
                         kActArtifact | ++m_artifactActions, 0x820u, "efeito mágico anulado em outro");
            }
        }
    }

    // An artifact's blade acts on the manifestations it passes through. What
    // an absorber takes is in the result of the call, sample by sample.
    if (artifact != ArtifactKind::None) {
        for (const Capsule& blade : m_fighter.sweeps()) {
            ArtifactSweep sweep{};
            sweep.artifact   = artifact;
            sweep.wielder    = m_playerCaster;
            sweep.blade      = blade;
            sweep.redirect   = aim.direction;
            sweep.absorbRoom = absorbRoom();
            const ArtifactOutcome outcome = m_arcana.sweepArtifact(sweep);
            takeCharge(outcome.energyAbsorbed);
            practiseArtifact(outcome);
        }
    }

    // What leaves the blade when the active window opens.
    if (!events.activeStarted) {
        return;
    }
    f32  intensity = 0.0f;
    bool discharge = false;
    if (events.attack == combat::AttackKind::Arcane) {
        if (canPay(Resource::Mana, slashCost)) {
            intensity = castIntensity(Ability::EnergySlash);
        } else {
            // It could be paid for when the swing began and no longer can.
            refuse(Resource::Mana, "mana insuficiente: o golpe saiu sem o corte de energia");
        }
    } else if (events.attack == combat::AttackKind::Heavy && m_sword == Sword::Absorber && m_config.allowDischarge &&
               m_charge >= m_config.dischargeMinimum) {
        intensity = 1.0f + 2.0f * m_charge / std::max(absorberCapacity(), 1.0f);
        discharge = true;
    }
    if (intensity > 0.0f) {
        EnergySlashDesc desc = m_config.slash;
        desc.origin          = aim.eye + aim.direction * 0.9f - aim.up * 0.15f;
        desc.direction       = aim.direction;
        desc.up              = aim.up;
        desc.intensity       = intensity;
        const Manifestation* released = m_arcana.get(m_arcana.castEnergySlash(m_playerCaster, desc));
        if (released == nullptr) {
            return; // refused: neither mana nor charge is taken
        }
        // Released: an attempt. What it is worth is known when it lands.
        practise(discharge ? skill::Artifacts : skill::EnergySlash, PracticeStage::Attempt, 1.0f, 0.0f, kActManifestation | released->serial,
                 0x302u, discharge ? "descarga liberada: resultado ainda por vir" : "corte liberado: resultado ainda por vir");
        if (discharge) {
            m_dischargeSerials[m_dischargeNext++ % m_dischargeSerials.size()] = released->serial;
            say(std::format("descarga: {:.0f} de energia liberados num corte de intensidade {:.1f}", m_charge, intensity));
            m_charge = 0.0f;
            push(Feedback::Kind::Discharge, desc.origin, desc.direction, intensity);
        } else {
            m_rpg.spend(m_player, Resource::Mana, slashCost);
        }
    }
}

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------
void ArcanaGame::updateEmitters(const CharacterController& character, f32 dt) {
    const bool playerAlive = !isDefeated();
    for (Emitter& emitter : m_emitters) {
        if (!m_world->isAlive(emitter.body)) {
            continue;
        }
        const Vec3 to     = character.center() - emitter.muzzle;
        const f32 along   = Vec3::dot(to, emitter.forward);
        const Vec3 across = to - emitter.forward * along;
        const bool inLane = along >= m_config.laneStart && along <= m_config.laneLength &&
                            std::hypot(across.x, across.z) <= m_config.laneHalfWidth && std::fabs(across.y) < 3.0f;
        // A defeated emitter does not act, and nothing fires at the defeated.
        if (!inLane || !playerAlive || !m_rpg.isAlive(emitter.combatant)) {
            emitter.active = false;
            emitter.timer  = m_config.emitterFirstShot;
            continue;
        }
        emitter.active = true;
        emitter.timer -= dt;
        if (emitter.timer > 0.0f) {
            continue;
        }
        emitter.timer += std::max(m_config.emitterPeriod, 0.1f);
        bool fired = false;
        if (m_emitterMode == EmitterMode::Slash) {
            EnergySlashDesc desc = m_config.slash;
            desc.origin          = emitter.muzzle;
            desc.direction       = to.normalized();
            desc.eligibility     = emitter.sealed ? kNullifiable : kEligibleAll;
            fired                = !m_arcana.castEnergySlash(emitter.caster, desc).isNull();
        } else {
            ElementBoltDesc bolt{};
            bolt.element   = elementOf(m_emitterMode);
            bolt.origin    = emitter.muzzle;
            bolt.direction = to.normalized();
            if (emitter.sealed) {
                bolt.eligibility = kNullifiable;
            }
            fired = !m_arcana.castElementBolt(emitter.caster, bolt).isNull();
        }
        if (fired) {
            ++emitter.fired;
        }
    }
}

void ArcanaGame::updateLevitators(f32 dt) {
    for (Levitator& levitator : m_levitators) {
        if (m_arcana.isActive(levitator.link)) {
            // Slowly turning, so it reads as held and not as glued in the air.
            m_arcana.setTelekinesisHold(levitator.link, levitator.anchor, levitator.holdPoint,
                                        Quat::fromAxisAngle(Vec3::unitY(), 0.6f * m_time));
            continue;
        }
        if (!levitator.link.isNull()) {
            levitator.link  = {}; // it was ended (an artifact, the player's own hold): wait before taking it up again
            levitator.timer = m_config.levitatorRecast;
        }
        levitator.timer -= dt;
        if (levitator.timer > 0.0f || !m_world->isAlive(levitator.prop)) {
            continue;
        }
        TelekinesisDesc desc{};
        desc.target    = levitator.prop;
        desc.anchor    = levitator.anchor;
        desc.holdPoint = levitator.holdPoint;
        levitator.link = m_arcana.castTelekinesis(levitator.caster, desc);
        if (levitator.link.isNull()) {
            levitator.timer = m_config.levitatorRecast; // carried out of its reach: try again later
        }
    }
}

// Running, as the character did it in its last update. The application masks
// the sprint input with canSprint(), so the next update walks.
void ArcanaGame::updateSprint(const CharacterController& character, f32 dt) {
    const CombatRules& rules = m_config.rules;
    if (!rules.sprintCostsStamina) {
        m_sprintSpent = false;
        return;
    }
    const bool sprinting = character.moveState() == CharacterMoveState::Sprinting && !isDefeated();
    if (sprinting && !m_wasSprinting) {
        ++m_sprintBout; // one bout of running is one action
    }
    m_wasSprinting = sprinting;
    if (sprinting) {
        const f32 spent = m_rpg.drain(m_player, Resource::Stamina,
                                      std::max(rules.sprintStaminaPerSecond, 0.0f) * factor(skill::Athletics, Aspect::Sustain) * dt);
        if (spent > 0.0f) {
            // The stamina really spent is the measure: nobody trains by running on empty.
            const PracticeRules& how = m_config.practice;
            const f32 effort         = spent / std::max(how.sprintStaminaPerEffort, 1.0f);
            practise(skill::Athletics, PracticeStage::Result, effort, how.athleticsChallenge, kActSprint | m_sprintBout, 1u, "corrida");
            if (m_enhanced) {
                practise(skill::Enhancement, PracticeStage::Result, how.enhancedShare * effort, 1.0f, kActManifestation | m_enhancedSerial,
                         0x701u, "corrida com o corpo aprimorado");
            }
        }
        if (!m_sprintSpent && m_rpg.resource(m_player, Resource::Stamina) <= 0.0f) {
            m_sprintSpent = true;
            refuse(Resource::Stamina, "sem stamina para correr: recupere o fôlego");
        }
    }
    if (m_sprintSpent && m_rpg.resource(m_player, Resource::Stamina) >= rules.sprintResumeStamina) {
        m_sprintSpent = false;
    }
}

// ---------------------------------------------------------------------------
// Dodge (v0.6.7D)
// ---------------------------------------------------------------------------
// The movement is the controller's (CharacterController::dodge); what it
// costs, when a press may begin one and what it does to the sword are the
// game's. Nothing here moves the character: a dodge accepted in this tick
// begins in the character's update of this same tick.
PlayerCommands ArcanaGame::updateDodge(const PlayerCommands& commands, const AimFrame& aim, CharacterController& character,
                                       bool& castSlash, f32 dt) {
    const CombatRules& rules = m_config.rules;
    PlayerCommands sword     = commands;
    if (isDefeated()) {
        m_dodgeWait  = 0.0f;
        m_heldAttack = combat::AttackKind::None;
        return sword;
    }
    if (commands.dodge) {
        m_dodgeWait = std::max(rules.dodgeBuffer, dt); // this tick at least
        m_dodgeAsk  = commands.dodgeDirection;
    }
    bool began = false;
    if (m_dodgeWait > 0.0f && character.canDodge()) {
        const f32 cost = std::max(rules.dodgeStamina, 0.0f) * factor(skill::Athletics, Aspect::Cost);
        if (!canPay(Resource::Stamina, cost)) {
            refuse(Resource::Stamina, std::format("stamina insuficiente para esquivar ({:.0f} de {:.0f})",
                                                  m_rpg.resource(m_player, Resource::Stamina), cost));
            m_dodgeWait = 0.0f; // one answer to one press
        } else {
            // No direction held: a step back from where the view faces.
            const Vec3 across = m_dodgeAsk - character.up() * Vec3::dot(m_dodgeAsk, character.up());
            const Vec3 way    = (isFinite(across) && across.lengthSquared() > 0.04f) ? across : aim.facing() * -1.0f;
            if (character.dodge(way)) {
                m_rpg.spend(m_player, Resource::Stamina, cost);
                m_fighter.interrupt(); // a windup, a cut or the guard is broken off; a recovery goes on
                m_dodgeWait = 0.0f;
                ++m_dodges;
                began = true;
            }
        }
    }
    m_dodgeWait = std::max(m_dodgeWait - dt, 0.0f);

    // While a dodge is under way the sword is not raised and does not strike.
    // An attack asked for meanwhile is held (the newest press wins, as in the
    // sword's own slot) and given to the sword at the dodge's last stride.
    const bool dodging = began || character.isDodging();
    const bool late    = !began && character.isDodging() && character.dodgeTime() >= rules.dodgeAttackAfter;
    if (dodging && !late) {
        if (commands.heavyAttack) {
            m_heldAttack = combat::AttackKind::Heavy;
        } else if (castSlash) {
            m_heldAttack = combat::AttackKind::Arcane;
        } else if (commands.lightAttack) {
            m_heldAttack = combat::AttackKind::Light;
        }
        sword.lightAttack = false;
        sword.heavyAttack = false;
        sword.guardHeld   = false;
        castSlash         = false;
    } else if (m_heldAttack != combat::AttackKind::None) {
        sword.heavyAttack |= m_heldAttack == combat::AttackKind::Heavy;
        sword.lightAttack |= m_heldAttack == combat::AttackKind::Light;
        castSlash |= m_heldAttack == combat::AttackKind::Arcane;
        m_heldAttack = combat::AttackKind::None;
    }
    return sword;
}

// ---------------------------------------------------------------------------
// Presentation events
// ---------------------------------------------------------------------------
// Messages and bursts only. Nothing here changes health, a resource, the
// sword's charge or a count that a rule reads: Arcana's list is bounded and
// drops what does not fit, and this must be allowed to miss any of it.
void ArcanaGame::readEvents() {
    for (const ArcanaEvent& event : m_arcana.events()) {
        switch (event.type) {
            case EventType::Cast:
                break;
            case EventType::Ended:
                if (event.reason == EndReason::Nullified) {
                    say(std::format("anulação: {} encerrada", manifestationKindName(event.kind)));
                    push(Feedback::Kind::Nullified, event.position, event.direction, event.magnitude);
                } else if (event.reason == EndReason::Absorbed) {
                    say(std::format("absorção: {} absorvida, carga {:.0f}/{:.0f}", manifestationKindName(event.kind), m_charge,
                                    absorberCapacity()));
                    push(Feedback::Kind::Absorbed, event.position, event.direction, event.magnitude);
                } else if (event.kind == ManifestationKind::Telekinesis && event.owner == m_playerCaster &&
                           (event.reason == EndReason::OutOfRange || event.reason == EndReason::TargetLost)) {
                    say(event.reason == EndReason::OutOfRange ? "telecinese: vínculo rompido (fora de alcance)"
                                                              : "telecinese: o objeto deixou de existir");
                } else if (event.reason == EndReason::Thrown) {
                    push(Feedback::Kind::Thrown, event.position, event.direction, event.magnitude);
                }
                break;
            case EventType::Reflected: {
                const Manifestation* m = m_arcana.get(event.manifestation);
                say(std::format("reflexão: {} redirecionado ({} de {}), intensidade {:.2f}",
                                event.kind == ManifestationKind::ElementBolt ? boltName(event.element) : "corte",
                                m != nullptr ? m->reflections : 0u, m_arcana.config().maxReflections, event.magnitude));
                push(Feedback::Kind::Reflected, event.position, event.direction, event.magnitude);
                break;
            }
            case EventType::SlashHitBody:
                push(Feedback::Kind::SlashImpact, event.position, event.direction, event.magnitude);
                break;
            case EventType::SlashHitCharacter:
                push(Feedback::Kind::PlayerHit, event.position, event.direction, event.magnitude);
                break;
            case EventType::SlashBlocked:
                push(Feedback::Kind::Blocked, event.position, event.direction, event.magnitude);
                break;
            case EventType::AbsorbRefused:
                say(std::format("espada saturada: {:.0f} de energia não cabem (carga {:.0f}/{:.0f})", event.magnitude, m_charge,
                                absorberCapacity()));
                push(Feedback::Kind::Refused, event.position, event.direction, event.magnitude);
                break;
            case EventType::ElementImpact:
                break; // told from elementContacts(), which never drops
        }
    }
    m_arcana.clearEvents();
}

// ---------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------
// The sword arm's shoulder goes with the character: the aim of this tick, from
// where the character is now. The character may have turned since the tick
// began (its up follows the gravity it feels), so the eyes are put where its
// feet and its up put them NOW and the shoulder is laid out about that up
// (v0.6.7C-R1: until then the eye offset and the up were those of before the
// turn, and the shoulder asked for was up to 11 cm from the one the character
// had at 120 ticks a second). The direction stays the one the tick was given:
// it is the view's, what is under the crosshair, and the view's frame goes to
// the body's up at its own pace (v0.6.7C-R2, CharacterCamera::followUp).
void ArcanaGame::lateTick(const CharacterController& character, f32 dt) {
    AimFrame aim = m_aim;
    aim.up       = character.up();
    aim.eye      = character.position() + aim.up * m_eyeHeight;
    m_fighter.settle(swordFrame(aim, character), *m_world, character.queryFilter(), dt);
}

void ArcanaGame::tick(const PlayerCommands& commandsIn, const AimFrame& aimIn, CharacterController& character, f32 dt) {
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    AimFrame aim  = aimIn;
    aim.direction = aim.direction.normalized();
    aim.up        = aim.up.normalized();
    if (!isFinite(aim.eye) || !isFinite(aim.direction) || aim.direction.lengthSquared() < 0.5f) {
        aim.eye       = character.center();
        aim.direction = {0.0f, 0.0f, 1.0f};
    }
    if (!isFinite(aim.up) || aim.up.lengthSquared() < 0.5f) {
        aim.up = character.up();
    }
    m_aim            = aim;
    m_eyeHeight      = Vec3::dot(aim.eye - character.position(), aim.up);
    m_playerMass     = character.config().mass;
    m_dropsSinceTick = 0;
    m_progression.advance(dt); // a clock, nothing else: progression looks for nothing by itself
    m_society.advance(dt, aim.eye); // the social clock and where the player looks from: nothing else runs
    m_lastGain.age  += dt;
    for (Station& station : m_stations) {
        station.sinceUse += dt;
    }
    m_time          += dt;
    m_messageAge    += dt;
    m_progressNoticeAge += dt;
    m_lastDealt.age += dt;
    m_lastTaken.age += dt;
    for (f32& age : m_refusalAge) {
        age += dt;
    }
    for (TrainingTarget& target : m_targets) {
        target.sinceHit += dt;
    }
    for (Mover& mover : m_movers) {
        mover.remaining = std::max(mover.remaining - dt, 0.0f);
    }

    // 1. What the last physics step and the character's last update did to
    // the combatants: these happened after the previous tick() returned.
    linkPlayerBodies(character);
    m_elements.setActorCapsule(m_playerMatter, character.capsule()); // where the player is, as matter
    resolveImpacts(character);
    resolveFall(character);
    practiseBody(character);

    // 2. The test bench. Resetting is the one command the defeated still have.
    if (commandsIn.resetExperiment) {
        resetExperiment();
    }
    benchCommands(commandsIn);

    // 3. The defeated give no orders, hold nothing and keep no enhancement.
    const bool alive = m_rpg.isAlive(m_player);
    if (!alive && m_wasAlive) {
        onPlayerDefeated();
    }
    m_wasAlive = alive;
    const PlayerCommands commands = alive ? commandsIn : PlayerCommands{};

    if (commands.nextAbility) {
        // The selection goes round what is known. A technique the player knows
        // and cannot use yet is in it: selecting it says what it still asks.
        // (The eleven of v0.6 to v0.6.3: later techniques are chosen from the menu.)
        const u32 from = std::min(static_cast<u32>(m_ability), kAbilityCycle - 1u);
        for (u32 step = 1; step <= kAbilityCycle; ++step) {
            const Ability next = static_cast<Ability>((from + step) % kAbilityCycle);
            if (knows(next)) {
                m_ability = next;
                break;
            }
        }
        say(knows(m_ability) ? std::format("habilidade: {}", abilityName(m_ability)) : std::string("você não conhece nenhuma técnica"));
    }
    if (commands.nextElement) {
        // Straight to the elemental abilities, then round them, among the known ones.
        const u32 current = static_cast<u32>(m_ability);
        const bool inside = current >= kFirstElementalAbility && current < kFirstElementalAbility + kElementalAbilityCount;
        bool found        = false;
        for (u32 step = inside ? 1u : 0u; step < kElementalAbilityCount + (inside ? 1u : 0u) && !found; ++step) {
            const u32 from     = inside ? current - kFirstElementalAbility : 0u;
            const Ability next = static_cast<Ability>(kFirstElementalAbility + (from + step) % kElementalAbilityCount);
            if (knows(next)) {
                m_ability = next;
                found     = true;
            }
        }
        say(found ? std::format("elemento: {}", abilityName(m_ability)) : std::string("você não conhece nenhuma técnica elemental"));
    }
    if (commands.selectAbility >= 0) {
        // The direct path a menu, a favourite or a shortcut takes.
        if (static_cast<u32>(commands.selectAbility) < kAbilityTotal && knows(static_cast<Ability>(commands.selectAbility))) {
            m_ability = static_cast<Ability>(commands.selectAbility);
            say(std::format("habilidade: {}", abilityName(m_ability)));
        } else {
            say("seleção recusada: técnica desconhecida");
        }
    }
    if (commands.nextVariant) {
        if (m_ability == Ability::AnchoredZone) {
            m_zoneElement = m_zoneElement == Element::Fire ? Element::Frost : Element::Fire;
            say(std::format("zona ancorada: {}", m_zoneElement == Element::Fire ? "fogo" : "frio"));
        } else {
            m_variant = static_cast<FieldVariant>((static_cast<u32>(m_variant) + 1u) % kFieldVariantCount);
            say(std::format("campo gravitacional: {}", fieldVariantName(m_variant)));
        }
    }
    if (commands.useStation) {
        useStation(aim);
    }
    if (commands.takeItem) {
        // What the crosshair is on now, not a tick ago. With a body held by
        // telekinesis the hands are busy: nothing is picked up.
        m_aimedItem = isHolding() ? inventory::kNoItem : pickItem(aim);
        takeAimedItem();
    }
    if (commands.interact && !isDefeated()) {
        m_dialogue.close(); // E on a person outside a conversation: the society answers alone
        const SocialOutcome outcome = m_society.interact(m_society.aimedPerson(aim.eye, aim.direction));
        if (outcome.handChanged) {
            m_swordPending = false;
            refreshWeapon();
        }
        say(outcome.text);
    }
    m_charge = std::min(m_charge, absorberCapacity());
    m_swordPending |= commands.nextSword;
    if (m_swordPending && m_fighter.phase() != combat::SwordPhase::Active) {
        m_swordPending = false;
        // Round the swords the player carries (they are items since v0.6.4).
        bool changed = false;
        for (u32 step = 1; step <= kSwordCount && !changed; ++step) {
            changed = equipSword(static_cast<Sword>((static_cast<u32>(m_sword) + step) % kSwordCount));
        }
        say(changed ? std::format("espada: {}", swordName(m_sword)) : std::string("você não carrega nenhuma das espadas"));
    }
    if (!m_arcana.isActive(m_hold)) {
        m_hold = {}; // ended by something else: an artifact, the range, the body removed
    }

    bool castSlash = false;
    if (commands.cast) {
        if (m_ability == Ability::EnergySlash) {
            castSlash = mayUse(Ability::EnergySlash);
            if (castSlash && !m_armed) {
                castSlash = false; // the cut is projected by a weapon: the fist projects nothing
                say("o corte de energia precisa de uma arma na mão");
            }
        } else {
            castSelected(aim, character);
        }
    }
    if (commands.endEffect) {
        endSelected();
    }
    if (commands.throwObject && isHolding()) {
        const BodyHandle target = m_arcana.get(m_hold)->target;
        if (m_arcana.throwTelekinesis(m_hold, aim.direction)) {
            noteMover(target, m_player, skill::Telekinesis); // what it hits, it hits on the player's account
            if (const RigidBody* body = m_world->getBody(target)) {
                say(std::format("arremesso: {:.0f} kg a {:.1f} m/s", body->mass, body->linearVelocity.length()));
            }
        }
        m_hold = {};
    }
    updateHold(commands, aim, character, dt);
    sustainHold(dt);
    sustainReorientation(character, dt);
    syncEnhancement(); // one cast in this tick already counts for this tick's blows
    m_strength = m_rpg.stat(m_player, Stat::PhysicalPower);

    m_aimed        = (m_ability == Ability::Telekinesis && !isHolding() && alive) ? pickTelekinesisTarget(aim, character) : BodyHandle{};
    // The item under the crosshair is looked for a few times a second, not
    // every tick: its two spatial queries cost about as much as the rest of an
    // idle tick (measured: 11 to 20 us), and a prompt may well be 50 ms late.
    // The command that picks up looks again, in its own tick.
    if (!alive || isHolding()) {
        m_aimedItem = inventory::kNoItem;
    } else if (++m_itemScanTick >= kItemScanPeriod) {
        m_itemScanTick = 0;
        m_aimedItem    = pickItem(aim);
    } else if (m_aimedItem != inventory::kNoItem && m_inventory.loose(m_aimedItem) == nullptr) {
        m_aimedItem = inventory::kNoItem; // it was taken, or the world it lay in was cleared
    }
    m_fieldPreview = m_ability == Ability::GravityField ? fieldCenter(aim, character)
                   : m_ability == Ability::Singularity ? zoneCenter(aim) + aim.up * 1.6f
                   : m_ability == Ability::AnchoredZone ? zoneCenter(aim) : Vec3::zero();

    const PlayerCommands swordCommands = updateDodge(commands, aim, character, castSlash, dt);
    updateSword(swordCommands, aim, character, castSlash, dt);
    updateEmitters(character, dt);
    updateLevitators(dt);

    CharacterLink link{};
    link.controller       = &character;
    link.caster           = m_playerCaster;
    link.guard.active     = alive && m_fighter.isGuarding();
    link.guard.artifact   = artifactOf(m_sword);
    link.guard.direction  = aim.direction;
    link.guard.absorbRoom = absorbRoom();
    link.matter           = m_playerMatter;
    m_arcana.update(dt, link);
    // Matter, with the sources Arcana has just placed or moved: heat, charge,
    // water, and the wind that is a force of the physics step to come.
    m_elements.update(dt);
    character.addForce(m_elements.actorWindForce(m_playerMatter));

    // 4. What those updates did, from their results (never from their
    // events). The events are told first, so that the consequence of a hit is
    // the last thing said in the tick it lands.
    takeCharge(m_arcana.guardOutcome().energyAbsorbed);
    practiseArtifact(m_arcana.guardOutcome());
    readEvents();
    readElementEvents();
    resolveSlashContacts();
    resolveElementContacts();
    resolveElements();
    practiseFields(dt);
    if (link.guard.active && link.guard.artifact == ArtifactKind::Nullifier) {
        // Raised in guard, the nullifying blade strips what is magical on its wielder.
        const u32 ended = m_rpg.dispel(m_player);
        if (ended > 0u) {
            push(Feedback::Kind::Dispelled, character.center(), aim.direction, static_cast<f32>(ended));
            say(std::format("anulação: {} efeito(s) mágico(s) removido(s) de você", ended));
        }
    }
    syncEnhancement();

    // 5. Time for the combatants, and the character's abilities from what
    // their stats now are (the identity when nothing is on the player).
    m_rpg.update(dt);
    m_inventory.update(); // what can be carried follows the Strength of the moment
    CharacterModifiers modifiers{};
    if (const rpg::Combatant* player = m_rpg.get(m_player)) {
        modifiers.speedScale      = player->stat(Stat::MoveSpeed);
        modifiers.jumpHeightScale = player->stat(Stat::JumpHeight);
    }
    character.setModifiers(modifiers);
    updateSprint(character, dt);
    if (!m_notice.empty()) {
        m_progressNotice = m_notice;
        m_progressNoticeAge = 0;
        // A level or an attribute gained in this tick is the last thing said in it.
        say(std::move(m_notice));
        m_notice.clear();
    }
}

// ---------------------------------------------------------------------------
// Progression (v0.6.3)
// ---------------------------------------------------------------------------
// The engine's progression knows nothing of this game. Here is where the two
// meet: what the game's results are worth as practice, what proficiency makes
// of a cost or an intensity, what the stations of the yard offer.
progression::DefId ArcanaGame::skillOf(Ability ability) const noexcept {
    if (ability == Ability::AnchoredZone) {
        return m_zoneElement == Element::Frost ? skill::Frost : skill::Fire;
    }
    return static_cast<u32>(ability) < kAbilityTotal ? kAbilityRows[static_cast<usize>(ability)].skill : progression::kNoDef;
}

bool ArcanaGame::knows(Ability ability) const noexcept {
    return static_cast<u32>(ability) < kAbilityTotal &&
           m_progression.knows(kPlayerCharacter, kAbilityRows[static_cast<usize>(ability)].knowledge);
}

f32 ArcanaGame::factor(progression::DefId skillId, Aspect aspect) const noexcept {
    return m_progression.factor(kPlayerCharacter, skillId, aspect);
}

// The intensity of what the player casts: what its attributes give
// (ArcanePower) times what its proficiency gives, bounded, composed here and
// nowhere else. A manifestation carries it from the cast on (its snapshot);
// what it then does to matter, and the damage that becomes, is not scaled by
// attribute or proficiency a second time.
f32 ArcanaGame::castIntensity(Ability ability) const noexcept {
    const f32 value = m_rpg.stat(m_player, Stat::ArcanePower) * factor(skillOf(ability), Aspect::Intensity);
    return std::clamp(value, 0.25f, std::max(m_config.maxCastIntensity, 0.25f));
}

// Mana to cast the ability now: the rule's price and what practice made of it.
f32 ArcanaGame::abilityCost(Ability ability) const noexcept {
    const CombatRules& rules = m_config.rules;
    f32 base                 = 0.0f;
    switch (ability) {
        case Ability::Telekinesis:  base = rules.telekinesisMana; break;
        case Ability::GravityField: base = rules.fieldMana; break;
        case Ability::EnergySlash:  base = rules.slashMana; break;
        case Ability::Enhancement:  base = rules.enhancementMana; break;
        case Ability::Fire:         base = rules.fireMana; break;
        case Ability::Frost:        base = rules.frostMana; break;
        case Ability::Lightning:    base = rules.lightningMana; break;
        case Ability::Water:        base = rules.waterMana; break;
        case Ability::Wind:         base = rules.windMana; break;
        case Ability::Singularity:  base = rules.singularityMana; break;
        case Ability::Reorientation: base = rules.reorientMana; break;
        case Ability::AnchoredZone: base = rules.anchoredZoneMana; break;
    }
    return base * factor(skillOf(ability), Aspect::Cost);
}

f32 ArcanaGame::absorberCapacity() const noexcept {
    return std::max(m_config.absorberCapacity, 0.0f) * factor(skill::Artifacts, Aspect::Capacity);
}

void ArcanaGame::selectFirstKnown() noexcept {
    for (u32 i = 0; i < kAbilityTotal; ++i) {
        if (knows(static_cast<Ability>(i))) {
            m_ability = static_cast<Ability>(i);
            return;
        }
    }
}

// Knowing a technique is the first of three questions; the capability it may
// need and the control it asks for are the other two. Says which one failed.
bool ArcanaGame::mayUse(Ability ability) {
    const progression::UseCheck check = m_progression.checkUse(kPlayerCharacter, kAbilityRows[static_cast<usize>(ability)].knowledge);
    if (check.usable()) {
        return true;
    }
    if (!check.known) {
        say(std::format("{}: você não conhece esta técnica", abilityName(ability)));
    } else if (!check.unlocked) {
        const progression::UnlockDef* def = m_progression.catalog().unlock(check.unlock);
        say(std::format("{}: conhecida, mas exige a capacidade '{}', que você não adquiriu", abilityName(ability),
                        def != nullptr ? def->name : std::string("?")));
    } else {
        const progression::SkillDef* def = m_progression.catalog().skill(skillOf(ability));
        say(std::format("{}: conhecida, mas falta controle — exige {} no grau {} e o seu é {}", abilityName(ability),
                        def != nullptr ? def->name : std::string("?"), check.minLevel, check.level));
    }
    push(Feedback::Kind::Refused, m_aim.eye + m_aim.direction * 0.9f, m_aim.direction, 0.0f);
    return false;
}

// Whether the reserve can pay for it, telling apart a reserve that is low
// now from one that is too small to ever hold the price: the second is a
// matter of capacity, and no amount of resting solves it.
bool ArcanaGame::affordable(Ability ability, f32 cost) {
    if (canPay(Resource::Mana, cost)) {
        return true;
    }
    const f32 maximum = m_rpg.resourceMax(m_player, Resource::Mana);
    refuse(Resource::Mana,
           cost > maximum
               ? std::format("{}: conhecida, mas falta capacidade — custa {:.0f} de mana e a sua reserva máxima é {:.0f}", abilityName(ability),
                             cost, maximum)
               : std::format("mana insuficiente para {} ({:.0f} de {:.0f})", abilityName(ability), m_rpg.resource(m_player, Resource::Mana),
                             cost));
    return false;
}

// The one way the game reports practice. The answer is the authority (the
// points are already in the skill); what is kept here is only for telling.
progression::PracticeAward ArcanaGame::practise(progression::DefId skillId, PracticeStage stage, f32 effort, f32 challenge, u64 action,
                                                u32 context, std::string_view what) {
    progression::PracticeReport report{};
    report.character = kPlayerCharacter;
    report.skill     = skillId;
    report.stage     = stage;
    report.effort    = effort;
    report.challenge = challenge;
    report.action    = action;
    report.context   = context;
    const progression::PracticeAward award = m_progression.practice(report);

    // For the HUD: what the last moments of practice gave, and why. The
    // reports of one stretch of a skill are gathered; a report that gave
    // nothing does not hide one that gave something a moment ago.
    const bool gave = award.points > 0.0f;
    if (gave && m_lastGain.skill == skillId && m_lastGain.points > 0.0f && m_lastGain.age < 1.5f) {
        m_lastGain.points += award.points;
    } else if (gave || m_lastGain.points <= 0.0f || m_lastGain.age > 1.5f) {
        m_lastGain.skill  = skillId;
        m_lastGain.points = award.points;
    } else {
        return award;
    }
    m_lastGain.note            = award.note;
    m_lastGain.stage           = stage;
    m_lastGain.repeatFactor    = award.repeatFactor;
    m_lastGain.challengeFactor = award.challengeFactor;
    m_lastGain.what            = what;
    m_lastGain.age             = 0.0f;

    if (award.levelAfter > award.levelBefore) {
        const progression::SkillDef* def = m_progression.catalog().skill(skillId);
        m_notice = std::format("PROGRESSO: {} chegou ao grau {} — {}", def != nullptr ? def->name : std::string("?"), award.levelAfter,
                               describeAspects(skillId));
        push(Feedback::Kind::Progress, m_aim.eye + m_aim.direction * 1.2f, m_aim.up, static_cast<f32>(award.levelAfter));
    }
    if (award.attributeGained) {
        m_notice += std::format("{}a prática desenvolveu {}: agora {:.0f}, permanente", m_notice.empty() ? "PROGRESSO: " : " · ",
                                rpg::statName(award.attribute), m_progression.permanent(kPlayerCharacter, award.attribute));
    }
    return award;
}

// Health taken from somebody else by the player's doing, as practice of what did it.
void ArcanaGame::practiseHit(progression::DefId skillId, const rpg::DamageRequest& request, const rpg::DamageResult& result, u64 action,
                             u32 context, std::string_view what) {
    if (skillId == progression::kNoDef || m_player.isNull() || request.instigator != m_player || request.target == m_player ||
        !(result.applied > 0.0f)) {
        return; // nothing was taken, or not by the player: a hit that did nothing teaches nothing
    }
    practise(skillId, PracticeStage::Result, result.applied / std::max(m_config.practice.damageReference, 0.1f), 1.0f, action, context, what);
}

// What an artifact's blade did to manifestations. Acting on somebody else's
// magic is the practice; undoing one's own is worth little, and does not
// become a way to train alone.
void ArcanaGame::practiseArtifact(const ArtifactOutcome& outcome) {
    const u32 total = outcome.nullified + outcome.reflected + outcome.absorbed;
    if (total == 0u) {
        return;
    }
    const PracticeRules& how = m_config.practice;
    const u32 foreign        = std::min(outcome.foreign, total);
    const u32 own            = total - foreign;
    const u32 sword          = static_cast<u32>(m_sword);
    if (foreign > 0u) {
        practise(skill::Artifacts, PracticeStage::Result, how.artifactForeignEffort * static_cast<f32>(foreign), 1.0f,
                 kActArtifact | ++m_artifactActions, 0x800u | sword, "magia alheia anulada, refletida ou absorvida");
    }
    if (own > 0u) {
        practise(skill::Artifacts, PracticeStage::Result, how.artifactOwnEffort * static_cast<f32>(own), how.artifactOwnChallenge,
                 kActArtifact | ++m_artifactActions, 0x810u | sword, "a própria magia desfeita");
    }
}

// An elemental bolt of the player that landed. What it reached decides: a
// living target, matter that now has a state of its own, water or ice on the
// ground, or bare rock, which is no result at all.
void ArcanaGame::practiseBolt(const ElementContact& contact) {
    if (contact.kind != SlashContactKind::Body) {
        return;
    }
    const progression::DefId practised = contact.reflections > 0u ? skill::Artifacts : elementSkill(contact.element);
    const PracticeRules& how           = m_config.practice;
    const u32 kind                     = 0x400u | (static_cast<u32>(contact.element) << 4u);
    const u64 action                   = kActManifestation | contact.serial;
    if (m_rpg.isAlive(m_rpg.combatantOfBody(contact.body))) { // the defeated are matter like any other
        practise(practised, PracticeStage::Result, 1.0f, 1.0f, action, kind | 2u, "projétil num alvo vivo");
    } else if (m_elements.inspect(contact.body).tracked || !m_elements.patchOfSlab(contact.body).isNull()) {
        practise(practised, PracticeStage::Result, how.objectEffort, how.objectChallenge, action, kind | 1u, "matéria alterada");
    } else if (!m_elements.patchAt(contact.point).isNull()) {
        practise(practised, PracticeStage::Result, how.groundEffort, how.groundChallenge, action, kind, "água ou gelo no chão");
    } else {
        practise(practised, PracticeStage::Execution, 1.0f, 0.0f, action, kind | 3u, "projétil em rocha nua");
    }
}

// What the body did in the character's last update: a jump.
void ArcanaGame::practiseBody(const CharacterController& character) {
    if (!character.events().jumped || isDefeated()) {
        return;
    }
    const PracticeRules& how = m_config.practice;
    practise(skill::Athletics, PracticeStage::Result, how.jumpEffort, how.athleticsChallenge, 0u, 2u, "salto");
    if (m_enhanced) {
        practise(skill::Enhancement, PracticeStage::Result, how.enhancedShare * how.jumpEffort, 1.0f, kActManifestation | m_enhancedSerial,
                 0x702u, "salto com o corpo aprimorado");
    }
}

void ArcanaGame::watchField(ManifestationHandle handle, f32 strength) noexcept {
    const Manifestation* field = m_arcana.get(handle);
    if (field == nullptr) {
        return;
    }
    FieldWatch* place = &m_fieldWatch[0];
    for (FieldWatch& watch : m_fieldWatch) {
        if (!m_arcana.isActive(watch.handle)) {
            place = &watch;
            break;
        }
        if (watch.serial < place->serial) {
            place = &watch; // all in use (more than a caster may hold): the oldest
        }
    }
    *place = FieldWatch{handle, field->serial, std::max(m_config.practice.fieldSampleDelay, 0.0f), strength, false};
}

// What the player's gravity fields are doing, read a moment after each cast
// and then once a period while it lasts: the mass each one holds awake. A
// field over nothing is an execution, not a result. Only the player's own
// fields are looked at (at most kMaxFieldWatches), not the world.
void ArcanaGame::practiseFields(f32 dt) {
    const PracticeRules& how = m_config.practice;
    for (FieldWatch& watch : m_fieldWatch) {
        if (watch.handle.isNull()) {
            continue;
        }
        const Manifestation* field = m_arcana.get(watch.handle);
        if (field == nullptr || field->owner != m_playerCaster) {
            watch = {};
            continue;
        }
        watch.timer -= dt;
        if (watch.timer > 0.0f) {
            continue;
        }
        watch.timer += std::max(how.fieldSamplePeriod, 0.1f);
        QueryFilter movable{};
        movable.bodyTypes = kQueryDynamic;
        m_queryScratch.clear();
        m_world->overlapSphere(field->center, field->radius, m_queryScratch, movable);
        f32 mass = 0.0f;
        for (const BodyHandle handle : m_queryScratch) {
            const RigidBody* body = m_world->getBody(handle);
            // A field rules a body whose centre is inside it; one asleep under it is not being moved by it.
            if (body != nullptr && body->hasFiniteMass() && !body->isSleeping &&
                (body->position - field->center).lengthSquared() <= field->radius * field->radius) {
                mass += std::min(body->mass, 500.0f);
            }
        }
        if ((m_aim.eye - field->center).lengthSquared() <= field->radius * field->radius && !isDefeated()) {
            mass += m_playerMass; // the caster inside its own field is under it too
        }
        const u64 action = kActManifestation | field->serial;
        if (mass > 0.0f) {
            practise(skill::Gravity, PracticeStage::Result,
                     (watch.sampled ? how.fieldSample : how.fieldFirstSample) * std::clamp(mass / std::max(how.fieldMassReference, 1.0f), 0.0f, 3.0f) * watch.strength,
                     std::clamp(mass / std::max(how.fieldChallengeMass, 1.0f), 0.0f, 1.25f), action,
                     0x900u | (static_cast<u32>(field->mode) << 4u) | std::min(static_cast<u32>(mass / 100.0f), 7u), "massa sob o campo");
        } else if (!watch.sampled) {
            practise(skill::Gravity, PracticeStage::Execution, 1.0f, 0.0f, action, 0x9FFu, "campo sem nada dentro");
        }
        watch.sampled = true;
    }
}

// Where a zone is anchored: on what the crosshair is on, a little off the surface.
Vec3 ArcanaGame::zoneCenter(const AimFrame& aim) const {
    QueryFilter sight{};
    sight.maskBits       = ~kCharacterCollisionCategory;
    const f32 reach      = std::max(m_config.anchoredZoneReach, 1.0f);
    const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, reach, sight);
    return hit.hit ? hit.point + hit.normal * 0.25f : aim.eye + aim.direction * std::min(reach, 10.0f);
}

// A technique of gravity: a strong, short pull over a wide sphere. Its price
// is more than a reserve of 100 holds: learned, it still has to be afforded.
void ArcanaGame::castSingularity(const AimFrame& aim, const CharacterController& character) {
    (void)character;
    const f32 cost = abilityCost(Ability::Singularity);
    if (!affordable(Ability::Singularity, cost)) {
        return;
    }
    GravityFieldDesc desc{};
    desc.mode     = GravityFieldMode::Attract;
    desc.center   = zoneCenter(aim) + aim.up * 1.6f; // what it pulls gathers in the air
    desc.radius   = m_config.singularityRadius;
    desc.strength = m_config.singularityStrength;
    desc.duration = abilityDuration(Ability::Singularity);
    const ManifestationHandle field = m_arcana.castGravityField(m_playerCaster, desc);
    if (field.isNull()) {
        say("singularidade: não conjurada");
        return; // refused: no mana is taken
    }
    m_rpg.spend(m_player, Resource::Mana, cost);
    watchField(field, std::clamp(desc.strength / 9.81f, 0.5f, 2.5f));
    say(std::format("singularidade: atração de {:.0f} m/s² num raio de {:.1f} m por {:.1f} s, por {:.0f} de mana", desc.strength, desc.radius,
                    desc.duration, cost));
}

// The capability a unique source gives: a zone of fire or of cold set where
// one looks, with no bolt to carry it there.
void ArcanaGame::castAnchoredZone(const AimFrame& aim) {
    const f32 cost = abilityCost(Ability::AnchoredZone);
    if (!affordable(Ability::AnchoredZone, cost)) {
        return;
    }
    ElementZoneDesc zone{};
    zone.element   = m_zoneElement;
    zone.center    = zoneCenter(aim);
    zone.intensity = castIntensity(Ability::AnchoredZone);
    zone.duration  = m_config.anchoredZoneDuration;
    const ManifestationHandle cast = m_arcana.castElementZone(m_playerCaster, zone);
    const Manifestation* made      = m_arcana.get(cast);
    if (made == nullptr) {
        say("zona ancorada: não conjurada");
        return;
    }
    m_rpg.spend(m_player, Resource::Mana, cost);
    // Worth what it was set on: matter small enough to have a temperature of
    // its own, or water on the ground. Who it then hurts is counted with the damage.
    QueryFilter anything{};
    anything.maskBits = ~kCharacterCollisionCategory;
    m_queryScratch.clear();
    m_world->overlapSphere(made->center, made->radius, m_queryScratch, anything);
    u32 things = 0;
    for (const BodyHandle handle : m_queryScratch) {
        const RigidBody* body = m_world->getBody(handle);
        if (body == nullptr) {
            continue;
        }
        const f32 extent = body->collider.type == ColliderType::Sphere ? body->collider.radius : body->collider.halfExtents.length();
        things += extent <= m_elements.config().maxLumpedExtent ? 1u : 0u;
    }
    const PracticeRules& how = m_config.practice;
    const u64 action         = kActManifestation | made->serial;
    const u32 kind           = 0xB00u | (static_cast<u32>(m_zoneElement) << 4u);
    if (things > 0u) {
        practise(skillOf(Ability::AnchoredZone), PracticeStage::Result, how.objectEffort * static_cast<f32>(std::min(things, 3u)),
                 how.objectChallenge, action, kind | 1u, "matéria sob a zona");
    } else if (!m_elements.patchAt(made->center).isNull()) {
        practise(skillOf(Ability::AnchoredZone), PracticeStage::Result, how.groundEffort, how.groundChallenge, action, kind, "água ou gelo sob a zona");
    } else {
        practise(skillOf(Ability::AnchoredZone), PracticeStage::Execution, 1.0f, 0.0f, action, kind | 3u, "zona sobre rocha nua");
    }
    say(std::format("zona ancorada de {} por {:.0f} s, raio {:.1f} m, por {:.0f} de mana (intensidade {:.2f})",
                    m_zoneElement == Element::Fire ? "fogo" : "frio", zone.duration, made->radius, cost, zone.intensity));
}

// ---- Stations -------------------------------------------------------------------
i32 ArcanaGame::stationAt(const AimFrame& aim) const {
    if (m_stations.empty()) {
        return -1;
    }
    QueryFilter sight{};
    sight.maskBits       = ~kCharacterCollisionCategory;
    const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, std::max(m_config.stationReach, 0.5f), sight);
    if (!hit.hit) {
        return -1;
    }
    for (usize i = 0; i < m_stations.size(); ++i) {
        if (m_stations[i].body == hit.body) {
            return static_cast<i32>(i);
        }
    }
    // A station made of several bodies (v0.6.7C-R1: a standing stone is a
    // plinth, a slab and a pointed top): looking at any of them is looking at it.
    const std::string_view name = bodyName(hit.body);
    if (!name.empty()) {
        for (usize i = 0; i < m_stations.size(); ++i) {
            if (bodyName(m_stations[i].body) == name) {
                return static_cast<i32>(i);
            }
        }
    }
    return -1;
}

const Station* ArcanaGame::aimedStation() const {
    const i32 index = stationAt(m_aim);
    return index >= 0 ? &m_stations[static_cast<usize>(index)] : nullptr;
}

// What a source gives, in words.
std::string ArcanaGame::describeSource(progression::DefId sourceId) const {
    const progression::SourceDef* def = m_progression.catalog().source(sourceId);
    if (def == nullptr) {
        return "?";
    }
    std::string text;
    for (usize i = 0; i < def->grantCount; ++i) {
        const progression::Grant& g = def->grants[i];
        text += text.empty() ? "" : ", ";
        switch (g.kind) {
            case progression::GrantKind::Growth:
                text += std::format("{} +{:.0f} permanente", rpg::statName(g.stat), g.amount);
                break;
            case progression::GrantKind::Knowledge: {
                const progression::KnowledgeDef* k = m_progression.catalog().knowledgeDef(g.subject);
                text += std::format("{} '{}'", (k != nullptr && k->kind == progression::KnowledgeKind::Principle) ? "o princípio" : "a técnica",
                                    k != nullptr ? k->name : std::string("?"));
                break;
            }
            case progression::GrantKind::Unlock: {
                const progression::UnlockDef* u = m_progression.catalog().unlock(g.subject);
                text += std::format("a capacidade única '{}'", u != nullptr ? u->name : std::string("?"));
                break;
            }
            case progression::GrantKind::Practice: {
                const progression::SkillDef* s = m_progression.catalog().skill(g.subject);
                text += std::format("{:.0f} pontos de {}", g.amount, s != nullptr ? s->name : std::string("?"));
                break;
            }
        }
    }
    return text;
}

std::string ArcanaGame::describeRequirement(const progression::AcquireResult& why) const {
    const progression::Requirement& r = why.requirement;
    switch (r.kind) {
        case progression::RequirementKind::SkillLevel: {
            const progression::SkillDef* s = m_progression.catalog().skill(r.subject);
            return std::format("{} no grau {:.0f} (o seu é {:.0f})", s != nullptr ? s->name : std::string("?"), why.needs, why.has);
        }
        case progression::RequirementKind::Permanent:
            return std::format("{} permanente em {:.0f} (a sua é {:.0f})", rpg::statName(r.stat), why.needs, why.has);
        case progression::RequirementKind::Knowledge: {
            const progression::KnowledgeDef* k = m_progression.catalog().knowledgeDef(r.subject);
            return std::format("conhecer '{}'", k != nullptr ? k->name : std::string("?"));
        }
        case progression::RequirementKind::Unlock: {
            const progression::UnlockDef* u = m_progression.catalog().unlock(r.subject);
            return std::format("a capacidade '{}'", u != nullptr ? u->name : std::string("?"));
        }
        case progression::RequirementKind::TotalPractice:
            return std::format("{:.0f} pontos de prática conquistados (você tem {:.0f})", why.needs, why.has);
    }
    return "?";
}

// What practice changed about using a skill, as it is now.
std::string ArcanaGame::describeAspects(progression::DefId skillId) const {
    const progression::SkillDef* def = m_progression.catalog().skill(skillId);
    if (def == nullptr) {
        return "?";
    }
    std::string text;
    for (usize i = 0; i < def->aspectCount; ++i) {
        const Aspect aspect = def->aspects[i].aspect;
        // What the generic aspect means for this skill.
        std::string_view label = progression::aspectName(aspect);
        if (skillId == skill::Blade) {
            label = aspect == Aspect::Cost ? "stamina dos golpes" : "stamina da defesa";
        } else if (skillId == skill::Athletics) {
            label = "stamina da corrida";
        } else if (skillId == skill::Telekinesis && aspect == Aspect::Intensity) {
            label = "força";
        } else if (skillId == skill::Artifacts) {
            label = "capacidade da espada de absorção";
        }
        text += std::format("{}{} x{:.2f}", text.empty() ? "" : " · ", label, factor(skillId, aspect));
    }
    return text.empty() ? std::string("sem efeito de proficiência") : text;
}

// The station the crosshair is on offers the first of its sources the player
// can still acquire from. A source spent, or one that would give only what
// the player already has, is passed over: nothing is ever given twice. What
// the station stands for (a teacher, a place, a vestige) is not in the game.
void ArcanaGame::useStation(const AimFrame& aim) {
    const i32 index = stationAt(aim);
    if (index < 0) {
        say("nenhuma estação de progressão na mira (elas ficam a leste do Círculo; chegue a menos de 5 m e mire nela)");
        return;
    }
    Station& station        = m_stations[static_cast<usize>(index)];
    const StationInfo& info = progressionStations()[station.info];
    station.sinceUse        = 0.0f;
    station.lastGranted     = false;
    const progression::SourceDef* blocked = nullptr;
    progression::AcquireResult    why{};
    for (const progression::DefId id : info.sources) {
        const progression::AcquireResult preview = m_progression.preview(kPlayerCharacter, id);
        if (preview.status == progression::AcquireStatus::RequirementNotMet && blocked == nullptr) {
            blocked = m_progression.catalog().source(id);
            why     = preview;
        }
        if (preview.status != progression::AcquireStatus::Granted) {
            continue;
        }
        const f32 manaBefore                 = m_rpg.resource(m_player, Resource::Mana);
        const progression::AcquireResult got = m_progression.acquire(kPlayerCharacter, id);
        const progression::SourceDef* def    = m_progression.catalog().source(id);
        station.lastGranted                  = true;
        push(Feedback::Kind::Acquired, station.top, Vec3::up(), 1.0f);
        std::string text = std::format("{}: {} — {} ({} de {})", info.title, def != nullptr ? def->name : std::string("?"), describeSource(id),
                                       got.uses, got.maxUses);
        if (m_rpg.resourceMax(m_player, Resource::Mana) > 0.0f && def != nullptr && def->kind != progression::SourceKind::Knowledge &&
            def->kind != progression::SourceKind::Unique) {
            // A larger reserve restores nothing: the mana there was is the mana there is.
            text += std::format(" · mana {:.0f}/{:.0f} (era {:.0f}: a reserva cresce, nada é restaurado)", m_rpg.resource(m_player, Resource::Mana),
                                m_rpg.resourceMax(m_player, Resource::Mana), manaBefore);
        }
        m_progressNotice = text;
        m_progressNoticeAge = 0;
        say(std::move(text));
        return;
    }
    push(Feedback::Kind::Refused, station.top, Vec3::up(), 0.0f);
    if (blocked != nullptr) {
        say(std::format("{}: {} exige {}", info.title, blocked->name, describeRequirement(why)));
    } else {
        say(std::format("{}: nada mais a adquirir aqui — o que uma fonte dá, dá uma vez; nada foi duplicado", info.title));
    }
}

std::string ArcanaGame::describeStation(const Station& station) const {
    const StationInfo& info = progressionStations()[station.info];
    std::string text        = std::format("Estação na mira: {} [{}]", info.title, progression::sourceKindName(info.kind));
    u32 spent               = 0;
    for (const progression::DefId id : info.sources) {
        const progression::AcquireResult preview = m_progression.preview(kPlayerCharacter, id);
        const progression::SourceDef* def        = m_progression.catalog().source(id);
        if (def == nullptr || preview.status == progression::AcquireStatus::Exhausted || preview.status == progression::AcquireStatus::NothingNew) {
            ++spent;
            continue;
        }
        text += std::format(" — a seguir: {} ({}), uso {} de {}", def->name, describeSource(id), preview.uses + 1u, preview.maxUses);
        text += preview.status == progression::AcquireStatus::Granted ? std::string(" · usar a estação adquire")
                                                                      : " · exige " + describeRequirement(preview);
        return text + std::format(" · {} de {} fonte(s) já esgotada(s) ou sem nada de novo", spent, info.sources.size());
    }
    return text + std::format(" — nada mais a adquirir: {} de {} fonte(s) esgotada(s) ou sem nada de novo para você", spent, info.sources.size());
}

// ---- Bench: starting points, and the state as bytes ---------------------------------
void ArcanaGame::setProfile(Profile profile) {
    m_profile = profile == Profile::Restored ? Profile::Bench : profile;
    std::array<f32, rpg::kStatCount> origin = rpg::defaultBaseStats();
    if (!profileAttributes(m_profile, origin)) {
        const BuildPreset& preset = kBuilds[static_cast<usize>(m_build)];
        origin[static_cast<usize>(Stat::Strength)]     = preset.strength;
        origin[static_cast<usize>(Stat::Vigor)]        = preset.vigor;
        origin[static_cast<usize>(Stat::Constitution)] = preset.constitution;
        origin[static_cast<usize>(Stat::Intelligence)] = preset.intelligence;
        origin[static_cast<usize>(Stat::Will)]         = preset.will;
    }
    m_progression.resetCharacter(kPlayerCharacter, origin);
    applyProfile(m_progression, kPlayerCharacter, m_profile);
    m_charge   = std::min(m_charge, absorberCapacity());
    m_lastGain = {};
    if (!knows(m_ability)) {
        selectFirstKnown();
    }
    u32 known = 0;
    for (u32 i = 0; i < kAbilityTotal; ++i) {
        known += knows(static_cast<Ability>(i)) ? 1u : 0u;
    }
    say(std::format("bancada: perfil de progressão '{}' — {} de {} técnicas conhecidas, mana máxima {:.0f}, prática zerada no que o perfil não traz",
                    profileName(m_profile), known, kAbilityTotal, m_rpg.resourceMax(m_player, Resource::Mana)));
}

bool ArcanaGame::saveProgression(std::vector<u8>& out) const { return m_progression.save(kPlayerCharacter, out); }

progression::RestoreStatus ArcanaGame::loadProgression(std::span<const u8> bytes) {
    // The bytes say whose progression they are. Somebody else's is not the player's.
    if (bytes.size() >= 16u) {
        u64 character = 0;
        for (u32 i = 0; i < 8u; ++i) {
            character |= static_cast<u64>(bytes[8u + i]) << (8u * i);
        }
        if (character != kPlayerCharacter) {
            say("progressão NÃO restaurada: os dados são de outro personagem — nada mudou");
            return progression::RestoreStatus::BadCharacter;
        }
    }
    const progression::RestoreResult result = m_progression.restore(bytes);
    if (result.status != progression::RestoreStatus::Ok) {
        say(std::format("progressão NÃO restaurada: {} — nada mudou", progression::restoreStatusName(result.status)));
        return result.status;
    }
    m_profile  = Profile::Restored;
    m_charge   = std::min(m_charge, absorberCapacity());
    m_lastGain = {};
    if (!knows(m_ability)) {
        selectFirstKnown();
    }
    say(std::format("progressão restaurada: {:.0f} pontos de prática, mana máxima {:.0f} — atributos permanentes, conhecimento, proficiência e desbloqueios como foram salvos",
                    m_progression.get(kPlayerCharacter)->totalPractice, m_rpg.resourceMax(m_player, Resource::Mana)));
    return progression::RestoreStatus::Ok;
}

bool ArcanaGame::equipAbility(Ability ability, u8 variant) {
    if (static_cast<u32>(ability) >= kAbilityTotal || !knows(ability)) return false;
    const u8 count = ability == Ability::GravityField ? 7 : ability == Ability::AnchoredZone ? 2 : 1;
    if (variant >= count) return false;
    m_ability = ability;
    if (ability == Ability::GravityField) m_variant = static_cast<FieldVariant>(variant);
    if (ability == Ability::AnchoredZone) m_zoneElement = variant == 0 ? Element::Fire : Element::Frost;
    return true;
}
bool ArcanaGame::equipSword(Sword sword) {
    if (static_cast<u32>(sword) >= kSwordCount || m_fighter.phase() == combat::SwordPhase::Active) return false;
    // The sword is an item: it is put in the hand if the player carries it.
    const inventory::CarriedItem* carried = m_inventory.firstOf(kPlayerHolder, swordItem(sword));
    if (carried == nullptr) return false;
    m_inventory.equip(kPlayerHolder, carried->id);
    m_swordPending = false;
    refreshWeapon();
    return true;
}

// ---------------------------------------------------------------------------
// Inventory & equipment (v0.6.4)
// ---------------------------------------------------------------------------
// The engine's inventory knows nothing of this game. Here is where the two
// meet: what a weapon makes of a blow, where a dropped thing lands and what
// body it gets, what the scene placed, what the player may do with an item
// and when.
f32 ArcanaGame::blowDamage(const inventory::WeaponProps& weapon, bool heavy) const noexcept {
    return (heavy ? m_config.rules.heavyDamage : m_config.rules.lightDamage) * weapon.damageScale;
}

f32 ArcanaGame::blowStamina(const inventory::WeaponProps& weapon, bool heavy) const noexcept {
    // The rule's price, what practice with the blade made of it, and the weapon's share.
    return (heavy ? m_config.rules.heavyAttackStamina : m_config.rules.lightAttackStamina) * factor(skill::Blade, Aspect::Cost) *
           weapon.staminaScale;
}

// What is in the hand decides what a blow is. Read from the inventory after
// every change of the main hand, never kept in step by hand.
void ArcanaGame::refreshWeapon() noexcept {
    const inventory::ItemDef* def = m_inventory.equippedDef(kPlayerHolder, inventory::EquipSlot::MainHand);
    m_armed = def != nullptr;
    if (m_armed) {
        m_weapon = def->weapon;
    } else {
        m_weapon              = {};
        m_weapon.damage       = rpg::DamageType::Blunt;
        m_weapon.damageScale  = m_config.rules.unarmedDamageScale;
        m_weapon.staminaScale = m_config.rules.unarmedStaminaScale;
    }
    m_sword = swordOfTechnique(m_weapon.technique); // which artifact it is; none for an ordinary weapon or the fist
}

// An item's body weighs what the item weighs: the collider is the model's
// box, so the density is whatever makes the two agree.
void ArcanaGame::weighItemBody(BodyHandle handle, f32 kilograms) noexcept {
    RigidBody* body = m_world->getBodyMut(handle);
    if (body == nullptr || body->type != BodyType::Dynamic || !std::isfinite(kilograms)) {
        return;
    }
    const f32 volume       = std::max(body->collider.computeVolume(), 1.0e-5f);
    body->material.density = std::max(kilograms, kMinItemBodyMass) / volume;
    body->recalculateMassProperties();
}

// The items the scene placed: every dynamic object named `item_<key>`.
void ArcanaGame::bindItems(std::span<const SceneBodyInfo> bodies) {
    for (const SceneBodyInfo& info : bodies) {
        if (info.colliderIndex != 0u || info.role != SceneObjectRole::Dynamic || !m_world->isAlive(info.body)) {
            continue;
        }
        u32 count                     = 1;
        const inventory::ItemDef* def = m_inventory.catalog().find(itemOfSceneName(info.name, count));
        if (def == nullptr) {
            continue;
        }
        count = std::min<u32>(count, def->maxStack);
        if (m_inventory.spawnLoose(def->id, count, info.body) != inventory::kNoItem) {
            weighItemBody(info.body, def->weight * static_cast<f32>(count));
        }
    }
}

// The loose item under the crosshair: the one the line of sight hits, or the
// first one it nearly touches, no farther than what the line itself reaches.
inventory::ItemId ArcanaGame::pickItem(const AimFrame& aim) const {
    if (m_inventory.looseItems().empty()) {
        return inventory::kNoItem;
    }
    QueryFilter sight{};
    sight.maskBits       = ~kCharacterCollisionCategory;
    const f32 reach      = std::max(m_config.itemReach, 0.5f);
    const RaycastHit hit = m_world->raycast(aim.eye, aim.direction, reach, sight);
    if (hit.hit) {
        if (const inventory::LooseItem* loose = m_inventory.looseOfBody(hit.body)) {
            return loose->id;
        }
    }
    QueryFilter movable    = sight;
    movable.bodyTypes      = kQueryDynamic;
    const ShapeCastHit near = m_world->sphereCast(aim.eye, std::max(m_config.itemAimRadius, 0.01f), aim.direction,
                                                  hit.hit ? hit.distance : reach, movable);
    if (near.hit) {
        if (const inventory::LooseItem* loose = m_inventory.looseOfBody(near.body)) {
            return loose->id;
        }
    }
    return inventory::kNoItem;
}

BodyHandle ArcanaGame::spawnItemBody(const ItemDrop& drop) {
    if (m_itemSpawner) {
        return m_itemSpawner(drop); // whoever owns the scene: a body and something to be seen as
    }
    const inventory::ItemDef* def = m_inventory.catalog().find(drop.def);
    const ItemVisual* visual      = def != nullptr ? itemVisual(def->visual) : nullptr;
    const Vec3 half               = visual != nullptr ? visual->halfExtents : Vec3{0.1f, 0.1f, 0.1f};
    return m_world->createBody(BodyType::Dynamic, Collider::makeBox(half), PhysicsMaterial::metal(), drop.position, drop.rotation);
}

void ArcanaGame::noteBurden(bool wasBurdened) {
    const bool burdened = m_inventory.burdened(kPlayerHolder);
    if (burdened && !wasBurdened) {
        say(std::format("sobrecarregado: {:.1f} de {:.1f} kg — você anda devagar e não corre", m_inventory.weight(kPlayerHolder),
                        m_inventory.capacity(kPlayerHolder)));
    } else if (!burdened && wasBurdened) {
        say("o peso voltou ao que você aguenta");
    }
}

ItemOutcome ArcanaGame::activateItem(inventory::ItemId id) {
    if (isDefeated()) {
        return {ItemAction::Refused, "Derrotado: reinicie os experimentos no laboratório."};
    }
    const inventory::CarriedItem* entry = m_inventory.item(kPlayerHolder, id);
    const inventory::ItemDef* def       = entry != nullptr ? m_inventory.catalog().find(entry->def) : nullptr;
    if (def == nullptr) {
        return {ItemAction::Refused, "Você não carrega isso."};
    }
    const std::string_view name = m_inventory.present(kPlayerHolder, id).name; // as the character knows it
    const bool wasBurdened      = m_inventory.burdened(kPlayerHolder);
    if (def->kind == inventory::ItemKind::Consumable) {
        const inventory::UseResult used = m_inventory.use(kPlayerHolder, id);
        if (used.status == inventory::UseStatus::NothingToDo) {
            return {ItemAction::Refused, "Nada a recuperar agora: o item não foi gasto."};
        }
        if (used.status != inventory::UseStatus::Used) {
            return {ItemAction::Refused, "Não foi possível usar."};
        }
        std::string told = std::format("você usou {}:", name);
        constexpr std::string_view resources[] = {"vida", "mana", "stamina"};
        for (usize r = 0; r < rpg::kResourceCount; ++r) {
            if (used.restored[r] > 0.0f) {
                told += std::format(" +{:.0f} de {}", used.restored[r], resources[r]);
            }
        }
        if (used.effectApplied) {
            told += std::format(" {} {:+.0f} por {:.0f} s", rpg::statName(def->consumable.stat), def->consumable.magnitude,
                                def->consumable.duration);
        }
        say(std::move(told));
        noteBurden(wasBurdened);
        return {ItemAction::Used, "Item usado."};
    }
    if (def->slot == inventory::EquipSlot::None) {
        return {ItemAction::Refused, "Isto não se equipa nem se usa."};
    }
    const bool hand = def->slot == inventory::EquipSlot::MainHand;
    if (hand && m_fighter.phase() == combat::SwordPhase::Active) {
        return {ItemAction::Refused, "Aguarde o golpe terminar."};
    }
    if (entry->slot != inventory::EquipSlot::None) {
        m_inventory.unequip(kPlayerHolder, def->slot); // it was on: the same action takes it off
        if (hand) {
            m_swordPending = false;
            refreshWeapon();
        }
        return {ItemAction::Unequipped, "Item desequipado."};
    }
    m_inventory.equip(kPlayerHolder, id);
    if (hand) {
        m_swordPending = false;
        refreshWeapon();
    }
    return {ItemAction::Equipped, "Item equipado."};
}

ItemOutcome ArcanaGame::dropItem(inventory::ItemId id, u32 count) {
    if (isDefeated()) {
        return {ItemAction::Refused, "Derrotado: reinicie os experimentos no laboratório."};
    }
    const inventory::CarriedItem* entry = m_inventory.item(kPlayerHolder, id);
    const inventory::ItemDef* def       = entry != nullptr ? m_inventory.catalog().find(entry->def) : nullptr;
    if (def == nullptr) {
        return {ItemAction::Refused, "Você não carrega isso."};
    }
    if (m_time <= 0.0f) {
        return {ItemAction::Refused, "Ainda não há onde largar."}; // no tick yet: nobody knows where the player stands
    }
    const bool hand = entry->slot == inventory::EquipSlot::MainHand;
    if (hand && m_fighter.phase() == combat::SwordPhase::Active) {
        return {ItemAction::Refused, "Aguarde o golpe terminar."};
    }
    const std::string_view name = m_inventory.present(kPlayerHolder, id).name;
    const bool wasBurdened      = m_inventory.burdened(kPlayerHolder);
    const inventory::DropResult dropped = m_inventory.drop(kPlayerHolder, id, count);
    if (dropped.status == inventory::DropStatus::Bound) {
        return {ItemAction::Refused, "Um artefato não se larga: é de quem o porta."};
    }
    if (dropped.status != inventory::DropStatus::Dropped) {
        return {ItemAction::Refused, "Não foi possível largar."};
    }
    // In front of the player, at the height of the hands; each further thing
    // dropped before time moves again a little above the last.
    Vec3 forward = m_aim.direction - m_aim.up * Vec3::dot(m_aim.direction, m_aim.up);
    forward      = forward.lengthSquared() > 1.0e-4f ? forward.normalized() : m_aim.facing();
    ItemDrop drop{};
    drop.item     = dropped.loose;
    drop.def      = dropped.def;
    drop.count    = dropped.count;
    drop.position = m_aim.eye + forward * 0.95f - m_aim.up * 0.55f + m_aim.up * (0.24f * static_cast<f32>(m_dropsSinceTick));
    drop.rotation = m_aim.heading();
    const BodyHandle body = spawnItemBody(drop);
    if (body.isNull()) {
        m_inventory.take(kPlayerHolder, dropped.loose); // nowhere to put it: it never left the hands
        refreshWeapon();
        return {ItemAction::Refused, "Não foi possível largar aqui."};
    }
    m_inventory.setLooseBody(dropped.loose, body);
    weighItemBody(body, def->weight * static_cast<f32>(dropped.count));
    if (RigidBody* rigid = m_world->getBodyMut(body)) {
        rigid->linearVelocity = forward * 1.4f; // let go, not thrown
    }
    ++m_dropsSinceTick;
    if (dropped.unequipped && hand) {
        m_swordPending = false;
        refreshWeapon();
    }
    say(dropped.count > 1u ? std::format("você largou {} ({})", name, dropped.count) : std::format("você largou {}", name));
    noteBurden(wasBurdened);
    return {ItemAction::Dropped, "Item largado à sua frente."};
}

ItemOutcome ArcanaGame::takeAimedItem() {
    if (isDefeated()) {
        return {ItemAction::Refused, "Derrotado: reinicie os experimentos no laboratório."};
    }
    const inventory::LooseItem* loose = m_inventory.loose(m_aimedItem);
    if (loose == nullptr) {
        return {ItemAction::Refused, "Nada ao alcance."};
    }
    const inventory::ItemDef* def = m_inventory.catalog().find(loose->def);
    const std::string_view name   = m_inventory.present(kPlayerHolder, loose->id).name; // as the character knows it
    const bool wasBurdened        = m_inventory.burdened(kPlayerHolder);
    const VillageSociety::PendingTake pending = m_society.beforeTake(loose->id); // somebody's? (v0.6.5) Read before the body goes
    const inventory::TakeResult taken = m_inventory.take(kPlayerHolder, loose->id);
    if (taken.taken == 0u) {
        say("você não tem como carregar mais nada");
        return {ItemAction::Refused, "Inventário cheio."};
    }
    if (taken.left == 0u) {
        m_world->removeBody(taken.body); // it is in the bag: it does not also lie there
    } else if (def != nullptr) {
        weighItemBody(taken.body, def->weight * static_cast<f32>(taken.left));
    }
    m_aimedItem = inventory::kNoItem;
    const std::string owned = m_society.onTaken(pending); // taken: now it is a theft, if it was somebody else's
    const std::string what = taken.taken > 1u ? std::format("você pegou {} ({})", name, taken.taken) : std::format("você pegou {}", name);
    say(owned.empty() ? what : std::format("{} — {}", what, owned));
    noteBurden(wasBurdened);
    return {ItemAction::Taken, "Item coletado."};
}

ItemOutcome ArcanaGame::studyLegacy() {
    for (const inventory::CarriedItem& entry : m_inventory.items(kPlayerHolder)) {
        const inventory::ItemDef* def = m_inventory.catalog().find(entry.def);
        if (def == nullptr || def->facts.empty()) {
            continue;
        }
        const u32 known = m_inventory.knownFacts(kPlayerHolder, entry.id);
        for (const inventory::FactDef& fact : def->facts) {
            if ((known & (1u << fact.bit)) != 0u) {
                continue;
            }
            const std::string before{m_inventory.present(kPlayerHolder, entry.id).name};
            if (m_inventory.reveal(kPlayerHolder, entry.id, fact.bit) != inventory::RevealStatus::Revealed) {
                continue;
            }
            // A discovery is told where learning is told, and stays as long.
            m_progressNotice    = std::format("{}: {}", before, fact.text);
            m_progressNoticeAge = 0.0f;
            say(std::string(m_progressNotice));
            return {ItemAction::Studied, "Você descobriu algo sobre o objeto."};
        }
    }
    say("bancada: nada do que você carrega tem mais o que revelar");
    return {ItemAction::Refused, "Nada mais a descobrir no que você carrega."};
}

void ArcanaGame::giveBenchKit() {
    const bool wasBurdened = m_inventory.burdened(kPlayerHolder);
    u32 given              = 0;
    for (const inventory::ItemDef& def : m_inventory.catalog().defs()) {
        if (def.id == item::Anvil || def.id == item::IronIngot) {
            continue; // weight to be found and carried, not handed over
        }
        const u32 want = def.maxStack > 1u ? 2u : 1u;
        const u32 has  = m_inventory.countOf(kPlayerHolder, def.id);
        if (has < want) {
            given += m_inventory.add(kPlayerHolder, def.id, want - has).added;
        }
    }
    say(given > 0u ? std::format("bancada: {} itens recebidos — estão no inventário", given) : std::string("bancada: você já carrega o kit inteiro"));
    noteBurden(wasBurdened);
}

void ArcanaGame::benchBlow() {
    if (isDefeated()) {
        say("bancada: derrotado — reinicie os experimentos antes de outro golpe");
        return;
    }
    rpg::DamageRequest request{};
    request.target = m_player;
    request.cause  = rpg::DamageCause::Experiment;
    request.add(rpg::DamageType::Slashing, std::max(m_config.rules.benchBlowDamage, 0.0f));
    const f32 defence              = m_rpg.stat(m_player, Stat::Armor);
    const f32 passes               = m_rpg.physicalFactor(m_player);
    const rpg::DamageResult result = resolve(request, m_aim.eye, m_aim.direction * -1.0f, "golpe de teste");
    say(std::format("bancada: golpe físico de {:.0f} (cortante) — você perdeu {:.1f} de vida; defesa física {:.0f}: passa {:.0f}% de um golpe físico "
                    "(nada muda contra dano arcano, fogo, frio ou raio)",
                    result.asked, result.applied, defence, 100.0f * passes));
}

bool ArcanaGame::saveInventory(std::vector<u8>& out) const { return m_inventory.save(kPlayerHolder, out); }

inventory::RestoreStatus ArcanaGame::loadInventory(std::span<const u8> bytes) {
    // The bytes say whose things they are. Somebody else's are not the player's.
    if (bytes.size() >= 16u) {
        u64 holder = 0;
        for (u32 i = 0; i < 8u; ++i) {
            holder |= static_cast<u64>(bytes[8u + i]) << (8u * i);
        }
        if (holder != kPlayerHolder) {
            say("inventário NÃO restaurado: os dados são de outro personagem — nada mudou");
            return inventory::RestoreStatus::BadHolder;
        }
    }
    m_displaced.clear();
    const inventory::RestoreResult result = m_inventory.restore(bytes, &m_displaced);
    if (result.status != inventory::RestoreStatus::Ok) {
        say(std::format("inventário NÃO restaurado: {} — nada mudou", inventory::restoreStatusName(result.status)));
        return result.status;
    }
    for (const BodyHandle body : m_displaced) {
        m_world->removeBody(body); // a thing is in one place: what the save carries no longer lies in the world
    }
    m_aimedItem    = inventory::kNoItem;
    m_swordPending = false;
    refreshWeapon();
    say(std::format("inventário restaurado: {} registros, {:.1f} de {:.1f} kg — o que você carregava, vestia e sabia dos objetos, como foi salvo",
                    m_inventory.items(kPlayerHolder).size(), m_inventory.weight(kPlayerHolder), m_inventory.capacity(kPlayerHolder)));
    return inventory::RestoreStatus::Ok;
}

std::string ArcanaGame::describeInventory() const {
    const inventory::ItemDef* hand = m_inventory.equippedDef(kPlayerHolder, inventory::EquipSlot::MainHand);
    u32 worn                       = 0;
    for (usize slot = 0; slot < inventory::kEquipSlotCount; ++slot) {
        worn += m_inventory.equipped(kPlayerHolder, static_cast<inventory::EquipSlot>(slot)) != inventory::kNoItem ? 1u : 0u;
    }
    return std::format("Inventário: {:.1f} de {:.1f} kg{}  ·  {} registros, {} equipados  ·  mão: {} ({} x{:.2f})  ·  armadura {:.0f}  ·  {} itens no cenário",
                       m_inventory.weight(kPlayerHolder), m_inventory.capacity(kPlayerHolder),
                       m_inventory.burdened(kPlayerHolder) ? " (SOBRECARREGADO)" : "", m_inventory.items(kPlayerHolder).size(), worn,
                       hand != nullptr ? std::string_view(hand->name) : std::string_view("nada"), rpg::damageTypeName(m_weapon.damage),
                       m_weapon.damageScale, m_rpg.stat(m_player, Stat::Armor), m_inventory.looseItems().size());
}
f32 ArcanaGame::holdManaPerSecond(f32 load) const noexcept {
    load = std::isfinite(load) ? std::clamp(load, 0.f, 1.f) : 1.f;
    return std::max(m_config.rules.telekinesisManaPerSecond + m_config.rules.telekinesisManaPerLoad * load, 0.f) *
        m_rpg.stat(m_player, Stat::SustainCost) * factor(skill::Telekinesis, Aspect::Sustain);
}
f32 ArcanaGame::abilityDuration(Ability a) const noexcept {
    switch (a) {
    case Ability::GravityField: return m_config.fieldDuration * factor(skill::Gravity, Aspect::Duration);
    case Ability::Singularity: return m_config.singularityDuration * factor(skill::Gravity, Aspect::Duration);
    case Ability::Enhancement: return m_config.enhancement.duration * factor(skill::Enhancement, Aspect::Duration);
    case Ability::AnchoredZone: return m_config.anchoredZoneDuration;
    case Ability::Reorientation: return std::max(m_config.reorientDuration, 0.0f) * factor(skill::Gravity, Aspect::Duration);
    default: return 0;
    }
}
f32 ArcanaGame::abilityReach(Ability a) const noexcept {
    if (a == Ability::GravityField || a == Ability::Singularity) return m_config.fieldReach;
    if (a == Ability::AnchoredZone) return m_config.anchoredZoneReach;
    if (a == Ability::Reorientation) return m_config.reorientReach;
    if (a == Ability::Telekinesis) return m_arcana.config().telekinesisRange;
    if (a == Ability::EnergySlash) return m_config.slash.range;
    if (a >= Ability::Fire && a <= Ability::Water) return m_arcana.config().boltRange;
    if (a == Ability::Wind) return m_arcana.config().gustLength;
    return 0;
}
AbilityEntry ArcanaGame::abilityEntry(Ability ability, u8 variant) const {
    auto entry = abilityEntry(ability);
    if (ability == Ability::AnchoredZone && variant < 2) {
        entry.skill = variant == 0 ? skill::Fire : skill::Frost;
        entry.level = m_progression.level(kPlayerCharacter, entry.skill);
        entry.cost = m_config.rules.anchoredZoneMana * factor(entry.skill, Aspect::Cost);
        entry.withinCapacity = entry.cost <= m_rpg.resourceMax(m_player, Resource::Mana);
        entry.affordable = m_rpg.canSpend(m_player, Resource::Mana, entry.cost);
    }
    return entry;
}

// ---- The repertoire, as a menu would ask for it ---------------------------------------
AbilityEntry ArcanaGame::abilityEntry(Ability ability) const {
    AbilityEntry entry{};
    if (static_cast<u32>(ability) >= kAbilityTotal) {
        return entry;
    }
    const AbilityRow& row             = kAbilityRows[static_cast<usize>(ability)];
    const progression::UseCheck check = m_progression.checkUse(kPlayerCharacter, row.knowledge);
    entry.ability        = ability;
    entry.category       = row.category;
    entry.name           = abilityName(ability);
    entry.skill          = skillOf(ability);
    entry.knowledge      = row.knowledge;
    entry.level          = m_progression.level(kPlayerCharacter, entry.skill);
    entry.minLevel       = check.minLevel;
    entry.known          = check.known;
    entry.unlocked       = check.unlocked;
    entry.controlled     = check.levelMet;
    entry.cost           = abilityCost(ability);
    entry.withinCapacity = entry.cost <= m_rpg.resourceMax(m_player, Resource::Mana);
    entry.affordable     = m_rpg.canSpend(m_player, Resource::Mana, entry.cost);
    return entry;
}

std::array<AbilityEntry, kAbilityTotal> ArcanaGame::repertoire() const {
    std::array<AbilityEntry, kAbilityTotal> all{};
    for (u32 i = 0; i < kAbilityTotal; ++i) {
        all[i] = abilityEntry(static_cast<Ability>(i));
    }
    return all;
}

// Three lines: the selected ability and its skill, what practice last gave
// and why, and what is permanent, known and acquired.
std::string ArcanaGame::describeProgression() const {
    const progression::Catalog& catalog = m_progression.catalog();
    const AbilityEntry entry            = abilityEntry(m_ability);
    const progression::SkillDef* def    = catalog.skill(entry.skill);
    const u8 top                        = m_progression.config().maxLevel;

    std::string first = std::format("Progressão [O: {}]: {}", profileName(m_profile), def != nullptr ? def->name : std::string("?"));
    if (def != nullptr) {
        const f32 have = m_progression.points(kPlayerCharacter, entry.skill);
        const f32 from = m_progression.pointsForLevel(entry.level);
        const f32 to   = m_progression.pointsForLevel(static_cast<u8>(entry.level + 1u));
        first += entry.level >= top ? std::format(" grau {} (máximo)", entry.level)
                                    : std::format(" grau {} {} {:.0f}/{:.0f}", entry.level, textBar(have - from, to - from), have - from, to - from);
        first += "  ·  " + describeAspects(entry.skill);
    }
    first += std::format("  ·  {}: {:.1f} de mana", entry.name, entry.cost);
    if (!entry.known) {
        first += " — DESCONHECIDA";
    } else if (!entry.unlocked) {
        first += " — conhecida, falta a capacidade única";
    } else if (!entry.controlled) {
        first += std::format(" — conhecida, falta controle (grau {} exigido)", entry.minLevel);
    } else if (!entry.withinCapacity) {
        first += std::format(" — conhecida, falta capacidade (reserva máxima {:.0f})", m_rpg.resourceMax(m_player, Resource::Mana));
    }

    std::string second = "Último ganho: ";
    if (m_lastGain.skill == progression::kNoDef || m_lastGain.age > 60.0f) {
        second += "—";
    } else {
        const progression::SkillDef* gained = catalog.skill(m_lastGain.skill);
        second += std::format("{:+.1f} {} — {} [{}", m_lastGain.points, gained != nullptr ? gained->name : std::string("?"), m_lastGain.what,
                              progression::practiceStageName(m_lastGain.stage));
        if (m_lastGain.points > 0.0f) {
            second += std::format(", desafio x{:.2f}, repetição x{:.2f}, {}", m_lastGain.challengeFactor, m_lastGain.repeatFactor,
                                  progression::practiceNoteName(m_lastGain.note));
        } else {
            second += std::format(": {}", progression::practiceNoteName(m_lastGain.note));
        }
        second += "]";
    }
    second += "  ·  graus:";
    for (const progression::SkillDef& s : catalog.skills()) {
        second += std::format(" {} {}", skillTag(s.id), m_progression.level(kPlayerCharacter, s.id));
    }

    const progression::CharacterState* state = m_progression.get(kPlayerCharacter);
    std::string third = std::format("Capacidade: mana máx. {:.0f} ({:+.0f} permanente)", m_rpg.resourceMax(m_player, Resource::Mana),
                                    m_progression.growth(kPlayerCharacter, Stat::MaxMana));
    for (usize a = 0; a < rpg::kAttributeCount; ++a) {
        const Stat stat = static_cast<Stat>(a);
        if (m_progression.growth(kPlayerCharacter, stat) > 0.0f) {
            third += std::format(" · {} {:.0f}{:+.0f}", rpg::statName(stat), m_progression.origin(kPlayerCharacter, stat),
                                 m_progression.growth(kPlayerCharacter, stat));
        }
    }
    u32 known = 0;
    std::string missing;
    for (u32 i = 0; i < kAbilityTotal; ++i) {
        if (knows(static_cast<Ability>(i))) {
            ++known;
        } else {
            missing += (missing.empty() ? "" : ", ") + std::string(abilityName(static_cast<Ability>(i)));
        }
    }
    third += std::format("  ·  conhece {} de {} técnicas", known, kAbilityTotal);
    if (!missing.empty()) {
        third += " (falta: " + missing + ")";
    }
    if (m_progression.knows(kPlayerCharacter, knowledge::SustainEconomy)) {
        third += " + princípio da economia";
    }
    std::string unique;
    for (const progression::UnlockDef& u : catalog.unlocks()) {
        if (m_progression.hasUnlock(kPlayerCharacter, u.id)) {
            unique += (unique.empty() ? "" : ", ") + u.name;
        }
    }
    third += "  ·  capacidades únicas: " + (unique.empty() ? std::string("nenhuma") : unique);
    if (state != nullptr) {
        third += std::format("  ·  prática total {:.0f}", state->totalPractice);
    }
    return first + "\n" + second + "\n" + third;
}

// ---------------------------------------------------------------------------
// Text for the overlay
// ---------------------------------------------------------------------------
const TrainingTarget* ArcanaGame::aimedTarget(const PhysicsWorld& world) const {
    QueryFilter filter{};
    filter.maskBits      = ~kCharacterCollisionCategory;
    const RaycastHit hit = world.raycast(m_aim.eye, m_aim.direction, 30.0f, filter);
    if (!hit.hit) {
        return nullptr;
    }
    const CombatantHandle combatant = m_rpg.combatantOfBody(hit.body);
    for (const TrainingTarget& target : m_targets) {
        if (target.body == hit.body || (!combatant.isNull() && target.combatant == combatant)) {
            return &target;
        }
    }
    return nullptr;
}

std::string ArcanaGame::describe(const PhysicsWorld& world) const {
    const rpg::Combatant* player = m_rpg.get(m_player);

    // Vitals, with a mark on the resource an action was just refused for.
    std::string vitals;
    if (player != nullptr) {
        const auto one = [&](std::string_view name, Resource r) {
            return std::format("{} {} {:.0f}/{:.0f}{}", name, textBar(player->resource(r), player->resourceMax(r)), player->resource(r),
                               player->resourceMax(r), refusalAge(r) < 1.5f ? " << FALTOU" : "");
        };
        vitals = one("Vida", Resource::Health) + "  ·  " + one("Mana", Resource::Mana) + "  ·  " + one("Stamina", Resource::Stamina) +
                 std::format("  ·  atributos {}: golpes x{:.2f}, arcano x{:.2f}", buildName(m_build),
                             player->stat(Stat::PhysicalPower), player->stat(Stat::ArcanePower));
        if (!player->alive) {
            vitals = "DERROTADO — reinicie a experimentação no laboratório  ·  " + vitals;
        }
    }

    std::string selection = std::format("Arcana [Tab]: {}", abilityName(m_ability));
    if (m_ability == Ability::GravityField) {
        selection += std::format(" [{}]",fieldVariantName(m_variant));
    } else if (m_ability == Ability::AnchoredZone) {
        selection += std::format(" [{}]",m_zoneElement == Element::Fire ? "fogo" : "frio");
    }
    selection += std::format("  ·  Espada [X]: {}", swordName(m_sword));
    if (m_sword == Sword::Absorber) {
        selection += std::format(" (carga {:.0f}/{:.0f}{})", m_charge, absorberCapacity(),
                                 m_charge >= absorberCapacity() ? ", saturada" : "");
    }
    selection += std::format("  ·  {}", combat::swordPhaseName(m_fighter.phase()));
    if (m_fighter.phase() != combat::SwordPhase::Idle && m_fighter.phase() != combat::SwordPhase::Guard) {
        selection += std::format(" ({})", combat::attackKindName(m_fighter.attack()));
    } else if (m_fighter.isGuarding()) {
        selection += " (guarda erguida)";
    }
    if (m_fighter.hasSolidPose() && m_fighter.solid().status() != combat::BladeStatus::Free) {
        // The solid sword is not where the clock asks: against what, and how (v0.6.7A).
        selection += std::format("  ·  lâmina {}", combat::bladeStatusName(m_fighter.solid().status()));
    }

    // What is active: manifestations and the effects on the player.
    std::string active;
    const auto add = [&active](const std::string& text) {
        active += active.empty() ? "" : "  ·  ";
        active += text;
    };
    if (const Manifestation* held = m_arcana.get(m_hold)) {
        const RigidBody* body = world.getBody(held->target);
        add(std::format("segurando {:.0f} kg a {:.1f} m, força {:.0f}%{}", body != nullptr ? body->mass : 0.0f, m_holdDistance,
                        100.0f * std::min(held->load, 1.0f), held->load > 1.0f ? " (no limite)" : ""));
    } else if (!m_aimed.isNull()) {
        if (const RigidBody* body = world.getBody(m_aimed)) {
            add(std::format("na mira: {:.0f} kg", body->mass));
        }
    }
    const ArcanaStats& stats = m_arcana.stats();
    const u32 fields         = stats.active[static_cast<usize>(ManifestationKind::GravityField)];
    if (fields > 0u) {
        add(std::format("campos {} ({} corpos sob efeito)", fields, stats.bodiesUnderFields));
    }
    if (const Manifestation* boost = m_arcana.get(m_arcana.find(m_playerCaster, ManifestationKind::Enhancement))) {
        add(std::format("aprimorado por mais {:.1f} s", std::max(boost->duration - boost->age, 0.0f)));
    }
    if (const Manifestation* shift = m_arcana.get(reorientation())) {
        add(shift->duration > 0.0f ? std::format("gravidade reorientada por mais {:.1f} s ({:.1f} mana/s)",
                                                 std::max(shift->duration - shift->age, 0.0f), reorientManaPerSecond())
                                   : std::format("gravidade reorientada ({:.1f} mana/s)", reorientManaPerSecond()));
    }
    for (u32 i = 0; i < kBenchEffectCount; ++i) {
        const f32 left = m_rpg.effectRemaining(m_player, kBenchGroupBase + i);
        if (left > 0.0f) {
            add(std::format("{} {:.0f} s", kBenchEffects[i].tag, left));
        }
    }
    const u32 slashes = stats.active[static_cast<usize>(ManifestationKind::EnergySlash)];
    if (slashes > 0u) {
        add(std::format("cortes em voo {}", slashes));
    }
    const u32 bolts = stats.active[static_cast<usize>(ManifestationKind::ElementBolt)];
    const u32 zones = stats.active[static_cast<usize>(ManifestationKind::ElementZone)];
    const u32 gusts = stats.active[static_cast<usize>(ManifestationKind::WindGust)];
    if (bolts + zones + gusts > 0u) {
        add(std::format("elementais: {} projétil(eis), {} zona(s), {} rajada(s)", bolts, zones, gusts));
    }
    if (m_rpg.hasEffect(m_player, kChillGroup)) {
        add("com frio (lento)");
    }
    if (m_rpg.hasEffect(m_player, kShockGroup)) {
        add("em choque (lento)");
    }
    active = "Ativo: " + (active.empty() ? std::string("nada") : active);

    // The fixture under the crosshair.
    std::string focus = "Alvo na mira: nenhum";
    if (const Station* station = aimedStation()) {
        focus = describeStation(*station);
    } else if (const TrainingTarget* target = aimedTarget(world)) {
        if (const rpg::Combatant* c = m_rpg.get(target->combatant)) {
            focus = std::format("Alvo na mira: {} — vida {} {:.0f}/{:.0f}{}", target->label,
                                textBar(c->resource(Resource::Health), c->resourceMax(Resource::Health)), c->resource(Resource::Health),
                                c->resourceMax(Resource::Health), c->alive ? "" : " DERROTADO");
            if (c->stat(Stat::Armor) > 0.0f) {
                focus += std::format("  ·  defesa física {:.0f} (dano físico x{:.2f})", c->stat(Stat::Armor),
                                     m_rpg.config().armorHalf / (m_rpg.config().armorHalf + c->stat(Stat::Armor)));
            }
            if (c->stat(Stat::ResistArcane) != 0.0f) {
                focus += std::format("  ·  resistência arcana {:+.0f}%{}", 100.0f * c->stat(Stat::ResistArcane),
                                     m_rpg.hasEffect(target->combatant, kWardGroup) ? " (proteção mágica: anulável)" : "");
            }
            if (c->stat(Stat::ResistSlashing) != 0.0f) {
                focus += std::format("  ·  resistência a corte {:+.0f}%", 100.0f * c->stat(Stat::ResistSlashing));
            }
            if ((c->immunities & rpg::immunityBit(rpg::DamageType::Arcane)) != 0u) {
                focus += "  ·  imune a dano arcano";
            }
            if (c->stat(Stat::ResistFire) != 0.0f) {
                focus += std::format("  ·  resistência a fogo {:+.0f}%", 100.0f * c->stat(Stat::ResistFire));
            }
            if (c->stat(Stat::ResistFrost) != 0.0f) {
                focus += std::format("  ·  resistência a frio {:+.0f}%", 100.0f * c->stat(Stat::ResistFrost));
            }
            if ((c->immunities & rpg::immunityBit(rpg::DamageType::Electric)) != 0u) {
                focus += "  ·  imune a dano elétrico (e ainda condutor)";
            }
        } else {
            focus = std::format("Alvo na mira: {} — objeto comum, sem vida ({} golpes)", target->name, target->hits);
        }
    }

    // The last hit given and the last one taken.
    const auto hitText = [](const HitReport& r, bool dealt) {
        std::string text = dealt ? "Dano causado: " : "Dano recebido: ";
        if (r.age > 60.0f) {
            return text + "—";
        }
        text += std::format("{:.0f} {} {} {}", r.amount, rpg::damageTypeName(r.type), dealt ? "em" : "por", r.who);
        if (r.status == DamageStatus::Immune) {
            text += " (imune)";
        }
        if (r.blocked > 0.0f) {
            text += std::format(" ({:.0f} bloqueados)", r.blocked);
        }
        if (r.guardBroken) {
            text += " GUARDA ROMPIDA";
        }
        if (r.killed) {
            text += " DERROTADO";
        }
        return text;
    };
    std::string hits = hitText(m_lastDealt, true) + "  ·  " + hitText(m_lastTaken, false);
    if (player != nullptr) {
        hits += std::format("  ·  totais {:.0f} / {:.0f}", player->damageDealt, player->damageTaken);
    }

    // Matter: what the crosshair is on, and the elemental layer as a whole.
    const elements::ElementStats& es = m_elements.stats();
    std::string matter = std::format("Elementos: {} estado(s) ativo(s) de {} · {} em chamas · {} poça(s), {} congelada(s) · {} fonte(s) de calor · {} vento(s) · {:.1f} µs",
                                     es.activeObjects, es.objects, es.burning, es.patches, es.frozenPatches, es.heatSources, es.winds,
                                     es.updateMicros);
    if (const elements::ElementObject* self = m_elements.get(m_playerMatter)) {
        matter += std::format("  ·  você: {:.0f} °C{}", self->temperature,
                              self->wetness() > 0.02f ? std::format(", molhado {:.0f}%", 100.0f * self->wetness()) : std::string());
    }
    matter += std::format("  ·  emissores: {}", emitterModeName(m_emitterMode));

    const std::string message = (m_messageAge < 6.0f && !m_message.empty())
        ? "> " + m_message
        : std::string("F conjura · R encerra · E usa a estação na mira ou arremessa · clique ataca · botão direito defende · M magia · Q favoritos · X armas · F10 laboratório");
    return vitals + "\n" + selection + "\n" + active + "\n" + focus + "\n" + describeMatter(world) + "\n" + matter + "\n" + hits + "\n" +
           describeProgression() + "\n" + message;
}

// The matter under the crosshair, in a line: what it is made of and what that
// means (intrinsic), and how it is now (state). A body too large to have a
// temperature of its own is ground, and what is told is the water or ice on it.
std::string ArcanaGame::describeMatter(const PhysicsWorld& world) const {
    QueryFilter filter{};
    filter.maskBits      = ~kCharacterCollisionCategory;
    const RaycastHit hit = world.raycast(m_aim.eye, m_aim.direction, 30.0f, filter);
    const RigidBody* body = hit.hit ? world.getBody(hit.body) : nullptr;
    if (body == nullptr) {
        return "Matéria na mira: nada";
    }
    const auto puddle = [&](elements::PatchHandle handle) {
        const elements::SurfacePatch* patch = m_elements.get(handle);
        if (patch == nullptr) {
            return std::string();
        }
        return std::format("{}: {:.1f} kg de água, {:.1f} kg de gelo, {:.0f} °C, raio {:.1f} m, condutividade da água {:.2f}{}",
                           patch->frozen() ? "GELO no chão" : "poça", patch->water, patch->ice, patch->temperature, patch->radius,
                           patch->conductivity, patch->frozen() ? " (escorregadio; quase não conduz)" : "");
    };
    const elements::PatchHandle slabOf = m_elements.patchOfSlab(hit.body);
    if (!slabOf.isNull()) {
        return "Matéria na mira: " + puddle(slabOf);
    }
    const std::string_view scene = bodyName(hit.body);
    const std::string name       = scene.empty() ? std::string("objeto") : std::string(scene);
    const elements::ObjectView view = m_elements.inspect(hit.body);
    const f32 extent = body->collider.type == ColliderType::Sphere ? body->collider.radius : body->collider.halfExtents.length();
    if (!view.tracked && extent > m_elements.config().maxLumpedExtent) {
        const std::string onIt = puddle(m_elements.patchAt(hit.point));
        return std::format("Matéria na mira: {} — {}, chão (grande demais para ter temperatura própria){}", name,
                           elements::substanceName(view.substance), onIt.empty() ? std::string(" · seco") : " · " + onIt);
    }
    const elements::SubstanceProps& p = *view.props;
    std::string text = std::format("Matéria na mira: {} — {}", name, p.name);
    if (body->hasFiniteMass()) {
        text += std::format(", {:.0f} kg", body->mass);
    }
    text += std::format(" · {:.0f} °C", view.temperature);
    if (view.consumed) {
        return text + " · DERRETIDO por inteiro";
    }
    text += view.water > 0.005f ? std::format(" · molhado {:.0f}% ({:.2f} kg)", 100.0f * view.wetness, view.water) : std::string(" · seco");
    text += std::format(" · conduz {:.2f}", view.conductivity);
    if (p.melts) {
        text += std::format(" · gelo: {:.0f}% restante ({:.1f} kg)", 100.0f * view.massFraction, view.ice);
    } else if (p.flammability > 0.0f) {
        text += view.burning ? std::format(" · EM CHAMAS (chama {:.0f}%, combustível {:.0f}%)", 100.0f * view.flame, 100.0f * view.fuel)
              : view.charred ? std::string(" · carbonizado")
                             : std::format(" · inflamável (ignição {:.0f} °C, combustível {:.0f}%)", p.ignitionTemperature, 100.0f * view.fuel);
    } else {
        text += " · não queima";
    }
    return text;
}

bool ArcanaGame::chooseDialogue(usize index) {
    const DialogueSession& session = m_dialogue.session();
    if (!session.isOpen() || index >= session.choiceCount()) {
        return false;
    }
    if (session.choice(index).hand) {
        const SocialOutcome outcome = m_society.interact(session.speaker()->id);
        if (outcome.handChanged) {
            m_swordPending = false;
            refreshWeapon();
        }
        say(outcome.text);
    }
    return m_dialogue.choose(index);
}

} // namespace agi::sandbox
