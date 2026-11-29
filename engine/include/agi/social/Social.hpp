#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/identity/Identity.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/RigidBody.hpp" // BodyHandle: how a witness is found and what does not block its view

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace agi {
class PhysicsWorld;
}

// AGI Social (v0.6.5): what happened, who knows it, what they make of it.
//
// Seven things are kept apart, on purpose:
//
//   event        what objectively happened (Event): a kind, who did it, to
//                whom or to what, where, when. Recorded once by whoever knows
//                it happened (the game, from authoritative results), never
//                changed by what anybody believes. EventId is never reused.
//   perception   who could have noticed it, decided when it is recorded and
//                only then: distance, field of view, a ray against the physics
//                world for occlusion, how far the perceiver can tell who did
//                it, and (prepared, off by default) hearing by plain radius.
//                Candidates come from one spatial query of the physics world:
//                nothing scans every pair, nothing runs per tick.
//   knowledge    what one mind holds about one event (Knowledge): how it
//                learned it (seen, felt, heard, done, told), how sure it is that
//                it happened, and claims about who did it, each with its
//                support, the first-hand sources at its root and the
//                informants it came through.
//   belief       what the mind makes of its claims now (Belief): confirmed by
//                its own eyes, believed, contested, unconfirmed, or "someone".
//                Derived, deterministic, recomputed only when the knowledge
//                changes.
//   opinion      what one mind thinks of somebody (Opinion): the sum of what
//                each believed deed is worth to *that* mind (its Values, its
//                regard for whoever the deed was done to, the groups involved
//                and its respect for the law). Two minds that know the same
//                thing can judge it in opposite ways; a mind that knows
//                nothing thinks nothing.
//   law          the rules of a place (Jurisdiction): which kinds of act are a
//                crime there and under what circumstances they are not.
//                Legality is judged from the event and the rules, never stored
//                in the event, and is only one of the things a mind weighs.
//   rumour       a mind telling another what it believes (tell, share) or
//                asserting something, true or not (assertClaim). Confidence
//                decays per step, a chain has a maximum length, a story never
//                comes back to reinforce its own source, and the same
//                first-hand source counts once however many mouths it passed
//                through. Rumours change knowledge, never events.
//
// What anybody "owes" or "is wanted for" is asked of the minds of an
// authority (lawStanding), never kept as a number everybody can read. Karma
// (tallyKarma) is an experimental projection of the objective record for
// designers: nothing here reads it.
//
// Depends on core, math, identity and the physics world's queries. It knows
// no combatant, item, scene, window or game rule: the game records what
// happened, positions the minds and asks. Every answer is returned by the call
// that produced it; nothing here travels through an event queue. Main thread
// only. Every number in SocialConfig is an experimental default to be judged
// by playing. Rules and limits: docs/V0_6_5_IDENTITY_AND_KARMA.md.
namespace agi::social {

using identity::CharacterId;
using identity::GroupId;
using identity::kNoCharacter;
using identity::kNoGroup;

using EventId = u32;
inline constexpr EventId kNoEvent = 0;

// Where something happened, as the game divides the world into places with
// rules. 0: nowhere in particular (no jurisdiction).
using RegionId = u16;
inline constexpr RegionId kNoRegion = 0;

// ---------------------------------------------------------------------------
// Kinds of event
// ---------------------------------------------------------------------------
// A kind is a small stable number (saves name it). The first ones are
// defined by the module; a game adds its own from kFirstCustomKind.
using KindId = u8;
inline constexpr KindId kNoKind             = 0;
inline constexpr KindId kAssault            = 1;
inline constexpr KindId kKill               = 2;
inline constexpr KindId kTheft              = 3;
inline constexpr KindId kHelp               = 4;
inline constexpr KindId kProtection         = 5;
inline constexpr KindId kPropertyDamage     = 6;
inline constexpr KindId kPropertyReturn     = 7;
inline constexpr KindId kFirstCustomKind    = 32;
inline constexpr usize  kMaxKinds           = 64;

// What a kind of act is worth on each axis a mind can care about. Negative:
// a wrong; positive: a good. Per occurrence, before the mind's own weights.
struct MoralImpact {
    f32 harm{0.0f};     // to a body
    f32 property{0.0f}; // to what somebody owns
    f32 care{0.0f};     // for somebody's wellbeing
};

struct KindDef {
    KindId      id{kNoKind};
    std::string name;
    MoralImpact impact{};
    f32  visibility{1.0f};  // share of a perceiver's sight range at which it is noticed (theft is discreet)
    f32  loudness{0.0f};    // metres it carries to a perceiver of hearing 1 (0: silent)
    f32  mergeWindow{0.0f}; // seconds within which the same act on the same subject is one event (0: never)
    bool violent{false};    // circumstances of provocation apply (self-defence, defence of another)
    bool needsSubject{false};
};

// Circumstances. Sanctioned is the caller's to say (a duel agreed to, a
// sparring match); the others are found by the module in its own record.
inline constexpr u8 kCircSanctioned     = 1u << 0;
inline constexpr u8 kCircSelfDefence    = 1u << 1; // the subject assaulted the actor first, recently
inline constexpr u8 kCircDefenceOfOther = 1u << 2; // the subject was assaulting somebody else, recently

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
struct EventDesc {
    KindId      kind{kNoKind};
    CharacterId actor{kNoCharacter};
    CharacterId subject{kNoCharacter}; // to whom (the victim, the one helped or protected)
    CharacterId owner{kNoCharacter};   // whose property, for theft, damage and return
    u64         object{0};             // what (an inventory::ItemId, a body's bits: the game's number)
    RegionId    region{kNoRegion};
    math::Vec3  position{};            // where it happened (what a perceiver must see)
    math::Vec3  actorPoint{};          // where the actor was (what a perceiver must see to tell who)
    f32         magnitude{0.0f};       // health taken or given, value of what was taken: told, not weighed
    f32         concealment{0.0f};     // [0, 1): share of identification range lost (a hood, the dark)
    u8          circumstances{0};      // kCircSanctioned only; the rest is found
    u64         key{0};                // the act's identity: an event with the same key is a Duplicate (0: none)
    // Bodies that are part of the act (the actor's, the subject's, the
    // object's): they do not block a perceiver's view of it. Not kept.
    std::span<const BodyHandle> involved{};
};

struct Event {
    EventId     id{kNoEvent};
    KindId      kind{kNoKind};
    u8          circumstances{0};
    RegionId    region{kNoRegion};
    CharacterId actor{kNoCharacter};
    CharacterId subject{kNoCharacter};
    CharacterId owner{kNoCharacter};
    CharacterId protectedOne{kNoCharacter}; // with kCircDefenceOfOther: whom the subject was assaulting
    u64         object{0};
    u64         key{0};
    math::Vec3  position{};
    f64         time{0.0};
    f64         lastTime{0.0}; // of the last occurrence merged into it
    f32         magnitude{0.0f};
    u32         count{1};      // occurrences merged into it
    EventId     related{kNoEvent}; // a return names the theft it answers
};

enum class RecordStatus : u8 {
    Recorded,
    Merged,         // one more occurrence of an event inside its merge window
    Duplicate,      // its key, or the same theft by the same taker, is already recorded: nothing changed
    InvalidKind,
    InvalidActor,   // unknown, deceased or removed (the dead do not act)
    InvalidSubject, // unknown or removed, missing where the kind needs one, or the actor itself
    InvalidValue,   // a number that is not finite, a concealment outside [0, 1)
    Full            // the record is at kMaxEvents: refused, and counted; nothing is dropped silently
};
[[nodiscard]] std::string_view recordStatusName(RecordStatus status) noexcept;

struct RecordResult {
    RecordStatus status{RecordStatus::InvalidKind};
    EventId      event{kNoEvent};
    u8           circumstances{0};
    CharacterId  protectedOne{kNoCharacter};
    u16          learned{0};  // minds that learned of it in this call
    u16          occluded{0}; // perceivers in range and in view whose line of sight was blocked
    [[nodiscard]] bool recorded() const noexcept { return status == RecordStatus::Recorded || status == RecordStatus::Merged; }
};

// ---------------------------------------------------------------------------
// Minds: perception, values, knowledge, opinions
// ---------------------------------------------------------------------------
struct Perception {
    BodyHandle body{};                 // what the spatial query finds; ignored by its own rays
    math::Vec3 eye{};
    math::Vec3 forward{0.0f, 0.0f, 1.0f};
    f32 sightRange{20.0f};             // metres
    f32 fovCos{0.5736f};               // cos of half the field of view (110 degrees)
    f32 identifyRange{12.0f};          // metres within which it tells who the actor is
    f32 hearing{0.0f};                 // multiplier of a kind's loudness (0: prepared, not used)
};

// What a mind cares about: the contract a personality will fill. Weights in
// [-2, 2]; a negative one approves what others condemn.
struct Values {
    f32 harm{1.0f};
    f32 property{1.0f};
    f32 care{1.0f};
    f32 law{0.5f};     // respect for the rules of the place (negative: contempt)
    f32 loyalty{0.5f}; // weight of a shared group
};

enum class Sense : u8 { Seen, Felt, Heard, Done, Told };
[[nodiscard]] std::string_view senseName(Sense sense) noexcept;

enum class Belief : u8 {
    Confirmed,   // the mind saw who did it
    Believed,    // a claim with enough support and no close rival
    Contested,   // two claims too close to tell apart
    Unconfirmed, // a claim too weak to act on
    Unknown      // it knows it happened, not who did it
};
[[nodiscard]] std::string_view beliefName(Belief belief) noexcept;

inline constexpr usize kMaxClaims  = 3; // per piece of knowledge
inline constexpr usize kMaxSources = 4; // first-hand roots and informants kept per piece and per claim

struct Claim {
    CharacterId actor{kNoCharacter};
    f32  support{0.0f}; // [0, 1]
    bool direct{false}; // the mind's own eyes
    u8   originCount{0};
    std::array<CharacterId, kMaxSources> origins{}; // first-hand sources this claim rests on
};

struct Knowledge {
    EventId     event{kNoEvent};
    Sense       sense{Sense::Told}; // how it was first learned
    u8          hops{0};            // steps from a first-hand source (0: first-hand)
    u8          claimCount{0};
    u8          informantCount{0};
    u8          originCount{0};
    f64         learnedAt{0.0};
    f32         happened{0.0f};     // [0, 1]: how sure the mind is that it happened at all
    std::array<Claim, kMaxClaims>         claims{};
    std::array<CharacterId, kMaxSources> informants{}; // who told it
    std::array<CharacterId, kMaxSources> origins{};    // first-hand sources of the whole story
    // Derived (deriveBelief), kept so that a change can be undone exactly:
    Belief      belief{Belief::Unknown};
    CharacterId believed{kNoCharacter};
    f32         contribution{0.0f};     // what it adds to the opinion of `contributedTo`
    CharacterId contributedTo{kNoCharacter};
};

struct Opinion {
    CharacterId about{kNoCharacter};
    f32         standing{0.0f}; // sum of contributions (presented clamped to [-100, 100])
    u16         deeds{0};       // pieces of knowledge contributing to it
};

struct MindDesc {
    CharacterId id{kNoCharacter};
    Values      values{};
    Perception  perception{};
};

// What happened to one perceiver when an event was recorded (for tests and
// the bench; never read by a rule).
enum class WitnessOutcome : u8 { Identified, SawUnidentified, Felt, Heard, OutOfRange, OutOfView, Occluded, Inactive };
[[nodiscard]] std::string_view witnessOutcomeName(WitnessOutcome outcome) noexcept;
struct WitnessEntry {
    CharacterId    who{kNoCharacter};
    WitnessOutcome outcome{WitnessOutcome::OutOfRange};
    f32            distance{0.0f};
};

// ---------------------------------------------------------------------------
// Rumours
// ---------------------------------------------------------------------------
enum class TellStatus : u8 {
    Told,         // the listener learned of it
    Reinforced,   // it knew; a new first-hand source supports it now
    Echo,         // it knew, from the same first-hand sources: nothing gained
    Duplicate,    // this speaker had already told it
    Circular,     // the listener is where the story came from
    TooWeak,      // below minConfidence when it would arrive
    TooFar,       // past maxHops
    NotKnown,     // the speaker knows nothing of it
    UnknownEvent,
    InvalidSpeaker,
    InvalidListener,
    Full          // the listener's memory is full of stronger things
};
[[nodiscard]] std::string_view tellStatusName(TellStatus status) noexcept;

struct ShareResult {
    u16 told{0};
    u16 reinforced{0};
    u16 unchanged{0}; // echo, duplicate, circular
    u16 refused{0};   // too weak, too far, full
};

// ---------------------------------------------------------------------------
// Law
// ---------------------------------------------------------------------------
enum class Verdict : u8 { Lawful, Offence, Crime };
[[nodiscard]] std::string_view verdictName(Verdict verdict) noexcept;

struct LawRule {
    KindId  kind{kNoKind};
    Verdict verdict{Verdict::Crime};
    f32     fine{0.0f};
    f32     severity{1.0f};        // how much a law-abiding mind holds it against the actor
    u8      lawfulWhen{0};         // any of these circumstances makes it lawful
    GroupId lawfulAgainst{kNoGroup}; // and so does a subject (or owner) of this group
};

struct Jurisdiction {
    RegionId             region{kNoRegion};
    std::string          name;
    GroupId              authority{kNoGroup}; // whose members' knowledge decides what the law knows
    std::vector<LawRule> rules;
};

struct Judgement {
    Verdict             verdict{Verdict::Lawful};
    f32                 fine{0.0f};
    f32                 severity{0.0f};
    const Jurisdiction* where{nullptr}; // null: no rules there
};

// What the authority of a place knows against somebody: only crimes one of
// its active members believes (Believed or Confirmed) that person committed.
struct LawStanding {
    u32 crimes{0};
    f32 fines{0.0f};
};

// What a group's members think of somebody, on average, among those who think
// anything at all.
struct GroupStanding {
    f32 mean{0.0f};
    u16 aware{0};   // members with an opinion
    u16 members{0}; // active members
};

// ---------------------------------------------------------------------------
// Property
// ---------------------------------------------------------------------------
// Ownership is a social fact; possession is the inventory's. A record names
// an object, its owner, and who took it without right (until it is returned).
struct Property {
    u64         object{0};
    CharacterId owner{kNoCharacter};
    CharacterId takenBy{kNoCharacter};
    EventId     theft{kNoEvent};
};

// ---------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------
enum class RestoreStatus : u8 {
    Ok,
    TooShort,
    BadMagic,
    BadVersion,
    BadChecksum,
    BadLayout,      // a count past this build's limits, or bytes left over
    UnknownCharacter,
    UnknownKind,
    UnknownEvent,   // knowledge of an event that is not in the record
    Duplicate,      // an id twice, or out of order
    InvalidValue
};
[[nodiscard]] std::string_view restoreStatusName(RestoreStatus status) noexcept;

// ---------------------------------------------------------------------------
// Configuration
// ---------------------------------------------------------------------------
struct SocialConfig {
    u32 maxEvents{4096};
    u32 maxKnowledge{128}; // per mind
    u32 maxOpinions{64};   // per mind
    u8  maxHops{3};
    f32 hopDecay{0.8f};          // confidence kept per step of a rumour
    f32 minConfidence{0.15f};    // below this a rumour is not taken in
    f32 trustBase{0.7f};         // of a stranger
    f32 trustSpread{0.3f};       // per 100 points of opinion of the speaker, and per unit of group regard
    f32 trustMin{0.2f};
    f32 believeThreshold{0.5f};
    f32 contestMargin{0.25f};
    f32 contestFloor{0.2f};
    f32 heardConfidence{0.6f};
    f32 sightTolerance{0.35f};   // metres short of the target a ray may stop and still see it
    f32 deedScale{25.0f};        // opinion points per unit of moral weight
    f32 lawScale{10.0f};         // opinion points per unit of severity x respect for the law
    f32 selfFactor{2.0f};        // what is done to oneself weighs this much more
    f32 selfDefenceFactor{0.15f};
    f32 defenceOfOtherFactor{0.25f};
    f32 sanctionedFactor{0.1f};
    f32 provocationWindow{30.0f}; // seconds an assault justifies an answer
};

// ---------------------------------------------------------------------------
// The social world
// ---------------------------------------------------------------------------
class SocialWorld final : public NonCopyable {
public:
    // `registry` must outlive this object. The built-in kinds are defined.
    explicit SocialWorld(identity::Registry& registry, const SocialConfig& config = {});

    [[nodiscard]] identity::Registry& registry() noexcept { return *m_registry; }
    [[nodiscard]] const identity::Registry& registry() const noexcept { return *m_registry; }
    [[nodiscard]] const SocialConfig& config() const noexcept { return m_config; }

    // ---- Content ----------------------------------------------------------------
    // False for kind 0, a kind defined before, an id past kMaxKinds, an empty
    // name or a number that is not finite.
    bool defineKind(const KindDef& def);
    [[nodiscard]] const KindDef* kind(KindId id) const noexcept;
    // False for region 0, a region defined before, a rule for an unknown kind.
    bool defineJurisdiction(Jurisdiction jurisdiction);
    [[nodiscard]] const Jurisdiction* jurisdiction(RegionId region) const noexcept;
    // How two groups regard each other, in [-1, 1], both ways. A group's
    // regard for itself is its members' loyalty (Values::loyalty).
    bool setGroupRegard(GroupId a, GroupId b, f32 regard);
    [[nodiscard]] f32 groupRegard(GroupId a, GroupId b) const noexcept;

    // ---- Minds --------------------------------------------------------------------
    // A character that perceives, knows and judges. False for a character the
    // registry does not have, a removed one, one that has a mind already, or
    // a perception number that is not finite.
    bool addMind(const MindDesc& desc);
    [[nodiscard]] bool hasMind(CharacterId id) const noexcept { return mind(id) != nullptr; }
    // Where it is and where it looks (the game calls this when it moves; a
    // reload gives a new body).
    bool setPerception(CharacterId id, const Perception& perception);
    [[nodiscard]] const Perception* perception(CharacterId id) const noexcept;
    [[nodiscard]] const Values* values(CharacterId id) const noexcept;

    // The identity leaves the world: Deceased (no longer perceives, speaks or
    // learns; what it knows stays) or Removed (a tombstone: its knowledge and
    // opinions are forgotten; others remember it). Revive undoes Deceased.
    bool decease(CharacterId id);
    bool revive(CharacterId id);
    bool retire(CharacterId id);

    // ---- What happened ------------------------------------------------------------
    // Records an act and lets whoever could notice it notice it, now. With no
    // physics world attached only the subject (felt) and the actor (done) learn.
    RecordResult record(const EventDesc& desc);
    [[nodiscard]] const Event* event(EventId id) const noexcept;
    [[nodiscard]] std::span<const Event> events() const noexcept { return m_events; }
    // Perceivers considered by the last record() call, in id order.
    [[nodiscard]] std::span<const WitnessEntry> lastWitnesses() const noexcept { return m_witnesses; }
    void attachPhysics(const PhysicsWorld* world) noexcept { m_physics = world; }

    // ---- Property -------------------------------------------------------------------
    bool setOwner(u64 object, CharacterId owner);
    [[nodiscard]] const Property* property(u64 object) const noexcept;
    [[nodiscard]] CharacterId ownerOf(u64 object) const noexcept;
    [[nodiscard]] std::span<const Property> properties() const noexcept { return m_property; }
    // Forgets ownership of every object for which `keep` is false (objects of
    // a world that was cleared). Returns how many were forgotten.
    template <class Keep>
    usize retainProperty(Keep&& keep) {
        const usize before = m_property.size();
        std::erase_if(m_property, [&](const Property& p) { return !keep(p.object); });
        return before - m_property.size();
    }

    // ---- Knowledge -------------------------------------------------------------------
    [[nodiscard]] std::span<const Knowledge> knowledge(CharacterId id) const noexcept;
    [[nodiscard]] const Knowledge* knows(CharacterId id, EventId event) const noexcept;
    [[nodiscard]] std::span<const Opinion> opinions(CharacterId id) const noexcept;
    // 0 for somebody the mind has no opinion of (or no such mind).
    [[nodiscard]] f32 opinion(CharacterId of, CharacterId about) const noexcept;
    // How much `listener` would believe `speaker` now, in [trustMin, 1].
    [[nodiscard]] f32 trust(CharacterId listener, CharacterId speaker) const noexcept;
    [[nodiscard]] GroupStanding groupStanding(GroupId group, CharacterId about) const noexcept;

    // ---- Rumours ---------------------------------------------------------------------
    // The speaker tells what it believes of one event.
    TellStatus tell(CharacterId speaker, CharacterId listener, EventId event);
    // Up to `limit` of everything the speaker knows, in event order.
    ShareResult share(CharacterId speaker, CharacterId listener, u32 limit = 8);
    // The speaker asserts that `actor` did it, with the confidence it puts in
    // the telling, true or not (a mistake, a lie: deciding to lie is a
    // future mind's business). Its own knowledge does not change.
    TellStatus assertClaim(CharacterId speaker, CharacterId listener, EventId event, CharacterId actor, f32 confidence);

    // ---- Law ---------------------------------------------------------------------------
    [[nodiscard]] Judgement judge(const Event& event) const noexcept;
    [[nodiscard]] LawStanding lawStanding(RegionId region, CharacterId offender) const noexcept;

    // ---- Time and state --------------------------------------------------------------
    // The social clock (seconds): merge windows and provocation are measured by it.
    void advance(f64 dt) noexcept;
    [[nodiscard]] f64 now() const noexcept { return m_now; }
    // Forgets every event, piece of knowledge and opinion, and every theft
    // (owners stay). Event ids are still never issued twice.
    void clearRecord() noexcept;

    // Bytes for everything that is state: the clock, the events, property,
    // each mind's knowledge and the life state of every character. Content
    // (kinds, laws, minds, values, perception) is not in it.
    void save(std::vector<u8>& out) const;
    // Everything is checked before anything changes: on any status but Ok the
    // world is exactly as it was. Opinions are rebuilt from the knowledge.
    RestoreStatus restore(std::span<const u8> data);

    struct Stats {
        u32 refusedFull{0};       // events refused because the record was full
        u32 knowledgeEvicted{0};  // weaker pieces forgotten to make room for stronger ones
        u32 knowledgeRefused{0};  // pieces not taken in: memory full of stronger things
        u32 opinionsRefused{0};   // contributions not applied: no room for another opinion
    };
    [[nodiscard]] const Stats& stats() const noexcept { return m_stats; }

    static constexpr u32 kSaveMagic   = 0x53494741u; // "AGIS"
    static constexpr u16 kSaveVersion = 1;

private:
    struct Mind {
        CharacterId            id{kNoCharacter};
        Values                 values{};
        Perception             perception{};
        std::vector<Knowledge> knowledge; // sorted by event; capacity reserved at creation
        std::vector<Opinion>   opinions;  // sorted by about; capacity reserved at creation
    };
    struct BodyIndex {
        u64 body{0};
        u32 mind{0};
    };
    struct KeyIndex {
        u64     key{0};
        EventId event{kNoEvent};
    };
    struct Regard {
        GroupId a{kNoGroup}, b{kNoGroup}; // a < b
        f32     value{0.0f};
    };

    [[nodiscard]] Mind* mindMut(CharacterId id) noexcept;
    [[nodiscard]] const Mind* mind(CharacterId id) const noexcept;
    [[nodiscard]] Event* eventMut(EventId id) noexcept;
    [[nodiscard]] Knowledge* knowledgeMut(Mind& m, EventId event) noexcept;
    void reindexBodies();
    void perceive(const Event& ev, const EventDesc& desc, RecordResult& result);
    [[nodiscard]] bool lineOfSight(const math::Vec3& from, const math::Vec3& to, BodyHandle self,
                                   std::span<const BodyHandle> involved) const noexcept;
    // Learns first-hand. Returns true if the mind did not know of it before.
    bool learnFirstHand(Mind& m, const Event& ev, Sense sense, f32 happened, CharacterId identified);
    // Takes in what a speaker says (an informant, a first-hand root, a claim).
    TellStatus hear(Mind& listener, CharacterId speaker, const Event& ev, f32 happened, u8 hops,
                    std::span<const CharacterId> origins, CharacterId actor, f32 support,
                    std::span<const CharacterId> claimOrigins);
    // Makes room for one more piece; false if the new one is not stronger than the weakest.
    [[nodiscard]] bool makeRoom(Mind& m, f32 strength);
    Knowledge& insertKnowledge(Mind& m, EventId event);
    void deriveBelief(Mind& m, Knowledge& k);
    [[nodiscard]] f32 valuation(const Mind& m, const Event& ev) const noexcept;
    [[nodiscard]] f32 regardFor(const Mind& m, CharacterId other) const noexcept;
    // Sets the standing of `about` to the sum of the contributions to it. False: no room for a new opinion.
    bool refreshOpinion(Mind& m, CharacterId about);
    void rebuildOpinions(Mind& m);
    void findCircumstances(const EventDesc& desc, u8& circumstances, CharacterId& protectedOne) const noexcept;

    identity::Registry*        m_registry;
    SocialConfig               m_config;
    const PhysicsWorld*        m_physics{nullptr};
    std::array<KindDef, kMaxKinds> m_kinds{};
    std::vector<Jurisdiction>  m_jurisdictions;
    std::vector<Regard>        m_regards;
    std::vector<Mind>          m_minds;     // sorted by id
    std::vector<BodyIndex>     m_bodies;    // sorted by body bits
    std::vector<Event>         m_events;    // sorted by id (ids only grow); capacity reserved
    std::vector<KeyIndex>      m_keys;      // sorted by key
    std::vector<Property>      m_property;  // sorted by object
    std::vector<WitnessEntry>  m_witnesses; // of the last record()
    std::vector<BodyHandle>    m_scratch;   // reused by the spatial query
    std::vector<u32>           m_candidates;
    f32                        m_maxSight{0.0f};   // over every mind: the radius of the witness query
    f32                        m_maxHearing{0.0f};
    EventId                    m_nextEvent{1};
    f64                        m_now{0.0};
    Stats                      m_stats{};
};

// ---------------------------------------------------------------------------
// Karma (experimental)
// ---------------------------------------------------------------------------
// The objective record of one actor's deeds on the three moral axes, with the
// crimes the law of each place would see in them. A designer's measure: no
// mind, opinion, law or rumour reads it, and nobody in the world knows it.
struct KarmaTally {
    f32 harm{0.0f};
    f32 property{0.0f};
    f32 care{0.0f};
    u32 deeds{0};
    u32 crimes{0};
};
[[nodiscard]] KarmaTally tallyKarma(const SocialWorld& world, CharacterId actor) noexcept;

} // namespace agi::social
