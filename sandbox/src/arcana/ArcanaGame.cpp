#include "ArcanaGame.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace agi::sandbox {

namespace {

using namespace agi::arcana;
using math::Quat;
using math::Vec3;

constexpr usize kMaxFeedback = 96;

[[nodiscard]] bool startsWith(const std::string& text, std::string_view prefix) noexcept {
    return text.compare(0, prefix.size(), prefix) == 0;
}

[[nodiscard]] bool isFinite(const Vec3& v) noexcept { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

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
}

void ArcanaGame::say(std::string text) {
    m_message    = std::move(text);
    m_messageAge = 0.0f;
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

f32 ArcanaGame::absorbRoom() const noexcept {
    return m_sword == Sword::Absorber ? std::max(m_config.absorberCapacity - m_charge, 0.0f) : 0.0f;
}

combat::SwordFrame ArcanaGame::swordFrame(const AimFrame& aim) noexcept {
    Vec3 right = Vec3::cross(aim.up, aim.direction);
    right      = right.lengthSquared() > 1.0e-6f ? right.normalized() : Vec3::unitX();
    return {aim.eye - aim.up * 0.22f + right * 0.16f, aim.direction, aim.up};
}

// ---------------------------------------------------------------------------
// Yard
// ---------------------------------------------------------------------------
void ArcanaGame::bind(std::span<const SceneBodyInfo> bodies) {
    m_arcana.clear();
    m_fighter.reset();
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

    for (const SceneBodyInfo& info : bodies) {
        const RigidBody* body = m_world->getBody(info.body);
        if (body == nullptr) {
            continue;
        }
        const AABB bounds = body->collider.computeWorldAABB(body->position, body->rotation);
        if (info.colliderIndex == 0u && startsWith(info.name, "arcana_target_")) {
            TrainingTarget target{};
            target.body = info.body;
            target.name = info.name;
            m_targets.push_back(std::move(target));
        } else if (info.colliderIndex == 0u && startsWith(info.name, "arcana_emitter_")) {
            Emitter emitter{};
            emitter.body   = info.body;
            emitter.name   = info.name;
            emitter.caster = kFirstEmitterCaster + static_cast<CasterId>(m_emitters.size());
            Vec3 forward   = body->rotation.rotate({0.0f, 0.0f, 1.0f});
            forward.y      = 0.0f;
            emitter.forward = forward.lengthSquared() > 1.0e-6f ? forward.normalized() : Vec3{0.0f, 0.0f, 1.0f};
            const f32 depth = body->collider.type == ColliderType::Box ? body->collider.halfExtents.z : body->collider.radius;
            emitter.muzzle  = Vec3{body->position.x, bounds.min.y + 1.35f, body->position.z} + emitter.forward * (depth + 0.75f);
            emitter.sealed  = startsWith(info.name, "arcana_emitter_sealed");
            emitter.timer   = m_config.emitterFirstShot;
            m_emitters.push_back(std::move(emitter));
            // What a reflected slash comes back to: it counts the hits it takes.
            TrainingTarget target{};
            target.body = info.body;
            target.name = info.name;
            m_targets.push_back(std::move(target));
        } else if (info.colliderIndex == 0u && startsWith(info.name, "arcana_levitator_")) {
            Levitator levitator{};
            levitator.body   = info.body;
            levitator.name   = info.name;
            levitator.caster = kFirstLevitatorCaster + static_cast<CasterId>(m_levitators.size());
            levitator.anchor = {body->position.x, bounds.max.y + 0.2f, body->position.z};
            levitator.timer  = 1.0f;
            m_levitators.push_back(std::move(levitator));
        }
        if (info.role == SceneObjectRole::Dynamic && (startsWith(info.name, "arcana_") || startsWith(info.name, "arcane_"))) {
            m_props.push_back({info.body, body->position, body->rotation});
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
}

void ArcanaGame::resetExperiment() {
    m_arcana.clear();
    m_fighter.reset();
    m_feedback.clear();
    m_hold         = {};
    m_aimed        = {};
    m_charge       = 0.0f;
    m_strength     = 1.0f;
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
    say("experimentação reiniciada: manifestações encerradas, objetos de volta ao lugar");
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

void ArcanaGame::castSelected(const AimFrame& aim, CharacterController& character) {
    switch (m_ability) {
        case Ability::Telekinesis: {
            if (isHolding()) {
                m_arcana.end(m_hold, EndReason::Released, kPlayerCaster);
                m_hold = {};
                say("telecinese: objeto solto");
                return;
            }
            const BodyHandle target = pickTelekinesisTarget(aim, character);
            const RigidBody* body   = m_world->getBody(target);
            if (body == nullptr) {
                say("telecinese: nenhum objeto que se mova na mira");
                return;
            }
            const f32 distance = std::clamp((body->position - aim.eye).length(), m_config.holdMinDistance, m_config.holdMaxDistance);
            TelekinesisDesc desc{};
            desc.target    = target;
            desc.anchor    = aim.eye;
            desc.holdPoint = aim.eye + aim.direction * distance;
            const ManifestationHandle link = m_arcana.castTelekinesis(kPlayerCaster, desc);
            if (link.isNull()) {
                say("telecinese: fora de alcance");
                return;
            }
            m_hold         = link;
            m_holdDistance = distance;
            m_holdLocal    = (Quat::fromAxisAngle(aim.up, aim.yaw).conjugate() * body->rotation).normalized();
            m_holdManual   = Quat::identity();
            const f32 liftable = m_arcana.config().telekinesisMaxForce / std::max(m_world->config().gravity.length(), 0.1f);
            say(body->mass > liftable
                    ? std::format("telecinese: {:.0f} kg, pesado demais para erguer (arrasta)", body->mass)
                    : std::format("telecinese: segurando {:.0f} kg", body->mass));
            return;
        }
        case Ability::GravityField: {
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
            if (!m_arcana.castGravityField(kPlayerCaster, desc).isNull()) {
                say(std::format("campo de {} criado ({:.0f} s, raio {:.0f} m)", fieldVariantName(m_variant), desc.duration, desc.radius));
            }
            return;
        }
        case Ability::EnergySlash:
            return; // released by the sword: see updateSword
        case Ability::Enhancement:
            if (!m_arcana.castEnhancement(kPlayerCaster, m_config.enhancement).isNull()) {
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
            if (m_arcana.end(m_hold, EndReason::Released, kPlayerCaster)) {
                say("telecinese: objeto solto");
            }
            m_hold = {};
            return;
        case Ability::GravityField: {
            const u32 ended = m_arcana.endAll(kPlayerCaster, ManifestationKind::GravityField, EndReason::Released);
            say(ended > 0u ? std::format("{} campo(s) gravitacional(is) encerrado(s)", ended) : std::string("nenhum campo seu ativo"));
            return;
        }
        case Ability::EnergySlash:
            m_arcana.endAll(kPlayerCaster, ManifestationKind::EnergySlash, EndReason::Released);
            return;
        case Ability::Enhancement:
            if (m_arcana.endAll(kPlayerCaster, ManifestationKind::Enhancement, EndReason::Released) > 0u) {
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

// ---------------------------------------------------------------------------
// Sword
// ---------------------------------------------------------------------------
void ArcanaGame::updateSword(const PlayerCommands& commands, const AimFrame& aim, const CharacterController& character, bool castSlash,
                             f32 dt) {
    combat::SwordInput input{};
    input.lightPressed  = commands.lightAttack;
    input.heavyPressed  = commands.heavyAttack;
    input.arcanePressed = castSlash;
    input.guardHeld     = commands.guardHeld;
    m_fighter.update(input, swordFrame(aim), *m_world, character.queryFilter(), m_strength, dt);

    const combat::SwordConfig& cfg = m_fighter.config();
    for (const combat::MeleeHit& hit : m_fighter.hits()) {
        const combat::AttackConfig& atk = hit.attack == combat::AttackKind::Heavy ? cfg.heavy
                                        : hit.attack == combat::AttackKind::Arcane ? cfg.arcane : cfg.light;
        const f32 blow = hit.impulse > 0.0f ? hit.impulse : atk.impulse * m_strength; // what it would have given
        if (TrainingTarget* target = targetOf(hit.body)) {
            ++target->hits;
            target->lastImpulse = blow;
            target->sinceHit    = 0.0f;
            target->lastBy      = combat::attackKindName(hit.attack);
            say(std::format("{}: {} de {:.0f} N·s ({} golpes)", target->name, target->lastBy, blow, target->hits));
        }
        push(Feedback::Kind::MeleeHit, hit.point, hit.direction, blow);
    }

    // An artifact's blade acts on the manifestations it passes through.
    const ArtifactKind artifact = artifactOf(m_sword);
    if (artifact != ArtifactKind::None) {
        for (const Capsule& blade : m_fighter.sweeps()) {
            ArtifactSweep sweep{};
            sweep.artifact   = artifact;
            sweep.wielder    = kPlayerCaster;
            sweep.blade      = blade;
            sweep.redirect   = aim.direction;
            sweep.absorbRoom = absorbRoom();
            m_arcana.sweepArtifact(sweep);
            readEvents(); // the charge taken counts against the room of the next sample
        }
    }

    // What leaves the blade when the active window opens.
    const combat::SwordEvents& events = m_fighter.events();
    if (!events.activeStarted) {
        return;
    }
    f32 intensity = 0.0f;
    if (events.attack == combat::AttackKind::Arcane) {
        intensity = 1.0f;
    } else if (events.attack == combat::AttackKind::Heavy && m_sword == Sword::Absorber && m_config.allowDischarge &&
               m_charge >= m_config.dischargeMinimum) {
        intensity = 1.0f + 2.0f * m_charge / std::max(m_config.absorberCapacity, 1.0f);
        say(std::format("descarga: {:.0f} de energia liberados num corte de intensidade {:.1f}", m_charge, intensity));
        m_charge = 0.0f;
    }
    if (intensity > 0.0f) {
        EnergySlashDesc desc = m_config.slash;
        desc.origin          = aim.eye + aim.direction * 0.9f - aim.up * 0.15f;
        desc.direction       = aim.direction;
        desc.up              = aim.up;
        desc.intensity       = intensity;
        if (!m_arcana.castEnergySlash(kPlayerCaster, desc).isNull() && events.attack == combat::AttackKind::Heavy) {
            push(Feedback::Kind::Discharge, desc.origin, desc.direction, intensity);
        }
    }
}

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------
void ArcanaGame::updateEmitters(const CharacterController& character, f32 dt) {
    for (Emitter& emitter : m_emitters) {
        if (!m_world->isAlive(emitter.body)) {
            continue;
        }
        const Vec3 to     = character.center() - emitter.muzzle;
        const f32 along   = Vec3::dot(to, emitter.forward);
        const Vec3 across = to - emitter.forward * along;
        const bool inLane = along >= m_config.laneStart && along <= m_config.laneLength &&
                            std::hypot(across.x, across.z) <= m_config.laneHalfWidth && std::fabs(across.y) < 3.0f;
        if (!inLane) {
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

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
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
                    if (event.actor == kPlayerCaster) {
                        m_charge = std::min(m_charge + event.magnitude, m_config.absorberCapacity);
                    }
                    say(std::format("absorção: {} absorvida, carga {:.0f}/{:.0f}", manifestationKindName(event.kind), m_charge,
                                    m_config.absorberCapacity));
                    push(Feedback::Kind::Absorbed, event.position, event.direction, event.magnitude);
                } else if (event.kind == ManifestationKind::Telekinesis && event.owner == kPlayerCaster &&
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
                if (TrainingTarget* target = targetOf(event.body)) {
                    ++target->hits;
                    target->lastImpulse = event.magnitude > 0.0f ? event.magnitude
                                                                 : m_arcana.config().slashBodyImpulse; // nominal, per unit of intensity
                    target->sinceHit    = 0.0f;
                    target->lastBy      = event.owner != event.source ? "corte refletido" : "corte de energia";
                    say(std::format("{}: {} ({} golpes)", target->name, target->lastBy, target->hits));
                }
                push(Feedback::Kind::SlashImpact, event.position, event.direction, event.magnitude);
                break;
            case EventType::SlashHitCharacter:
                say(std::format("atingido por um corte de energia ({:.0f} N·s)", event.magnitude));
                push(Feedback::Kind::PlayerHit, event.position, event.direction, event.magnitude);
                break;
            case EventType::SlashBlocked:
                say(std::format("defesa: corte aparado ({:.0f} N·s passaram)", event.magnitude));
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
void ArcanaGame::tick(const PlayerCommands& commands, const AimFrame& aimIn, CharacterController& character, f32 dt) {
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
    m_aim         = aim;
    m_time       += dt;
    m_messageAge += dt;
    for (TrainingTarget& target : m_targets) {
        target.sinceHit += dt;
    }

    if (commands.resetExperiment) {
        resetExperiment();
    }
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
            if (const RigidBody* body = m_world->getBody(target)) {
                say(std::format("arremesso: {:.0f} kg a {:.1f} m/s", body->mass, body->linearVelocity.length()));
            }
        }
        m_hold = {};
    }
    updateHold(commands, aim, character, dt);

    m_aimed        = (m_ability == Ability::Telekinesis && !isHolding()) ? pickTelekinesisTarget(aim, character) : BodyHandle{};
    m_fieldPreview = m_ability == Ability::GravityField ? fieldCenter(aim, character) : Vec3::zero();

    const Manifestation* enhancement = m_arcana.get(m_arcana.find(kPlayerCaster, ManifestationKind::Enhancement));
    m_strength = enhancement != nullptr ? enhancement->strengthScale : 1.0f;

    updateSword(commands, aim, character, castSlash, dt);
    updateEmitters(character, dt);
    updateLevitators(dt);

    CharacterLink link{};
    link.controller       = &character;
    link.caster           = kPlayerCaster;
    link.guard.active     = m_fighter.isGuarding();
    link.guard.artifact   = artifactOf(m_sword);
    link.guard.direction  = aim.direction;
    link.guard.absorbRoom = absorbRoom();
    m_arcana.update(dt, link);
    readEvents();
}

std::string ArcanaGame::describe(const PhysicsWorld& world) const {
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
    }

    std::string active;
    if (const Manifestation* held = m_arcana.get(m_hold)) {
        const RigidBody* body = world.getBody(held->target);
        active += std::format("segurando {:.0f} kg a {:.1f} m, força {:.0f}%{}", body != nullptr ? body->mass : 0.0f, m_holdDistance,
                              100.0f * std::min(held->load, 1.0f), held->load > 1.0f ? " (no limite)" : "");
    } else if (!m_aimed.isNull()) {
        if (const RigidBody* body = world.getBody(m_aimed)) {
            active += std::format("na mira: {:.0f} kg", body->mass);
        }
    }
    const ArcanaStats& stats = m_arcana.stats();
    const u32 fields         = stats.active[static_cast<usize>(ManifestationKind::GravityField)];
    if (fields > 0u) {
        active += std::format("{}campos {} ({} corpos sob efeito)", active.empty() ? "" : "  ·  ", fields, stats.bodiesUnderFields);
    }
    if (const Manifestation* boost = m_arcana.get(m_arcana.find(kPlayerCaster, ManifestationKind::Enhancement))) {
        active += std::format("{}aprimorado por mais {:.1f} s", active.empty() ? "" : "  ·  ", std::max(boost->duration - boost->age, 0.0f));
    }
    const u32 slashes = stats.active[static_cast<usize>(ManifestationKind::EnergySlash)];
    if (slashes > 0u) {
        active += std::format("{}cortes em voo {}", active.empty() ? "" : "  ·  ", slashes);
    }
    if (m_messageAge < 5.0f && !m_message.empty()) {
        active += std::format("{}> {}", active.empty() ? "" : "  ·  ", m_message);
    }
    if (active.empty()) {
        active = "F conjura · H encerra · clique ataca · botão direito defende · 0 reinicia a experimentação";
    }
    return selection + "\n" + active;
}

} // namespace agi::sandbox
