#include "VillageSociety.hpp"

#include "SocialText.hpp"
#include "agi/motion/CharacterController.hpp" // kCharacterCollisionCategory: the player's own capsule is not what it aims at

#include <algorithm>
#include <cmath>
#include <format>

namespace agi::sandbox {
namespace {

using identity::CharacterId;
using identity::kNoCharacter;
using math::Vec3;

// Below this share of its health a person accepts something that heals.
constexpr f32 kHurtShare = 0.7f;

} // namespace

VillageSociety::VillageSociety(PhysicsWorld& world, rpg::RpgWorld& rpg, inventory::InventoryWorld& inventory, CharacterId player)
    : m_world(&world), m_rpg(&rpg), m_inventory(&inventory), m_social(m_registry), m_player(player) {
    m_contentValid = registerSocialContent(m_registry, m_social, player);
    m_social.attachPhysics(&world);
    m_people.reserve(socialPeople().size());
    m_created.reserve(socialPeople().size());
}

// ---------------------------------------------------------------------------
// Scene
// ---------------------------------------------------------------------------
std::span<const VillageSociety::Created> VillageSociety::bind(std::span<const SceneBodyInfo> bodies, rpg::CombatantHandle player) {
    m_people.clear();
    m_created.clear();
    m_last         = {};
    m_playerBodies = {};
    m_registry.setActor(m_player, m_rpg->actorOf(player));
    for (const SceneBodyInfo& info : bodies) {
        const RigidBody* body = m_world->getBody(info.body);
        if (body == nullptr || info.colliderIndex != 0u) {
            continue;
        }
        const PersonInfo* who = nullptr;
        for (const PersonInfo& p : socialPeople()) {
            if (info.name == p.sceneName) {
                who = &p;
            }
        }
        if (who == nullptr) {
            continue;
        }
        // A new combatant plays the character; the character is who it was.
        // People do not mend by themselves on the bench, so what a test reads stays.
        rpg::CombatantDesc desc{};
        desc.base[static_cast<usize>(rpg::Stat::HealthRegen)] = -1000.0f;
        SocialPerson person{};
        person.id        = who->id;
        person.body      = info.body;
        person.combatant = m_rpg->create(desc);
        m_rpg->linkBody(person.combatant, info.body);
        m_registry.setActor(who->id, m_rpg->actorOf(person.combatant));
        const AABB bounds = body->collider.computeWorldAABB(body->position, body->rotation);
        person.eye        = {body->position.x, bounds.max.y - 0.12f, body->position.z};
        Vec3 forward      = body->rotation.rotate({0.0f, 0.0f, 1.0f});
        forward.y         = 0.0f;
        person.forward    = forward.lengthSquared() > 1.0e-6f ? forward.normalized() : Vec3{0.0f, 0.0f, 1.0f};
        social::Perception perception{};
        perception.body          = info.body;
        perception.eye           = person.eye;
        perception.forward       = person.forward;
        perception.sightRange    = who->sightRange;
        perception.identifyRange = who->identifyRange;
        if (!m_social.hasMind(who->id)) {
            m_social.addMind({who->id, who->values, perception});
        } else {
            m_social.setPerception(who->id, perception);
        }
        m_social.revive(who->id); // a new scene is the bench's new start: whoever had fallen stands again
        if (!m_inventory->exists(who->id)) {
            m_inventory->createHolder(who->id);
        }
        m_inventory->bind(who->id, *m_rpg, person.combatant);
        m_people.push_back(person);
        m_created.push_back({info.body, person.combatant});
    }
    std::sort(m_people.begin(), m_people.end(), [](const SocialPerson& a, const SocialPerson& b) noexcept { return a.id < b.id; });
    for (const SocialPerson& p : m_people) {
        startHealth(p);
    }
    // Who owns what: the scene's items are new records; what somebody
    // carries keeps its identity, and its owner.
    m_social.retainProperty([this](u64 item) { return carriedBySomebody(item); });
    for (const SceneBodyInfo& info : bodies) {
        for (const OwnedObject& owned : socialOwnedObjects()) {
            if (info.name == owned.sceneName) {
                if (const inventory::LooseItem* lying = m_inventory->looseOfBody(info.body)) {
                    m_social.setOwner(lying->id, owned.owner);
                }
            }
        }
    }
    return m_created;
}

bool VillageSociety::carriedBySomebody(inventory::ItemId item) const noexcept {
    if (m_inventory->item(m_player, item) != nullptr) {
        return true;
    }
    for (const PersonInfo& p : socialPeople()) {
        if (m_inventory->item(p.id, item) != nullptr) {
            return true;
        }
    }
    return false;
}

void VillageSociety::startHealth(const SocialPerson& person) {
    const PersonInfo* info = findPerson(person.id);
    if (info == nullptr || info->healthShare >= 1.0f) {
        return;
    }
    // The bench's wound: one path of damage, from nobody (no social fact).
    rpg::DamageRequest wound{};
    wound.target = person.combatant;
    wound.cause  = rpg::DamageCause::Fall;
    wound.add(rpg::DamageType::Blunt, m_rpg->resourceMax(person.combatant, rpg::Resource::Health) * (1.0f - info->healthShare));
    (void)m_rpg->applyDamage(wound);
}

void VillageSociety::setPlayerBodies(std::span<const BodyHandle> bodies) noexcept {
    m_playerBodies = {};
    for (usize i = 0; i < bodies.size() && i < m_playerBodies.size(); ++i) {
        m_playerBodies[i] = bodies[i];
    }
}

void VillageSociety::advance(f32 dt, const Vec3& playerEye) noexcept {
    m_social.advance(static_cast<f64>(dt));
    m_playerEye = playerEye;
}

void VillageSociety::reset() {
    for (const SocialPerson& p : m_people) {
        m_social.revive(p.id);
        startHealth(p); // the RPG core already made everybody whole: Hilda is hurt again
    }
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------
const SocialPerson* VillageSociety::person(CharacterId id) const noexcept {
    for (const SocialPerson& p : m_people) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

CharacterId VillageSociety::characterOf(rpg::CombatantHandle combatant) const noexcept {
    return combatant.isNull() ? kNoCharacter : m_registry.byActor(m_rpg->actorOf(combatant));
}

rpg::CombatantHandle VillageSociety::combatantOf(CharacterId id) const noexcept {
    const identity::Character* c = m_registry.find(id);
    return c != nullptr ? m_rpg->findByActor(c->actor) : rpg::CombatantHandle{};
}

Vec3 VillageSociety::eyeOf(CharacterId id) const noexcept {
    if (id == m_player) {
        return m_playerEye;
    }
    const SocialPerson* p = person(id);
    return p != nullptr ? p->eye : Vec3{};
}

std::span<const BodyHandle> VillageSociety::involved(CharacterId a, CharacterId b, BodyHandle extra) {
    usize n = 0;
    m_involved = {};
    for (const CharacterId id : {a, b}) {
        if (id == m_player) {
            for (const BodyHandle body : m_playerBodies) {
                if (!body.isNull() && n < m_involved.size()) {
                    m_involved[n++] = body;
                }
            }
        } else if (const SocialPerson* p = person(id); p != nullptr && n < m_involved.size()) {
            m_involved[n++] = p->body;
        }
    }
    if (!extra.isNull() && n < m_involved.size()) {
        m_involved[n++] = extra;
    }
    return {m_involved.data(), n};
}

void VillageSociety::keepLast(const social::RecordResult& result) {
    if (!result.recorded()) {
        return;
    }
    m_last.event        = result.event;
    m_last.status       = result.status;
    m_last.witnessCount = 0;
    for (const social::WitnessEntry& w : m_social.lastWitnesses()) {
        if (m_last.witnessCount < m_last.witnesses.size()) {
            m_last.witnesses[m_last.witnessCount++] = w;
        }
    }
}

social::RecordResult VillageSociety::record(social::EventDesc desc) {
    if (desc.involved.empty()) {
        desc.involved = involved(desc.actor, desc.subject != kNoCharacter ? desc.subject : desc.owner);
    }
    const social::RecordResult result = m_social.record(desc);
    keepLast(result);
    return result;
}

// ---------------------------------------------------------------------------
// Hooks
// ---------------------------------------------------------------------------
void VillageSociety::onDamage(const rpg::DamageRequest& request, const rpg::DamageResult& result, const Vec3& point) {
    if (result.status == rpg::DamageStatus::InvalidTarget || result.status == rpg::DamageStatus::InvalidRequest ||
        result.status == rpg::DamageStatus::Duplicate || result.status == rpg::DamageStatus::TargetDead) {
        return;
    }
    const CharacterId actor   = characterOf(!request.instigator.isNull() ? request.instigator : request.origin);
    const CharacterId subject = characterOf(request.target);
    if (actor == kNoCharacter || subject == kNoCharacter || actor == subject) {
        return; // between persons only: a blow to a training target or from an emitter is nobody's business
    }
    social::EventDesc d{};
    d.actor      = actor;
    d.subject    = subject;
    d.region     = regionAt(point);
    d.position   = point;
    d.actorPoint = eyeOf(actor);
    if (result.killed) {
        // The dead see nothing more: it falls before the act is known.
        m_social.decease(subject);
        d.kind      = social::kKill;
        d.magnitude = result.applied;
        d.involved  = involved(actor, subject);
        keepLast(m_social.record(d));
        return;
    }
    d.kind      = social::kAssault;
    d.magnitude = result.applied;
    d.involved  = involved(actor, subject);
    const social::RecordResult r = m_social.record(d);
    keepLast(r);
    if (r.recorded() && (r.circumstances & social::kCircDefenceOfOther) != 0u && r.protectedOne != actor) {
        // Striking the one who was beating somebody is protecting that somebody.
        social::EventDesc p = d;
        p.kind     = social::kProtection;
        p.subject  = r.protectedOne;
        p.involved = involved(actor, subject);
        (void)m_social.record(p);
    }
}

void VillageSociety::onObjectStruck(BodyHandle body, const Vec3& point, rpg::CombatantHandle by) {
    const inventory::LooseItem* lying = m_inventory->looseOfBody(body);
    const CharacterId actor           = characterOf(by);
    if (lying == nullptr || actor == kNoCharacter) {
        return;
    }
    const CharacterId owner = m_social.ownerOf(lying->id);
    if (owner == kNoCharacter || owner == actor) {
        return;
    }
    social::EventDesc d{};
    d.kind       = social::kPropertyDamage;
    d.actor      = actor;
    d.owner      = owner;
    d.object     = lying->id;
    d.region     = regionAt(point);
    d.position   = point;
    d.actorPoint = eyeOf(actor);
    d.involved   = involved(actor, owner, body);
    keepLast(m_social.record(d));
}

VillageSociety::PendingTake VillageSociety::beforeTake(inventory::ItemId item) const {
    PendingTake p{};
    const inventory::LooseItem* lying = m_inventory->loose(item);
    const CharacterId owner           = m_social.ownerOf(item);
    if (lying == nullptr || owner == kNoCharacter || owner == m_player) {
        return p;
    }
    const RigidBody* body         = m_world->getBody(lying->body);
    const inventory::ItemDef* def = m_inventory->catalog().find(lying->def);
    p.item     = item;
    p.owner    = owner;
    p.position = body != nullptr ? body->position : m_playerEye;
    p.body     = lying->body;
    p.value    = def != nullptr ? static_cast<f32>(def->value) : 0.0f;
    return p;
}

std::string VillageSociety::onTaken(const PendingTake& taken) {
    if (taken.owner == kNoCharacter) {
        return {};
    }
    const CharacterId owner = taken.owner;
    social::EventDesc d{};
    d.kind       = social::kTheft;
    d.actor      = m_player;
    d.owner      = owner;
    d.object     = taken.item;
    d.position   = taken.position; // where it lay: a witness sees the place, the body may be gone
    d.region     = regionAt(d.position);
    d.actorPoint = m_playerEye;
    d.magnitude  = taken.value;
    d.involved   = involved(m_player, owner, taken.body);
    const social::RecordResult r = m_social.record(d);
    keepLast(r);
    if (r.status == social::RecordStatus::Duplicate) {
        return std::format("ainda é de {}", m_registry.nameOf(owner));
    }
    return r.recorded() ? describeTheftForBench(*this, owner) : std::string{};
}

// ---------------------------------------------------------------------------
// Interaction
// ---------------------------------------------------------------------------
CharacterId VillageSociety::aimedPerson(const Vec3& eye, const Vec3& direction) const noexcept {
    if (m_people.empty() || direction.lengthSquared() < 1.0e-8f) {
        return kNoCharacter;
    }
    QueryFilter sight{};
    sight.maskBits       = ~kCharacterCollisionCategory; // as the crosshair finds items
    const RaycastHit hit = m_world->raycast(eye, direction.normalized(), kReach, sight);
    if (!hit.hit) {
        return kNoCharacter;
    }
    for (const SocialPerson& p : m_people) {
        if (p.body == hit.body) {
            return p.id;
        }
    }
    return kNoCharacter;
}

inventory::ItemId VillageSociety::returnable(CharacterId who) const noexcept {
    for (const inventory::CarriedItem& entry : m_inventory->items(m_player)) {
        const social::Property* owned = m_social.property(entry.id);
        if (owned != nullptr && owned->owner == who) {
            return entry.id;
        }
    }
    return inventory::kNoItem;
}

inventory::ItemId VillageSociety::remedy(const SocialPerson& p) const noexcept {
    const f32 health  = m_rpg->resource(p.combatant, rpg::Resource::Health);
    const f32 maximum = m_rpg->resourceMax(p.combatant, rpg::Resource::Health);
    if (!(maximum > 0.0f) || health >= kHurtShare * maximum) {
        return inventory::kNoItem;
    }
    for (const inventory::CarriedItem& entry : m_inventory->items(m_player)) {
        const inventory::ItemDef* def = m_inventory->catalog().find(entry.def);
        if (def != nullptr && def->kind == inventory::ItemKind::Consumable && def->consumable.restore[static_cast<usize>(rpg::Resource::Health)] > 0.0f) {
            return entry.id;
        }
    }
    return inventory::kNoItem;
}

SocialAction VillageSociety::offerFor(CharacterId who) const noexcept {
    const SocialPerson* p = person(who);
    if (p == nullptr || !m_registry.isActive(who) || !m_rpg->isAlive(p->combatant)) {
        return SocialAction::Refused;
    }
    if (returnable(who) != inventory::kNoItem) {
        return SocialAction::Returned;
    }
    return remedy(*p) != inventory::kNoItem ? SocialAction::Helped : SocialAction::Talked;
}

SocialOutcome VillageSociety::interact(CharacterId who) {
    SocialOutcome out{};
    const SocialPerson* p = person(who);
    if (p == nullptr) {
        out.text = "Ninguém ao alcance.";
        return out;
    }
    const std::string_view name = m_registry.nameOf(who);
    if (!m_registry.isActive(who) || !m_rpg->isAlive(p->combatant)) {
        out.text = std::format("{} está caído e não responde.", name);
        return out;
    }
    // 1. What was taken from them goes back to them.
    if (const inventory::ItemId id = returnable(who); id != inventory::kNoItem) {
        const inventory::GiveResult g = m_inventory->give(m_player, who, id);
        if (g.status != inventory::GiveStatus::Given) {
            out.text = std::format("{} não tem como receber isso agora ({}).", name, inventory::giveStatusName(g.status));
            return out;
        }
        const inventory::ItemDef* def = m_inventory->catalog().find(g.def);
        social::EventDesc d{};
        d.kind       = social::kPropertyReturn;
        d.actor      = m_player;
        d.subject    = who;
        d.owner      = who;
        d.object     = id;
        d.position   = p->eye;
        d.region     = regionAt(p->eye);
        d.actorPoint = m_playerEye;
        d.involved   = involved(m_player, who);
        keepLast(m_social.record(d));
        out.action      = SocialAction::Returned;
        out.handChanged = g.unequipped;
        out.text        = std::format("Você devolveu {} a {}.", def != nullptr ? std::string_view{def->name} : std::string_view{"o objeto"}, name);
        return out;
    }
    // 2. Something that heals, to one who is hurt.
    if (const inventory::ItemId cure = remedy(*p); cure != inventory::kNoItem) {
        const f32 maximum             = m_rpg->resourceMax(p->combatant, rpg::Resource::Health);
        const inventory::ItemDef* def = m_inventory->catalog().find(m_inventory->item(m_player, cure)->def);
        const inventory::GiveResult g = m_inventory->give(m_player, who, cure, 1u);
        if (g.given > 0u) {
            const inventory::UseResult used = m_inventory->use(who, g.item);
            const f32 restored              = used.restored[static_cast<usize>(rpg::Resource::Health)];
            social::EventDesc d{};
            d.kind       = social::kHelp;
            d.actor      = m_player;
            d.subject    = who;
            d.position   = p->eye;
            d.region     = regionAt(p->eye);
            d.actorPoint = m_playerEye;
            d.magnitude  = restored;
            d.involved   = involved(m_player, who);
            keepLast(m_social.record(d));
            out.action = SocialAction::Helped;
            out.text   = std::format("Você deu {} a {}: +{:.0f} de vida ({:.0f}/{:.0f}).", def->name, name, restored,
                                     m_rpg->resource(p->combatant, rpg::Resource::Health), maximum);
            return out;
        }
    }
    // 3. Words: what this person makes of the player, from what it knows.
    out.action = SocialAction::Talked;
    out.text   = greeting(*this, who);
    return out;
}

social::RestoreStatus VillageSociety::load(std::span<const u8> bytes) {
    const social::RestoreStatus status = m_social.restore(bytes);
    if (status == social::RestoreStatus::Ok) {
        m_last = {};
        // A person the save says had fallen lies as dead now; one it says stood is alive.
        for (const SocialPerson& p : m_people) {
            if (!m_registry.isActive(p.id) && m_rpg->isAlive(p.combatant)) {
                rpg::DamageRequest fall{};
                fall.target = p.combatant;
                fall.cause  = rpg::DamageCause::Fall;
                fall.add(rpg::DamageType::Blunt, m_rpg->resource(p.combatant, rpg::Resource::Health) + 1.0f);
                (void)m_rpg->applyDamage(fall);
            } else if (m_registry.isActive(p.id) && !m_rpg->isAlive(p.combatant)) {
                m_rpg->reset(p.combatant);
                startHealth(p);
            }
        }
    }
    return status;
}

} // namespace agi::sandbox
