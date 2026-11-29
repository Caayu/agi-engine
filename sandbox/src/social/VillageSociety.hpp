#pragma once

#include "SocialContent.hpp"
#include "agi/assets/SceneManifest.hpp" // SceneBodyInfo
#include "agi/identity/Identity.hpp"
#include "agi/inventory/Inventory.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include "agi/rpg/RpgWorld.hpp"
#include "agi/social/Social.hpp"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace agi::sandbox {

// Where the society of the village (v0.6.5) meets the rest of the game, and
// nothing else: who in the .scene is a person, which combatant plays them now,
// what each one perceives from where it stands, and the few results of the
// other systems that are social facts (a blow between two persons, a death,
// an owned thing taken, struck, returned, a person helped). The rules are
// agi::social's; the words are SocialText's; the bench actions are
// SocialBench's. ArcanaGame owns one of these and calls its hooks where the
// authoritative results are decided (resolve, the blade's hits on objects,
// taking an item); nothing here calls ArcanaGame.
//
// Persons are named social_person_<key> in the .scene (static bodies). A
// reload makes new combatants and bodies; the characters, what they know and
// what they think go on.
struct SocialPerson {
    identity::CharacterId id{identity::kNoCharacter};
    BodyHandle            body{};
    rpg::CombatantHandle  combatant{};
    math::Vec3            eye{};
    math::Vec3            forward{0.0f, 0.0f, 1.0f};
};

// What E on a person did.
enum class SocialAction : u8 { Refused, Talked, Returned, Helped };
struct SocialOutcome {
    SocialAction action{SocialAction::Refused};
    std::string  text;
    bool         handChanged{false}; // what the player held went away: the game re-reads its weapon
};

// The last act recorded, as the bench shows it: who could have noticed it and what each one did.
struct SocialRecordView {
    static constexpr usize kMaxWitnesses = 12;
    social::EventId     event{social::kNoEvent};
    social::RecordStatus status{social::RecordStatus::InvalidKind};
    u8                  witnessCount{0};
    std::array<social::WitnessEntry, kMaxWitnesses> witnesses{};
};

class VillageSociety {
public:
    VillageSociety(PhysicsWorld& world, rpg::RpgWorld& rpg, inventory::InventoryWorld& inventory, identity::CharacterId player);
    VillageSociety(const VillageSociety&)            = delete;
    VillageSociety& operator=(const VillageSociety&) = delete;

    [[nodiscard]] identity::Registry& registry() noexcept { return m_registry; }
    [[nodiscard]] const identity::Registry& registry() const noexcept { return m_registry; }
    [[nodiscard]] social::SocialWorld& world() noexcept { return m_social; }
    [[nodiscard]] const social::SocialWorld& world() const noexcept { return m_social; }
    [[nodiscard]] rpg::RpgWorld& rpg() noexcept { return *m_rpg; }
    [[nodiscard]] identity::CharacterId player() const noexcept { return m_player; }
    // False when the content was refused (a defect of the content, said once at start).
    [[nodiscard]] bool contentValid() const noexcept { return m_contentValid; }

    // ---- Scene -------------------------------------------------------------------
    struct Created {
        BodyHandle           body{};
        rpg::CombatantHandle combatant{};
    };
    // After a scene is loaded, the items of the inventory bound and the
    // player's combatant made: finds the persons, gives each a new combatant
    // linked to its body (alive, at the health the bench starts it with) and
    // a holder, places their eyes, and names who owns which item of the
    // scene. Returns the bodies and combatants made, for the game to bind
    // to matter and impacts as it does every combatant.
    std::span<const Created> bind(std::span<const SceneBodyInfo> bodies, rpg::CombatantHandle player);
    // The bodies of the player's character (they do not hide what the player does).
    void setPlayerBodies(std::span<const BodyHandle> bodies) noexcept;
    // Once per fixed tick: the social clock, and where the player's eyes are
    // (where a witness must look to tell who acted). Nothing else runs.
    void advance(f32 dt, const math::Vec3& playerEye) noexcept;
    // The bench's reset: every person alive and back where the experiment starts.
    void reset();

    // ---- Hooks (authoritative results of the other systems) ----------------------
    // A hit resolved by the RPG core: an assault when both ends are persons
    // (the player is one), a death when it killed, and the protection of
    // whoever the struck one was beating.
    void onDamage(const rpg::DamageRequest& request, const rpg::DamageResult& result, const math::Vec3& point);
    // A blow of `by` landed on a body that is no combatant: damage to property if it is somebody's.
    void onObjectStruck(BodyHandle body, const math::Vec3& point, rpg::CombatantHandle by);
    // Taking a loose item, in two steps: what it is and where it lies are
    // read before the inventory takes it (the body may go), and the theft is
    // recorded only once it was taken (a full bag takes nothing).
    struct PendingTake {
        inventory::ItemId     item{inventory::kNoItem};
        identity::CharacterId owner{identity::kNoCharacter}; // none: nobody else's, nothing to record
        math::Vec3            position{};
        BodyHandle            body{};
        f32                   value{0.0f};
    };
    [[nodiscard]] PendingTake beforeTake(inventory::ItemId item) const;
    // A theft if it was somebody else's. Returns what to tell the player ("" for nothing to say).
    std::string onTaken(const PendingTake& taken);

    // ---- Interaction ---------------------------------------------------------------
    // The person whose body the ray from `eye` along `direction` meets first, within reach.
    [[nodiscard]] identity::CharacterId aimedPerson(const math::Vec3& eye, const math::Vec3& direction) const noexcept;
    // E on a person: give back what was taken from them, give something that
    // heals to one who is hurt, or hear what they have to say.
    SocialOutcome interact(identity::CharacterId who);
    // What interact() would do for this person now (Refused: nobody there, or fallen). For the HUD's prompt.
    [[nodiscard]] SocialAction offerFor(identity::CharacterId who) const noexcept;

    // ---- Queries ---------------------------------------------------------------------
    [[nodiscard]] std::span<const SocialPerson> people() const noexcept { return m_people; }
    [[nodiscard]] const SocialPerson* person(identity::CharacterId id) const noexcept;
    [[nodiscard]] identity::CharacterId characterOf(rpg::CombatantHandle combatant) const noexcept;
    [[nodiscard]] rpg::CombatantHandle combatantOf(identity::CharacterId id) const noexcept;
    [[nodiscard]] const SocialRecordView& lastRecord() const noexcept { return m_last; }
    // Where a character's eyes are now (the player's, as the last tick said).
    [[nodiscard]] math::Vec3 eyeOf(identity::CharacterId id) const noexcept;
    [[nodiscard]] const rpg::RpgWorld& rpg() const noexcept { return *m_rpg; }
    [[nodiscard]] const inventory::InventoryWorld& inventory() const noexcept { return *m_inventory; }

    // Records an act the bench stages (it goes through the same witnesses).
    social::RecordResult record(social::EventDesc desc);

    // ---- Persistence -------------------------------------------------------------------
    // Events, knowledge, property and life states (agi::social's bytes).
    void save(std::vector<u8>& out) const { m_social.save(out); }
    social::RestoreStatus load(std::span<const u8> bytes);

    static constexpr f32 kReach = 3.4f; // metres: as far as E reaches an item

private:
    void startHealth(const SocialPerson& person);
    // Bodies that are part of an act between these two: never what hides it.
    std::span<const BodyHandle> involved(identity::CharacterId a, identity::CharacterId b, BodyHandle extra = {});
    void keepLast(const social::RecordResult& result);
    [[nodiscard]] bool carriedBySomebody(inventory::ItemId item) const noexcept;
    // What the player carries that is this person's (kNoItem: nothing).
    [[nodiscard]] inventory::ItemId returnable(identity::CharacterId who) const noexcept;
    // Something the player carries that heals, if this person is hurt (kNoItem: none, or not hurt).
    [[nodiscard]] inventory::ItemId remedy(const SocialPerson& person) const noexcept;

    PhysicsWorld*              m_world;
    rpg::RpgWorld*             m_rpg;
    inventory::InventoryWorld* m_inventory;
    identity::Registry         m_registry;
    social::SocialWorld        m_social; // after m_registry: it keeps a reference to it
    identity::CharacterId      m_player;
    bool                       m_contentValid{false};

    std::vector<SocialPerson>  m_people;
    std::vector<Created>       m_created;
    std::array<BodyHandle, 4>  m_playerBodies{};
    std::array<BodyHandle, 7>  m_involved{};
    math::Vec3                 m_playerEye{};
    SocialRecordView           m_last{};
};

} // namespace agi::sandbox
