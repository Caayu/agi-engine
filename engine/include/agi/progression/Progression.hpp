#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/Types.hpp"
#include "agi/identity/Identity.hpp"
#include "agi/rpg/RpgWorld.hpp"
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// AGI Organic Progression (v0.6.3): how a character becomes more than it was,
// by what it learns, practises and acquires. There is no global level and no
// class. What a character is, beyond the RPG core's attributes, is kept in
// four independent pieces of state and nothing else:
//
//   capacity     the permanent values of the RPG core's own stats: where the
//                character started (origin) plus what it developed since
//                (growth). RpgWorld stays the only authority on effective
//                values; this module writes Combatant::base and never reads
//                an effective value back.
//   proficiency  practice points per skill, earned from results of the
//                simulation. The level of a skill is derived from them.
//   knowledge    which techniques and principles the character understands.
//   unlocks      which capabilities it acquired, each of them once.
//
// Control (how precisely and steadily a skill is used), efficiency (what it
// costs) and mastery (how far a technique is developed) are not state: they
// are curves over the level of a skill and over what is known, defined per
// skill (AspectRule) and read by whoever applies them (factor()).
//
// Definitions (Catalog) are data the game registers once; state belongs to a
// character, named by a CharacterId that is not a runtime handle: it survives
// the destruction and re-creation of the combatant that plays the character,
// a scene reload and a save. Nothing here knows Arcana, Elements, a sword, a
// window or a scene: the game reports what happened (PracticeReport) from the
// authoritative results of those systems, and every answer is returned by the
// call that asked (PracticeAward, AcquireResult). No event queue is involved.
//
// The four paths of acquisition the game design names are, technically:
//   SourceKind::Capacity   a parcel of permanent capacity (a larger reserve)
//   SourceKind::Training   repeated, gated development of the body
//   SourceKind::Unique     a capability that exists once, never granted twice
//   SourceKind::Knowledge  a technique or a principle, taught
// Names, places, teachers and what each source means in the world are content
// and are not in this module.
//
// Every number in ProgressionConfig is an experimental default to be judged
// by playing. Formulas and limits: docs/V0_6_3_ORGANIC_PROGRESSION.md.
namespace agi::progression {

// Who a character is, for as long as the game exists. Chosen by the game or
// read from a save; never a handle, never reused for somebody else. 0: nobody.
// Since v0.6.5 it is the identity of agi::identity, the same number everywhere.
using CharacterId = identity::CharacterId;
inline constexpr CharacterId kNoCharacter = identity::kNoCharacter;

// What a definition is called by saves and by code: stable across versions of
// the content, unique inside its table. 0: none.
using DefId = u32;
inline constexpr DefId kNoDef = 0;

inline constexpr usize kMaxSkills     = 32;
inline constexpr usize kMaxKnowledge  = 64;  // one bit each in CharacterState::knowledge
inline constexpr usize kMaxUnlocks    = 64;  // one bit each in CharacterState::unlocks
inline constexpr usize kMaxSources    = 128;
inline constexpr usize kMaxCharacters = 256;
inline constexpr u8    kLevelLimit    = 30;  // ProgressionConfig::maxLevel is clamped to it
inline constexpr u32   kNoIndex       = 0xFFFFFFFFu;

// ---------------------------------------------------------------------------
// Definitions
// ---------------------------------------------------------------------------
// What the level of a skill can change about using it. Which of these a skill
// has at all is its definition: none is applied to every skill.
enum class Aspect : u8 {
    Cost,      // multiplies what an use costs when it begins (mana, stamina)
    Sustain,   // multiplies what keeping it up costs (per second, per point of work)
    Intensity, // multiplies the intensity of what is cast
    Duration,  // multiplies how long it lasts
    Capacity   // multiplies a capacity of the skill itself (what an artifact can hold)
};
inline constexpr usize kAspectCount = 5;

// factor = 1 + perLevel * level (+ what known principles add), never past
// `limit`: a cost reduced by 4% a level with limit 0.6 never costs less than
// 60%. A limit below 1 bounds a reduction, above 1 a gain.
struct AspectRule {
    Aspect aspect{Aspect::Cost};
    f32    perLevel{0.0f};
    f32    limit{1.0f};
};

// A skill: something practised. One track of proficiency.
struct SkillDef {
    static constexpr usize kMaxAspects = 3;

    DefId       id{kNoDef};
    std::string key;  // stable ASCII name, for tools and logs
    std::string name; // as shown
    // The fundamental attribute its practice develops, slowly (optional).
    bool        hasAttribute{false};
    rpg::Stat   attribute{rpg::Stat::Strength};
    f32         attributeShare{0.0f}; // of each practice point that also goes to that attribute's growth
    std::array<AspectRule, kMaxAspects> aspects{};
    u8          aspectCount{0};

    void aspect(Aspect which, f32 perLevel, f32 limit) noexcept {
        if (aspectCount < kMaxAspects) {
            aspects[aspectCount++] = {which, perLevel, limit};
        }
    }
};

enum class KnowledgeKind : u8 {
    Technique, // something that can be done once known (and, maybe, not yet well enough to do it)
    Principle  // an understanding that changes how a skill is used
};

struct KnowledgeDef {
    DefId         id{kNoDef};
    std::string   key;
    std::string   name;
    KnowledgeKind kind{KnowledgeKind::Technique};
    DefId         skill{kNoDef}; // Technique: what using it practises. Principle: what it improves
    // Technique: what using it asks beyond knowing it. Knowing is not being able.
    DefId         unlock{kNoDef}; // a capability that must have been acquired
    u8            minLevel{0};    // control: the level of `skill` it takes
    // Principle: added to the factor of this aspect of `skill`, inside the skill's limit.
    Aspect        aspect{Aspect::Cost};
    f32           bonus{0.0f};
};

// A capability that did not exist for the character before, acquired once.
struct UnlockDef {
    DefId       id{kNoDef};
    std::string key;
    std::string name;
};

enum class RequirementKind : u8 {
    SkillLevel,   // the level of skill `subject` is at least `value`
    Permanent,    // the permanent value of `stat` is at least `value` (temporary effects do not count)
    Knowledge,    // `subject` is known
    Unlock,       // `subject` was acquired
    TotalPractice // practice points earned in every skill together: at least value + perUse * (uses of this source so far)
};

struct Requirement {
    RequirementKind kind{RequirementKind::SkillLevel};
    DefId           subject{kNoDef};
    rpg::Stat       stat{rpg::Stat::Strength};
    f32             value{0.0f};
    f32             perUse{0.0f};
};

enum class GrantKind : u8 {
    Growth,    // permanent growth of `stat` by `amount`
    Knowledge, // `subject` becomes known
    Unlock,    // `subject` is acquired
    Practice   // `amount` practice points in skill `subject`: a lesson, outside the rules of practice
};

struct Grant {
    GrantKind kind{GrantKind::Growth};
    DefId     subject{kNoDef};
    rpg::Stat stat{rpg::Stat::Strength};
    f32       amount{0.0f};
};

enum class SourceKind : u8 { Capacity, Training, Unique, Knowledge };

// Something in the world a character can acquire from, a limited number of
// times. Identified by its DefId, never by the object that stands for it: a
// station that is destroyed and placed again is the same source.
struct SourceDef {
    static constexpr usize kMaxRequirements = 4;
    static constexpr usize kMaxGrants       = 4;

    DefId       id{kNoDef};
    std::string key;
    std::string name;
    SourceKind  kind{SourceKind::Knowledge};
    u16         maxUses{1}; // per character; at least 1
    std::array<Requirement, kMaxRequirements> requirements{};
    u8          requirementCount{0};
    std::array<Grant, kMaxGrants> grants{};
    u8          grantCount{0};

    void require(const Requirement& requirement) noexcept {
        if (requirementCount < kMaxRequirements) {
            requirements[requirementCount++] = requirement;
        }
    }
    void grant(const Grant& what) noexcept {
        if (grantCount < kMaxGrants) {
            grants[grantCount++] = what;
        }
    }
};

[[nodiscard]] Requirement requireLevel(DefId skill, u8 level) noexcept;
[[nodiscard]] Requirement requirePermanent(rpg::Stat stat, f32 value) noexcept;
[[nodiscard]] Requirement requireKnowledge(DefId knowledge) noexcept;
[[nodiscard]] Requirement requireUnlock(DefId unlock) noexcept;
[[nodiscard]] Requirement requirePractice(f32 points, f32 perUse = 0.0f) noexcept;
[[nodiscard]] Grant grantGrowth(rpg::Stat stat, f32 amount) noexcept;
[[nodiscard]] Grant grantKnowledge(DefId knowledge) noexcept;
[[nodiscard]] Grant grantUnlock(DefId unlock) noexcept;
[[nodiscard]] Grant grantPractice(DefId skill, f32 points) noexcept;

// The definitions of a game: registered once, read afterwards. Each add*
// returns false, and adds nothing, for an id that is 0 or already in that
// table, a full table, a number that is not finite or is out of its range, or
// a reference to a definition that is not registered yet (register skills,
// then unlocks, then knowledge, then sources).
class Catalog {
public:
    bool addSkill(const SkillDef& def);
    bool addUnlock(const UnlockDef& def);
    bool addKnowledge(const KnowledgeDef& def);
    bool addSource(const SourceDef& def);

    [[nodiscard]] std::span<const SkillDef> skills() const noexcept { return m_skills; }
    [[nodiscard]] std::span<const KnowledgeDef> knowledge() const noexcept { return m_knowledge; }
    [[nodiscard]] std::span<const UnlockDef> unlocks() const noexcept { return m_unlocks; }
    [[nodiscard]] std::span<const SourceDef> sources() const noexcept { return m_sources; }

    // Position in the table (the index CharacterState is laid out by), or kNoIndex.
    [[nodiscard]] u32 skillIndex(DefId id) const noexcept;
    [[nodiscard]] u32 knowledgeIndex(DefId id) const noexcept;
    [[nodiscard]] u32 unlockIndex(DefId id) const noexcept;
    [[nodiscard]] u32 sourceIndex(DefId id) const noexcept;
    [[nodiscard]] const SkillDef* skill(DefId id) const noexcept;
    [[nodiscard]] const KnowledgeDef* knowledgeDef(DefId id) const noexcept;
    [[nodiscard]] const UnlockDef* unlock(DefId id) const noexcept;
    [[nodiscard]] const SourceDef* source(DefId id) const noexcept;

private:
    std::vector<SkillDef>     m_skills;
    std::vector<KnowledgeDef> m_knowledge;
    std::vector<UnlockDef>    m_unlocks;
    std::vector<SourceDef>    m_sources;
};

// ---------------------------------------------------------------------------
// Rules
// ---------------------------------------------------------------------------
// Experimental rules. "Points" are practice points; seconds are simulated.
struct ProgressionConfig {
    // Levels of a skill. From level L to L + 1: levelBase * levelGrowth^L points.
    u8  maxLevel{10};
    f32 levelBase{100.0f};
    f32 levelGrowth{1.5f};

    // Practice. points = effort * stageWeight * pointsPerEffort
    //                    * challenge factor * repetition factor,
    // limited per action, then by how fresh the character is in that skill.
    f32 pointsPerEffort{10.0f};                       // one ordinary, effective use is effort 1
    // Attempt, Execution, Result. Only a result is practice by default: an
    // action that produced nothing valid is not rewarded, however often it
    // is repeated. A game that wants doing without achieving to count for a
    // little says how much here.
    std::array<f32, 3> stageWeight{0.0f, 0.0f, 1.0f};
    f32 maxEffort{4.0f};                              // of one report
    // Challenge is what was asked of the character over what it can do (1 at
    // its limit). factor = floor + (1 - floor) * challenge, in [floor, ceiling].
    f32 challengeFloor{0.15f};
    f32 challengeCeiling{1.25f};
    // One action (one cast, one hold, one blow) never gives more than this,
    // however long it stays active, and is remembered for actionMemory
    // seconds after its last report.
    f32 maxPointsPerAction{30.0f};
    f32 actionMemory{20.0f};
    // The same kind of thing done again and again. Each new action of a kind
    // (skill, context) the character did lately is worth repeatFalloff times
    // the one before, never less than repeatFloor; what it "did lately" fades
    // with the time constant repeatMemory. Sparse or varied practice is worth
    // more than hammering one thing.
    f32 repeatFalloff{0.85f};
    f32 repeatFloor{0.3f};
    f32 repeatMemory{30.0f};
    // Freshness, per skill: up to freshBudget points count in full; beyond
    // them a point counts tiredFactor. It comes back at freshPerSecond.
    f32 freshBudget{150.0f};
    f32 freshPerSecond{1.5f};
    f32 tiredFactor{0.25f};

    // Attributes from practice: a skill sends attributeShare of its points to
    // one attribute; each attributePointCost * attributeCostGrowth^n of them
    // is one permanent point, at most maxOrganicPoints per attribute.
    f32 attributePointCost{300.0f};
    f32 attributeCostGrowth{1.5f};
    u8  maxOrganicPoints{5};

    // Limits of permanent growth, per kind of stat (CharacterState::growth).
    f32 maxAttributeGrowth{30.0f}; // points on top of the origin, from every path together
    f32 maxResourceGrowth{300.0f}; // maximum health, mana, stamina
    f32 maxRegenGrowth{10.0f};     // points per second
    f32 maxArmorGrowth{200.0f};
    f32 maxScaleGrowth{0.5f};      // powers, sustain cost, speed, jump
    f32 maxResistGrowth{0.5f};

    // The most permanent growth this configuration allows for a stat.
    [[nodiscard]] f32 growthCap(rpg::Stat stat) const noexcept;
};

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
// Everything a character's progression is: what a save holds. Arrays by skill
// and by source are laid out by catalog index; read them through
// ProgressionWorld's queries, which take a DefId.
struct CharacterState {
    CharacterId id{kNoCharacter};
    std::array<f32, rpg::kStatCount> origin{};  // where it started: attributes, and what it innately has on top of the formulas
    std::array<f32, rpg::kStatCount> growth{};  // permanent development since then, >= 0
    std::array<f32, kMaxSkills>      points{};  // practice per skill
    std::array<f32, kMaxSkills>      fresh{};   // freshness left per skill
    std::array<f32, rpg::kAttributeCount> attributeMeter{}; // practice on its way to the next point of each attribute
    std::array<u8, rpg::kAttributeCount>  organicPoints{};  // attribute points that came from practice
    std::array<u16, kMaxSources>     sourceUses{};
    u64 knowledge{0};
    u64 unlocks{0};
    f64 totalPractice{0.0};
};

// What the character did, as the game saw it happen. The difference between
// the three stages is the difference between commanding, doing and achieving.
enum class PracticeStage : u8 {
    Attempt,   // the command was accepted and paid for: nothing is known of what it did
    Execution, // it ran, and reached nothing that matters (a bolt on bare rock, a blade through air)
    Result     // it had an effect the simulation confirms (a load carried, a target hurt, matter changed)
};

struct PracticeReport {
    CharacterId   character{kNoCharacter};
    DefId         skill{kNoDef};
    PracticeStage stage{PracticeStage::Result};
    // What the report measures, >= 0. 1 is one ordinary effective use; a
    // sustained action reports its rate already multiplied by the tick.
    f32           effort{1.0f};
    // What was asked over what the character can do: 0 trivial, 1 at its limit.
    f32           challenge{1.0f};
    // Identity of the action: every report of one cast, one hold or one blow
    // carries the same number. 0: an action of its own.
    u64           action{0};
    // What kind of situation it was, as the game classifies it: reports with
    // the same skill and context are "the same thing again".
    u32           context{0};
};

enum class PracticeNote : u8 {
    Granted,     // in full
    Repeated,    // reduced: the same kind of thing was done lately
    Tired,       // reduced: more practice than the character is fresh for
    Capped,      // this action already gave what one action can
    NoResult,    // the stage or the effort is worth nothing
    MaxLevel,    // the skill is at its highest level
    ActionsFull, // too many actions in progress to track another: nothing is given (see ProgressionStats)
    Refused      // unknown character or skill, or a number that is not finite or is negative
};

struct PracticeAward {
    PracticeNote note{PracticeNote::Refused};
    f32  points{0.0f};          // added to the skill by this report
    f32  asked{0.0f};           // effort * stage weight * pointsPerEffort
    f32  challengeFactor{1.0f};
    f32  repeatFactor{1.0f};
    f32  freshShare{1.0f};      // of what was given, how much was given fresh (in full)
    bool capped{false};
    u8   levelBefore{0};
    u8   levelAfter{0};
    bool attributeGained{false}; // the practice completed a permanent point of an attribute
    rpg::Stat attribute{rpg::Stat::Strength};
};

enum class AcquireStatus : u8 {
    Granted,           // the source gave something, and one use of it is spent
    Exhausted,         // every use the character has of this source is spent: nothing is given twice
    RequirementNotMet, // see AcquireResult::requirement
    NothingNew,        // everything it gives the character already has in full: no use is spent
    UnknownSource,
    UnknownCharacter
};

struct AcquireResult {
    AcquireStatus status{AcquireStatus::UnknownSource};
    u16           uses{0};    // of this source by this character, after the call
    u16           maxUses{0};
    // RequirementNotMet: the first requirement that failed, and how far it is.
    Requirement   requirement{};
    f32           has{0.0f};
    f32           needs{0.0f};
    // Granted (and what a preview would give): per grant of the source, in
    // its order, what was really added: points of growth or of practice, or 1
    // for knowledge or an unlock that is new (0 when already owned).
    std::array<f32, SourceDef::kMaxGrants> applied{};
    u8            grantCount{0};
};

// Whether a technique can be used: knowing it is the first of three questions.
struct UseCheck {
    bool  exists{false};   // the definition exists and is a technique
    bool  known{false};
    bool  unlocked{false}; // it needs no capability, or the capability was acquired
    bool  levelMet{false}; // control
    u8    level{0};        // of its skill
    u8    minLevel{0};
    DefId unlock{kNoDef};
    [[nodiscard]] bool usable() const noexcept { return exists && known && unlocked && levelMet; }
};

enum class RestoreStatus : u8 {
    Ok,
    TooShort,
    BadMagic,
    BadVersion,
    BadChecksum,
    BadLayout,         // a count that does not match this build, or bytes left over
    BadCharacter,      // character 0
    UnknownDefinition, // a skill, knowledge, unlock or source this catalog does not have
    Duplicate,         // the same definition twice
    InvalidValue,      // not finite, negative where it cannot be, or past a limit of this configuration
    StoreFull          // kMaxCharacters
};

struct RestoreResult {
    RestoreStatus status{RestoreStatus::TooShort};
    CharacterId   character{kNoCharacter};
};

struct ProgressionStats {
    u32 characters{0};
    u64 reports{0};        // practice() calls
    u64 awards{0};         // of them, those that gave points
    u32 actionsRefused{0}; // reports that found every action slot of their character in use
};

[[nodiscard]] std::string_view aspectName(Aspect aspect) noexcept;
[[nodiscard]] std::string_view practiceStageName(PracticeStage stage) noexcept;
[[nodiscard]] std::string_view practiceNoteName(PracticeNote note) noexcept;
[[nodiscard]] std::string_view acquireStatusName(AcquireStatus status) noexcept;
[[nodiscard]] std::string_view sourceKindName(SourceKind kind) noexcept;
[[nodiscard]] std::string_view restoreStatusName(RestoreStatus status) noexcept;

// ---------------------------------------------------------------------------
// The world of characters that progress
// ---------------------------------------------------------------------------
// Owns the catalog and the progression of every character. Main thread only.
// Per fixed tick: advance(dt) once (it only moves a clock), and practice() or
// acquire() when something happened. Nothing here looks for work: a character
// nobody reports about costs nothing.
class ProgressionWorld final : public NonCopyable {
public:
    explicit ProgressionWorld(const ProgressionConfig& config = {});

    [[nodiscard]] Catalog& catalog() noexcept { return m_catalog; }
    [[nodiscard]] const Catalog& catalog() const noexcept { return m_catalog; }
    [[nodiscard]] ProgressionConfig& config() noexcept { return m_config; }
    [[nodiscard]] const ProgressionConfig& config() const noexcept { return m_config; }

    // ---- Characters -------------------------------------------------------------
    // A character with no development at all. False for id 0, an id already
    // here, a number that is not finite, or a full store.
    bool createCharacter(CharacterId id, const std::array<f32, rpg::kStatCount>& origin = rpg::defaultBaseStats());
    bool removeCharacter(CharacterId id);
    [[nodiscard]] bool exists(CharacterId id) const noexcept { return find(id) != nullptr; }
    // Read-only state, or null. The pointer expires when a character is
    // created or removed.
    [[nodiscard]] const CharacterState* get(CharacterId id) const noexcept;
    [[nodiscard]] usize count() const noexcept { return m_records.size(); }

    // ---- The combatant that plays the character ----------------------------------
    // Progression writes the character's permanent values into the base of
    // one combatant, now and whenever they change. The link is of the moment:
    // it does not own the combatant, and when the combatant is destroyed and
    // another is created (a reload, a respawn) the game binds again and the
    // new one gets the same permanent values. Maxima that change keep the
    // amount the resource had (RpgWorld's rule): growing a reserve restores
    // nothing. `world` must outlive this object or be unbound first.
    bool bind(CharacterId id, rpg::RpgWorld& world, rpg::CombatantHandle combatant);
    void unbind(CharacterId id) noexcept;
    [[nodiscard]] rpg::CombatantHandle combatantOf(CharacterId id) const noexcept;

    // ---- Capacity: permanent values ------------------------------------------------
    // origin + growth, inside the stat's own limits. 0 for an unknown character.
    [[nodiscard]] f32 permanent(CharacterId id, rpg::Stat stat) const noexcept;
    [[nodiscard]] f32 origin(CharacterId id, rpg::Stat stat) const noexcept;
    [[nodiscard]] f32 growth(CharacterId id, rpg::Stat stat) const noexcept;
    // Where the character starts from (authoring, a test bench). Growth stays.
    bool setOrigin(CharacterId id, rpg::Stat stat, f32 value);
    // Permanent development, by any path. Returns what was really added:
    // less than asked at the stat's limit (growthCap, and kMaxAttribute for an
    // attribute), 0 for a negative or non-finite amount.
    f32 grow(CharacterId id, rpg::Stat stat, f32 amount);

    // ---- Proficiency: practice --------------------------------------------------------
    // The one way practice becomes proficiency. See ProgressionConfig.
    PracticeAward practice(const PracticeReport& report);
    [[nodiscard]] f32 points(CharacterId id, DefId skill) const noexcept;
    [[nodiscard]] u8 level(CharacterId id, DefId skill) const noexcept;
    // 0..1 of the way from the skill's level to the next (1 at the last level).
    [[nodiscard]] f32 levelProgress(CharacterId id, DefId skill) const noexcept;
    // Practice points a skill needs in all to be at `level`.
    [[nodiscard]] f32 pointsForLevel(u8 level) const noexcept;
    [[nodiscard]] u8 levelForPoints(f32 points) const noexcept;
    // Authoring and lessons: sets the points of a skill (clamped to the range
    // of levels). Not practice: no rule of practice applies.
    bool setPoints(CharacterId id, DefId skill, f32 points);
    // What the level of `skill`, and the principles known about it, make of
    // one aspect of using it. 1 when nothing applies. Whoever uses a skill
    // multiplies by this once: it is never stored in a stat.
    [[nodiscard]] f32 factor(CharacterId id, DefId skill, Aspect aspect) const noexcept;

    // ---- Knowledge and unlocks --------------------------------------------------------
    [[nodiscard]] bool knows(CharacterId id, DefId knowledge) const noexcept;
    [[nodiscard]] bool hasUnlock(CharacterId id, DefId unlock) const noexcept;
    [[nodiscard]] UseCheck checkUse(CharacterId id, DefId technique) const noexcept;
    // Directly (authoring, a starting repertoire). False when it changed
    // nothing: unknown, or already owned.
    bool teach(CharacterId id, DefId knowledge);
    bool unlock(CharacterId id, DefId unlock);

    // ---- Sources ------------------------------------------------------------------------
    // What acquire() would answer now, changing nothing.
    [[nodiscard]] AcquireResult preview(CharacterId id, DefId source) const;
    // Acquires from a source: checks its uses and requirements, gives what it
    // gives, spends one use. Nothing a character already has is given again.
    AcquireResult acquire(CharacterId id, DefId source);
    [[nodiscard]] u16 sourceUses(CharacterId id, DefId source) const noexcept;

    // ---- Life cycle -----------------------------------------------------------------------
    // Back to a character with no development, starting from `origin`. Its
    // identity and its combatant stay.
    bool resetCharacter(CharacterId id, const std::array<f32, rpg::kStatCount>& origin);
    // Forgets what is of the moment (actions in progress, what was done
    // lately) for every character: after the world those actions lived in was
    // cleared. Progression itself is untouched.
    void clearTransient() noexcept;

    // ---- Persistence ------------------------------------------------------------------------
    // The character's whole progression as bytes (replacing `out`). False for
    // an unknown character. What is of the moment is not saved.
    bool save(CharacterId id, std::vector<u8>& out) const;
    // Replaces (or creates) the character the bytes describe. Everything is
    // checked before anything changes: on any status but Ok the world is
    // exactly as it was.
    RestoreResult restore(std::span<const u8> data);

    // ---- Per tick ---------------------------------------------------------------------------
    // Moves the clock. Non-finite or non-positive dt is ignored.
    void advance(f32 dt) noexcept;
    [[nodiscard]] f64 time() const noexcept { return m_clock; }

    [[nodiscard]] const ProgressionStats& stats() const noexcept { return m_stats; }

    static constexpr usize kMaxActions     = 48; // tracked at once per character
    static constexpr usize kRepeatSlots    = 24; // kinds of situation remembered per character
    static constexpr u32   kSaveMagic      = 0x50494741u; // "AGIP"
    static constexpr u16   kSaveVersion    = 1;

private:
    struct Action {
        u64 key{0};
        u32 skill{0};
        f32 granted{0.0f}; // points asked of it so far, before freshness
        f32 repeat{1.0f};  // the repetition factor it began with
        f64 stamp{0.0};    // clock at its last report
    };
    struct Repeat {
        u32 context{0};
        u32 skill{kNoIndex};
        f32 heat{0.0f};
        f64 stamp{0.0};
    };
    struct Record {
        CharacterState state{};
        // Of the moment: never saved.
        std::array<f64, kMaxSkills>      freshStamp{};
        std::array<Action, kMaxActions>  actions{};
        std::array<Repeat, kRepeatSlots> repeats{};
        rpg::RpgWorld*       world{nullptr};
        rpg::CombatantHandle combatant{};
    };

    [[nodiscard]] Record* find(CharacterId id) noexcept;
    [[nodiscard]] const Record* find(CharacterId id) const noexcept;
    void sync(Record& record) const;
    [[nodiscard]] f32 permanentOf(const CharacterState& state, usize stat) const noexcept;
    [[nodiscard]] f32 growthRoom(const CharacterState& state, usize stat) const noexcept;
    [[nodiscard]] f32 touchRepeat(Record& record, u32 skill, u32 context) noexcept;
    [[nodiscard]] Action* findAction(Record& record, u64 key, u32 skill) noexcept;
    [[nodiscard]] Action* newAction(Record& record, u64 key, u32 skill, f32 repeat) noexcept;
    void feedAttribute(Record& record, rpg::Stat attribute, f32 amount, PracticeAward& award);
    [[nodiscard]] AcquireResult evaluate(const Record& record, u32 sourceIndex) const;
    void initialize(Record& record, CharacterId id, const std::array<f32, rpg::kStatCount>& origin) const noexcept;

    ProgressionConfig   m_config;
    Catalog             m_catalog;
    std::vector<Record> m_records;
    f64                 m_clock{0.0};
    ProgressionStats    m_stats{};
};

} // namespace agi::progression
