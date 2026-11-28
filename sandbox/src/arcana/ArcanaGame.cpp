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
constexpr u32 kBenchGroupBase   = 100u; // + index into kBenchEffects

// Identity of a hit (rpg::DamageRequest::hitKey): the source kind in the top
// bits, what names the hit below. One blow of one fighter, one manifestation,
// one striking body.
constexpr u64 kMeleeKey   = 0x1000000000000000ull;
constexpr u64 kSlashKey   = 0x2000000000000000ull;
constexpr u64 kImpactKey  = 0x4000000000000000ull;
constexpr u64 kFallKey    = 0x8000000000000001ull;
constexpr u64 kKeyPayload = 0x0FFFFFFFFFFFFFFFull;
constexpr f32 kBlowWindow = 1.5f; // s: longer than any attack's active window; attack numbers never repeat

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

// What the scene's training targets are, by the end of their name.
[[nodiscard]] TargetProfile profileOf(const std::string& name, bool dynamic) noexcept {
    if (dynamic) {
        return TargetProfile::Plain;
    }
    const std::string_view suffix = std::string_view(name).substr(std::string_view("arcana_target_").size());
    if (suffix == "1") return TargetProfile::Armoured;
    if (suffix == "3") return TargetProfile::Warded;
    if (suffix == "4") return TargetProfile::Vulnerable;
    if (suffix == "5") return TargetProfile::Immune;
    return TargetProfile::Common;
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
    : m_world(&world), m_config(config), m_arcana(world) {
    m_feedback.reserve(kMaxFeedback);
    // One modifier system: the enhancement's scales reach the character
    // through the RPG core's effects, not through Arcana writing them too.
    m_arcana.config().driveCharacterModifiers = false;
    // There is a player from the start, also before any scene is bound.
    m_player       = m_rpg.create();
    m_playerCaster = m_rpg.actorOf(m_player);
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
    for (const TrainingTarget& target : m_targets) {
        if (target.combatant == combatant && !combatant.isNull()) {
            return target.label;
        }
    }
    return "ninguém";
}

f32 ArcanaGame::absorbRoom() const noexcept {
    return m_sword == Sword::Absorber ? std::max(m_config.absorberCapacity - m_charge, 0.0f) : 0.0f;
}

void ArcanaGame::takeCharge(f32 energy) noexcept {
    if (energy > 0.0f) {
        m_charge = std::min(m_charge + energy, m_config.absorberCapacity);
    }
}

combat::SwordFrame ArcanaGame::swordFrame(const AimFrame& aim) noexcept {
    Vec3 right = Vec3::cross(aim.up, aim.direction);
    right      = right.lengthSquared() > 1.0e-6f ? right.normalized() : Vec3::unitX();
    return {aim.eye - aim.up * 0.22f + right * 0.16f, aim.direction, aim.up};
}

// ---------------------------------------------------------------------------
// Combatants
// ---------------------------------------------------------------------------
void ArcanaGame::applyBuild() {
    const BuildPreset& preset = kBuilds[static_cast<usize>(m_build)];
    m_rpg.setBase(m_player, Stat::Strength, preset.strength);
    m_rpg.setBase(m_player, Stat::Vigor, preset.vigor);
    m_rpg.setBase(m_player, Stat::Constitution, preset.constitution);
    m_rpg.setBase(m_player, Stat::Intelligence, preset.intelligence);
    m_rpg.setBase(m_player, Stat::Will, preset.will);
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
        m_playerBodies[i] = i < proxies.size() ? proxies[i] : BodyHandle{};
        if (RigidBody* body = m_world->getBodyMut(m_playerBodies[i])) {
            body->reportImpacts = true;
            m_rpg.linkBody(m_player, m_playerBodies[i]);
        }
    }
}

void ArcanaGame::noteMover(BodyHandle body, CombatantHandle by) noexcept {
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
    *place = {body, by, m_config.rules.moverMemory};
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
void ArcanaGame::bind(std::span<const SceneBodyInfo> bodies) {
    m_arcana.clear();
    m_fighter.reset();
    m_rpg.clear();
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

    m_player       = m_rpg.create();
    m_playerCaster = m_rpg.actorOf(m_player);
    applyBuild();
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
            case TargetProfile::Plain:
            case TargetProfile::Common:
            case TargetProfile::Warded:
                break;
        }
        return m_rpg.create(desc);
    };
    const auto listen = [&](BodyHandle body, CombatantHandle combatant) {
        m_rpg.linkBody(combatant, body);
        if (RigidBody* edit = m_world->getBodyMut(body)) {
            edit->reportImpacts = true; // what strikes it is heard
        }
    };

    for (const SceneBodyInfo& info : bodies) {
        const RigidBody* body = m_world->getBody(info.body);
        if (body == nullptr) {
            continue;
        }
        const AABB bounds = body->collider.computeWorldAABB(body->position, body->rotation);
        if (info.colliderIndex == 0u && startsWith(info.name, "arcana_target_")) {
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
        }
        if (info.role == SceneObjectRole::Dynamic && (startsWith(info.name, "arcana_") || startsWith(info.name, "arcane_"))) {
            m_props.push_back({info.body, body->position, body->rotation});
        }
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
    applyWards();
}

void ArcanaGame::resetExperiment() {
    m_arcana.clear();
    m_fighter.reset();
    m_feedback.clear();
    m_hold         = {};
    m_aimed        = {};
    m_charge       = 0.0f;
    m_swordPending = false;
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
    say("experimentação reiniciada: manifestações encerradas, objetos no lugar, todos de pé e descansados");
}

// ---------------------------------------------------------------------------
// Damage
// ---------------------------------------------------------------------------
// Every hit of the game ends here: the RPG core decides what it does, and what
// it did is told (the target's record, the HUD's last hits, a message, a
// burst). The result is the authority; the telling may be lost.
rpg::DamageResult ArcanaGame::resolve(const rpg::DamageRequest& request, const Vec3& position, const Vec3& direction,
                                      std::string_view what) {
    const rpg::DamageResult result = m_rpg.applyDamage(request);
    if (result.status == DamageStatus::InvalidTarget || result.status == DamageStatus::InvalidRequest ||
        result.status == DamageStatus::Duplicate) {
        return result; // nothing happened that anybody should hear of
    }
    const bool onPlayer    = request.target == m_player;
    const bool byPlayer    = request.instigator == m_player && !onPlayer;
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
        resolve(request, impact.point, travel,
                std::format("impacto de {:.0f} kg a {:.1f} m/s", body != nullptr ? body->mass : 0.0f, impact.closingSpeed));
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
                noteMover(contact.body, instigator);
                continue;
            }
            resolve(request, contact.point, contact.direction, what);
        } else {
            request.target  = m_rpg.findByActor(contact.character);
            request.guarded = contact.kind == SlashContactKind::Parried;
            resolve(request, contact.point, contact.direction, std::format("{} de {}", what, nameOf(origin)));
        }
    }
}

// Death ends what its bearer was sustaining, and only that: a field already
// cast and a cut already in flight go on without their caster.
void ArcanaGame::onPlayerDefeated() {
    m_fighter.reset();
    m_arcana.end(m_hold, EndReason::Released, m_playerCaster);
    m_hold = {};
    m_arcana.endAll(m_playerCaster, ManifestationKind::Enhancement, EndReason::Released);
    syncEnhancement();
    m_sprintSpent = false;
    say(std::format("VOCÊ FOI DERROTADO ({}) — 0 reinicia a experimentação",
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
    if (commands.benchHeal) {
        const f32 given = m_rpg.restore(m_player, Resource::Health, rules.benchHealAmount);
        say(isDefeated() ? std::string("bancada: os derrotados não são curados (0 reinicia a experimentação)")
                         : std::format("bancada: cura de {:.0f} (vida {:.0f}/{:.0f})", given, m_rpg.resource(m_player, Resource::Health),
                                       m_rpg.resourceMax(m_player, Resource::Health)));
    }
    if (commands.benchRestore) {
        for (const Resource r : {Resource::Health, Resource::Mana, Resource::Stamina}) {
            m_rpg.restore(m_player, r, 1.0e9f);
        }
        say(isDefeated() ? std::string("bancada: os derrotados não se recuperam (0 reinicia a experimentação)")
                         : std::string("bancada: vida, mana e stamina restauradas"));
    }
    if (commands.benchDrain) {
        m_rpg.drain(m_player, Resource::Mana, 1.0e9f);
        m_rpg.drain(m_player, Resource::Stamina, 1.0e9f);
        say("bancada: mana e stamina esgotadas");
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
    radius = m_config.fieldRadius;
    return m_ability == Ability::GravityField;
}

// Casting is a transaction: the cast is checked as affordable, then made, and
// paid for only if a manifestation exists. Nothing between the check and the
// payment spends mana (one thread, one tick), so the payment cannot fail; a
// cast that was refused, for any reason, costs nothing.
void ArcanaGame::castSelected(const AimFrame& aim, CharacterController& character) {
    const CombatRules& rules = m_config.rules;
    switch (m_ability) {
        case Ability::Telekinesis: {
            if (isHolding()) {
                const BodyHandle held = m_arcana.get(m_hold)->target;
                m_arcana.end(m_hold, EndReason::Released, m_playerCaster);
                m_hold = {};
                noteMover(held, m_player); // let go while moving, it is still the player's doing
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
            desc.intensity = m_rpg.stat(m_player, Stat::ArcanePower);
            const ManifestationHandle link = m_arcana.castTelekinesis(m_playerCaster, desc);
            if (link.isNull()) {
                say("telecinese: fora de alcance");
                return;
            }
            m_rpg.spend(m_player, Resource::Mana, rules.telekinesisMana);
            m_hold         = link;
            m_holdDistance = distance;
            m_holdLocal    = (Quat::fromAxisAngle(aim.up, aim.yaw).conjugate() * body->rotation).normalized();
            m_holdManual   = Quat::identity();
            const f32 liftable = m_arcana.config().telekinesisMaxForce * desc.intensity / std::max(m_world->config().gravity.length(), 0.1f);
            say(body->mass > liftable
                    ? std::format("telecinese: {:.0f} kg, pesado demais para erguer (arrasta)", body->mass)
                    : std::format("telecinese: segurando {:.0f} kg", body->mass));
            return;
        }
        case Ability::GravityField: {
            if (!canPay(Resource::Mana, rules.fieldMana)) {
                refuse(Resource::Mana, std::format("mana insuficiente para o campo gravitacional ({:.0f} de {:.0f})",
                                                   m_rpg.resource(m_player, Resource::Mana), rules.fieldMana));
                return;
            }
            GravityFieldDesc desc{};
            desc.center   = fieldCenter(aim, character);
            desc.radius   = m_config.fieldRadius;
            desc.duration = m_config.fieldDuration;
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
            if (!m_arcana.castGravityField(m_playerCaster, desc).isNull()) {
                m_rpg.spend(m_player, Resource::Mana, rules.fieldMana);
                say(std::format("campo de {} criado ({:.0f} s, raio {:.0f} m) por {:.0f} de mana", fieldVariantName(m_variant),
                                desc.duration, desc.radius, rules.fieldMana));
            }
            return;
        }
        case Ability::EnergySlash:
            return; // released by the sword: see updateSword
        case Ability::Enhancement:
            if (!canPay(Resource::Mana, rules.enhancementMana)) {
                refuse(Resource::Mana, std::format("mana insuficiente para o aprimoramento ({:.0f} de {:.0f})",
                                                   m_rpg.resource(m_player, Resource::Mana), rules.enhancementMana));
                return;
            }
            if (!m_arcana.castEnhancement(m_playerCaster, m_config.enhancement).isNull()) {
                m_rpg.spend(m_player, Resource::Mana, rules.enhancementMana);
                say(std::format("aprimoramento físico por {:.0f} s: velocidade x{:.2f}, salto x{:.2f}, golpes x{:.2f}",
                                m_config.enhancement.duration, m_config.enhancement.speedScale, m_config.enhancement.jumpScale,
                                m_config.enhancement.strengthScale));
            }
            return;
    }
}

void ArcanaGame::endSelected() {
    switch (m_ability) {
        case Ability::Telekinesis:
            if (const Manifestation* held = m_arcana.get(m_hold)) {
                const BodyHandle body = held->target;
                m_arcana.end(m_hold, EndReason::Released, m_playerCaster);
                noteMover(body, m_player);
                say("telecinese: objeto solto");
            }
            m_hold = {};
            return;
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
    const Quat view = Quat::fromAxisAngle(aim.up, aim.yaw);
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
    const CombatRules& rules = m_config.rules;
    const f32 load           = std::isfinite(held->load) ? std::clamp(held->load, 0.0f, 1.0f) : 1.0f;
    const f32 need           = std::max(rules.telekinesisManaPerSecond + rules.telekinesisManaPerLoad * load, 0.0f) *
                               m_rpg.stat(m_player, Stat::SustainCost) * dt;
    const f32 paid           = m_rpg.drain(m_player, Resource::Mana, need);
    if (paid < need * 0.999f) {
        const BodyHandle body = held->target;
        m_arcana.end(m_hold, EndReason::Exhausted, m_playerCaster);
        m_hold = {};
        noteMover(body, m_player);
        refuse(Resource::Mana, "mana esgotada: a telecinese cedeu e o objeto foi solto");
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
    combat::SwordInput input{};
    input.lightPressed  = commands.lightAttack;
    input.heavyPressed  = commands.heavyAttack;
    input.arcanePressed = castSlash;
    input.guardHeld     = commands.guardHeld;
    // Whether each attack can be paid for now. The fighter reads the answer
    // at the moment the attack would begin, and at most one begins per tick.
    input.lightAllowed  = canPay(Resource::Stamina, rules.lightAttackStamina);
    input.heavyAllowed  = canPay(Resource::Stamina, rules.heavyAttackStamina);
    input.arcaneAllowed = canPay(Resource::Mana, rules.slashMana);
    m_fighter.update(input, swordFrame(aim), *m_world, character.queryFilter(), m_strength, dt);

    // The price of an attack is paid when it begins: once, and only then.
    const combat::SwordEvents& events = m_fighter.events();
    if (events.attackStarted) {
        if (events.attack == combat::AttackKind::Light) {
            m_rpg.spend(m_player, Resource::Stamina, rules.lightAttackStamina);
        } else if (events.attack == combat::AttackKind::Heavy) {
            m_rpg.spend(m_player, Resource::Stamina, rules.heavyAttackStamina);
        }
    }
    if (events.commandRefused) {
        if (events.refused == combat::AttackKind::Arcane) {
            refuse(Resource::Mana, std::format("mana insuficiente para o corte de energia ({:.0f} de {:.0f})",
                                               m_rpg.resource(m_player, Resource::Mana), rules.slashMana));
        } else {
            const f32 cost = events.refused == combat::AttackKind::Heavy ? rules.heavyAttackStamina : rules.lightAttackStamina;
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
            if (hit.bodyType == BodyType::Dynamic) {
                noteMover(hit.body, m_player);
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
        request.add(rpg::DamageType::Slashing, hit.attack == combat::AttackKind::Heavy ? rules.heavyDamage
                                             : hit.attack == combat::AttackKind::Arcane ? rules.arcaneSwingDamage : rules.lightDamage);
        const rpg::DamageResult result = resolve(request, hit.point, hit.direction, combat::attackKindName(hit.attack));
        // The nullifying blade also ends what is magical on whoever it touches.
        if (artifact == ArtifactKind::Nullifier && result.status != DamageStatus::Duplicate) {
            const u32 ended = m_rpg.dispel(struck);
            if (ended > 0u) {
                push(Feedback::Kind::Dispelled, hit.point, hit.direction, static_cast<f32>(ended));
                say(std::format("anulação: {} efeito(s) mágico(s) removido(s) de {}", ended, nameOf(struck)));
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
            takeCharge(m_arcana.sweepArtifact(sweep).energyAbsorbed);
        }
    }

    // What leaves the blade when the active window opens.
    if (!events.activeStarted) {
        return;
    }
    f32  intensity = 0.0f;
    bool discharge = false;
    if (events.attack == combat::AttackKind::Arcane) {
        if (canPay(Resource::Mana, rules.slashMana)) {
            intensity = m_rpg.stat(m_player, Stat::ArcanePower);
        } else {
            // It could be paid for when the swing began and no longer can.
            refuse(Resource::Mana, "mana insuficiente: o golpe saiu sem o corte de energia");
        }
    } else if (events.attack == combat::AttackKind::Heavy && m_sword == Sword::Absorber && m_config.allowDischarge &&
               m_charge >= m_config.dischargeMinimum) {
        intensity = 1.0f + 2.0f * m_charge / std::max(m_config.absorberCapacity, 1.0f);
        discharge = true;
    }
    if (intensity > 0.0f) {
        EnergySlashDesc desc = m_config.slash;
        desc.origin          = aim.eye + aim.direction * 0.9f - aim.up * 0.15f;
        desc.direction       = aim.direction;
        desc.up              = aim.up;
        desc.intensity       = intensity;
        if (m_arcana.castEnergySlash(m_playerCaster, desc).isNull()) {
            return; // refused: neither mana nor charge is taken
        }
        if (discharge) {
            say(std::format("descarga: {:.0f} de energia liberados num corte de intensidade {:.1f}", m_charge, intensity));
            m_charge = 0.0f;
            push(Feedback::Kind::Discharge, desc.origin, desc.direction, intensity);
        } else {
            m_rpg.spend(m_player, Resource::Mana, rules.slashMana);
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
        EnergySlashDesc desc = m_config.slash;
        desc.origin          = emitter.muzzle;
        desc.direction       = to.normalized();
        desc.eligibility     = emitter.sealed ? kNullifiable : kEligibleAll;
        if (!m_arcana.castEnergySlash(emitter.caster, desc).isNull()) {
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
    if (character.moveState() == CharacterMoveState::Sprinting && !isDefeated()) {
        m_rpg.drain(m_player, Resource::Stamina, std::max(rules.sprintStaminaPerSecond, 0.0f) * dt);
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
                                    m_config.absorberCapacity));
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
                say(std::format("reflexão: corte redirecionado ({} de {}), intensidade {:.2f}", m != nullptr ? m->reflections : 0u,
                                m_arcana.config().maxReflections, event.magnitude));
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
                                m_config.absorberCapacity));
                push(Feedback::Kind::Refused, event.position, event.direction, event.magnitude);
                break;
        }
    }
    m_arcana.clearEvents();
}

// ---------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------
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
    m_time          += dt;
    m_messageAge    += dt;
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
    resolveImpacts(character);
    resolveFall(character);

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
        m_ability = static_cast<Ability>((static_cast<u32>(m_ability) + 1u) % kAbilityCount);
        say(std::format("habilidade: {}", abilityName(m_ability)));
    }
    if (commands.nextVariant) {
        m_variant = static_cast<FieldVariant>((static_cast<u32>(m_variant) + 1u) % kFieldVariantCount);
        say(std::format("campo gravitacional: {}", fieldVariantName(m_variant)));
    }
    m_swordPending |= commands.nextSword;
    if (m_swordPending && m_fighter.phase() != combat::SwordPhase::Active) {
        m_swordPending = false;
        m_sword        = static_cast<Sword>((static_cast<u32>(m_sword) + 1u) % kSwordCount);
        say(std::format("espada: {}", swordName(m_sword)));
    }
    if (!m_arcana.isActive(m_hold)) {
        m_hold = {}; // ended by something else: an artifact, the range, the body removed
    }

    bool castSlash = false;
    if (commands.cast) {
        if (m_ability == Ability::EnergySlash) {
            castSlash = true;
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
            noteMover(target, m_player); // what it hits, it hits on the player's account
            if (const RigidBody* body = m_world->getBody(target)) {
                say(std::format("arremesso: {:.0f} kg a {:.1f} m/s", body->mass, body->linearVelocity.length()));
            }
        }
        m_hold = {};
    }
    updateHold(commands, aim, character, dt);
    sustainHold(dt);
    syncEnhancement(); // one cast in this tick already counts for this tick's blows
    m_strength = m_rpg.stat(m_player, Stat::PhysicalPower);

    m_aimed        = (m_ability == Ability::Telekinesis && !isHolding() && alive) ? pickTelekinesisTarget(aim, character) : BodyHandle{};
    m_fieldPreview = m_ability == Ability::GravityField ? fieldCenter(aim, character) : Vec3::zero();

    updateSword(commands, aim, character, castSlash, dt);
    updateEmitters(character, dt);
    updateLevitators(dt);

    CharacterLink link{};
    link.controller       = &character;
    link.caster           = m_playerCaster;
    link.guard.active     = alive && m_fighter.isGuarding();
    link.guard.artifact   = artifactOf(m_sword);
    link.guard.direction  = aim.direction;
    link.guard.absorbRoom = absorbRoom();
    m_arcana.update(dt, link);

    // 4. What that update did, from its results (never from its events). The
    // events are told first, so that the consequence of a hit is the last
    // thing said in the tick it lands.
    takeCharge(m_arcana.guardOutcome().energyAbsorbed);
    readEvents();
    resolveSlashContacts();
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
    CharacterModifiers modifiers{};
    if (const rpg::Combatant* player = m_rpg.get(m_player)) {
        modifiers.speedScale      = player->stat(Stat::MoveSpeed);
        modifiers.jumpHeightScale = player->stat(Stat::JumpHeight);
    }
    character.setModifiers(modifiers);
    updateSprint(character, dt);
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
            vitals = "DERROTADO — 0 reinicia a experimentação  ·  " + vitals;
        }
    }

    std::string selection = std::format("Arcana [Tab]: {}", abilityName(m_ability));
    if (m_ability == Ability::GravityField) {
        selection += std::format(" [Z: {}]", fieldVariantName(m_variant));
    }
    selection += std::format("  ·  Espada [X]: {}", swordName(m_sword));
    if (m_sword == Sword::Absorber) {
        selection += std::format(" (carga {:.0f}/{:.0f}{})", m_charge, m_config.absorberCapacity,
                                 m_charge >= m_config.absorberCapacity ? ", saturada" : "");
    }
    selection += std::format("  ·  {}", combat::swordPhaseName(m_fighter.phase()));
    if (m_fighter.phase() != combat::SwordPhase::Idle && m_fighter.phase() != combat::SwordPhase::Guard) {
        selection += std::format(" ({})", combat::attackKindName(m_fighter.attack()));
    } else if (m_fighter.isGuarding()) {
        selection += " (guarda erguida)";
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
    active = "Ativo: " + (active.empty() ? std::string("nada") : active);

    // The fixture under the crosshair.
    std::string focus = "Alvo na mira: nenhum";
    if (const TrainingTarget* target = aimedTarget(world)) {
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

    const std::string message = (m_messageAge < 6.0f && !m_message.empty())
        ? "> " + m_message
        : std::string("F conjura · H encerra · clique ataca · botão direito defende · 0 reinicia · F7 a F9, N e M: bancada");
    return vitals + "\n" + selection + "\n" + active + "\n" + focus + "\n" + hits + "\n" + message;
}

} // namespace agi::sandbox
