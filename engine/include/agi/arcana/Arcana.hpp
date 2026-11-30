#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/elements/Elements.hpp"
#include "agi/math/Math.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include <array>
#include <span>
#include <string_view>
#include <vector>

namespace agi {

class CharacterController;

// AGI Arcana (v0.6): systemic magic. A spell here is not an animation or a
// number taken from a health bar: it is a *manifestation*, a small record with
// an explicit life that, while it lives, changes real properties of the
// simulation (forces and torques on bodies, the gravity bodies and the
// character are under, the character's abilities) and that stops doing so the
// moment it ends.
//
// Scope, on purpose: four kinds of manifestation of v0.6 (telekinesis, gravity
// field, energy slash, enhancement), the three elemental ones of v0.6.2 (bolt,
// zone, gust) and the three antimagic artifacts that act on them. No spell
// scripting, no schools, no damage: what a manifestation costs whoever it
// reaches is decided by the game from results. Depends on physics, on the
// character controller and on elements::ElementWorld (the matter an elemental
// manifestation acts on); nothing here knows a window, a renderer or an input
// device.
//
// An elemental manifestation is magic for as long as it lives and no longer:
// it holds a source in the ElementWorld (something hot, something cold,
// moving air) or delivers one thing at its end (a pulse of charge, a mass of
// water). What that did to matter is matter's: a crate set alight goes on
// burning, meltwater stays, a pushed body keeps its momentum. Ending the
// manifestation, by time or by an artifact, removes the source and nothing else.
namespace arcana {

struct ManifestationTag;
// Generational identity of an active manifestation (ADR 0003): a handle kept
// after the manifestation ended resolves to nothing.
using ManifestationHandle = Handle<ManifestationTag>;

// Who answers for a manifestation. The game numbers its casters (player,
// emitters, later NPCs); 0 is nobody.
using CasterId = u32;
inline constexpr CasterId kNoCaster = 0u;

enum class ManifestationKind : u8 {
    Telekinesis  = 0, // holds one dynamic body at a point with a bounded force
    GravityField = 1, // a sphere inside which gravity is different
    EnergySlash  = 2, // a travelling cut projected from a blade
    Enhancement  = 3, // temporary scaling of what a character can do
    ElementBolt  = 4, // v0.6.2: a travelling charge of fire, frost, lightning or water
    ElementZone  = 5, // v0.6.2: a place kept hot or cold for a while
    WindGust     = 6, // v0.6.2: a column of moving air
    GravityShift = 7  // v0.6.7C: its caster's own gravity, turned towards a surface
};
inline constexpr usize kManifestationKindCount = 8;

// What an elemental bolt carries, and a zone is made of (fire and frost only).
enum class Element : u8 { Fire, Frost, Lightning, Water };
inline constexpr usize kElementCount = 4;

// Why a manifestation ended. Ending never undoes what it already did to the
// world: a thrown body keeps flying, a dropped one stays where it fell.
enum class EndReason : u8 {
    Released,   // its caster let it go
    Thrown,     // telekinesis: released with an impulse
    Expired,    // duration or range used up
    Nullified,  // ended by the nullifying artifact
    Absorbed,   // taken by the absorbing artifact
    TargetLost, // the body it acted on is gone (removed, world reset) or is no longer dynamic
    OutOfRange, // telekinesis: the body got too far from its anchor
    Impact,     // energy slash: reached a body or a character
    Blocked,    // energy slash: stopped by a guard
    Replaced,   // its caster cast another one over the per-caster limit
    Exhausted,  // its caster could no longer pay to sustain it (v0.6.1; decided by the game)
    Reset       // ArcanaWorld::clear()
};

// What an antimagic artifact may do to a manifestation.
inline constexpr u8 kNullifiable  = 1u << 0;
inline constexpr u8 kReflectable  = 1u << 1;
inline constexpr u8 kAbsorbable   = 1u << 2;
inline constexpr u8 kEligibleAll  = kNullifiable | kReflectable | kAbsorbable;

enum class GravityFieldMode : u8 {
    Directional, // gravity inside is the world's, scaled and optionally redirected
    Attract,     // adds an acceleration towards the centre
    Repel        // adds an acceleration away from the centre
};

// The three demonic swords (provisional, internal names). None is a plain blade.
enum class ArtifactKind : u8 { None, Nullifier, Reflector, Absorber };

[[nodiscard]] std::string_view manifestationKindName(ManifestationKind kind) noexcept;
[[nodiscard]] std::string_view elementName(Element element) noexcept;
// What an artifact may do to a bolt of each element unless its caster says
// otherwise. Fire, frost and lightning are energy: all three artifacts act on
// them. Conjured water is matter held together by magic: it can be nullified
// (the water falls where it is) and reflected, never absorbed.
[[nodiscard]] u8 defaultBoltEligibility(Element element) noexcept;
[[nodiscard]] std::string_view endReasonName(EndReason reason) noexcept;

// One active manifestation. Plain data; read it through ArcanaWorld::get().
// Bodies are referenced by handle and revalidated every tick.
struct Manifestation {
    ManifestationKind kind{ManifestationKind::Telekinesis};
    u8                eligibility{0};
    u8                reflections{0};   // energy slash: times redirected so far
    CasterId          source{kNoCaster}; // who cast it: never changes (traceability)
    CasterId          owner{kNoCaster};  // who answers for it now: changes when reflected
    u32               serial{0};         // order of casting in this ArcanaWorld; never reused
    f32               intensity{1.0f};
    f32               castIntensity{1.0f}; // intensity when cast: a reflection never exceeds it
    f32               energy{0.0f};      // what an absorbing artifact takes from it
    f32               age{0.0f};         // seconds since cast
    f32               duration{0.0f};    // seconds; <= 0: until something ends it
    f32               lastRefusal{-1.0e9f}; // age at the last refused absorption (event rate limit)
    math::Vec3        origin{};          // where it was cast

    // Telekinesis
    BodyHandle        target{};
    math::Vec3        anchor{};          // where the caster holds it from (range is measured from here)
    math::Vec3        holdPoint{};       // where the body's centre should be
    math::Vec3        holdVelocity{};    // velocity of the hold point (feed-forward)
    math::Quat        holdRotation{math::Quat::identity()};
    f32               load{0.0f};        // force asked / force available in the last tick; > 1: at the limit

    // Gravity field
    GravityFieldMode  mode{GravityFieldMode::Directional};
    math::Vec3        center{};
    f32               radius{0.0f};
    f32               scale{1.0f};       // Directional
    math::Vec3        direction{};       // Directional: zero = along the world's gravity
    f32               strength{0.0f};    // Attract / Repel, m/s^2
    f32               coreRadius{0.0f};  // what an artifact has to touch to act on the field
    f32               edgeWidth{0.0f};   // v0.6.6: outer part of the radius over which it fades (ArcanaConfig::fieldEdge*)

    // Energy slash: a capsule (segment across `lateral`, radius) moving along `direction`
    math::Vec3        position{};
    math::Vec3        lateral{1.0f, 0.0f, 0.0f};
    f32               speed{0.0f};
    f32               range{0.0f};
    f32               travelled{0.0f};   // since cast or since the last reflection
    f32               halfSpan{0.0f};
    f32               slashRadius{0.0f};

    // Enhancement
    f32               speedScale{1.0f};
    f32               jumpScale{1.0f};
    f32               strengthScale{1.0f};

    // Elemental (v0.6.2). A bolt is a sphere (slashRadius) travelling like a
    // slash: position, direction, speed, range, travelled. A zone is center
    // and radius, with coreRadius for the artifacts. A gust is origin,
    // direction, range (its length) and radius.
    Element                    element{Element::Fire};
    elements::HeatSourceHandle heat{}; // ElementZone: the source it keeps in the ElementWorld
    elements::WindHandle       wind{}; // WindGust: the moving air it keeps there
};

struct TelekinesisDesc {
    BodyHandle target{};
    math::Vec3 anchor{};       // the caster's eye or hand
    math::Vec3 holdPoint{};
    f32        intensity{1.0f}; // scales the force, torque and throw limits
    u8         eligibility{kNullifiable | kAbsorbable};
};

struct GravityFieldDesc {
    GravityFieldMode mode{GravityFieldMode::Directional};
    math::Vec3       center{};
    f32              radius{4.0f};
    // Directional: gravity inside = world gravity * scale, or, with a
    // direction, direction * |world gravity| * scale. 0 is weightlessness,
    // 0.2 light, 2.5 heavy, -1 upside down.
    f32              scale{1.0f};
    math::Vec3       direction{};
    // Attract / Repel: acceleration towards / away from the centre, m/s^2.
    f32              strength{14.0f};
    f32              duration{0.0f};
    f32              intensity{1.0f};
    u8               eligibility{kNullifiable | kAbsorbable};
};

struct EnergySlashDesc {
    math::Vec3 origin{};
    math::Vec3 direction{0.0f, 0.0f, 1.0f};
    math::Vec3 up{0.0f, 1.0f, 0.0f}; // the cut lies across direction and this
    f32        speed{24.0f};
    f32        range{28.0f};
    f32        halfSpan{0.55f};
    f32        radius{0.16f};
    f32        intensity{1.0f};
    u8         eligibility{kEligibleAll};
};

inline constexpr u8 kElementDefaultEligibility = 0x80u; // ElementBoltDesc: use defaultBoltEligibility()

struct ElementBoltDesc {
    Element    element{Element::Fire};
    math::Vec3 origin{};
    math::Vec3 direction{0.0f, 0.0f, 1.0f};
    f32        intensity{1.0f};
    u8         eligibility{kElementDefaultEligibility};
};

// A blaze or a magical cold held in place. Bolts of fire and frost leave one
// where they land; it can also be cast directly.
struct ElementZoneDesc {
    Element    element{Element::Fire}; // Fire or Frost
    math::Vec3 center{};
    f32        intensity{1.0f};
    f32        duration{0.0f};         // <= 0: ArcanaConfig::zoneDuration
    u8         eligibility{kNullifiable | kAbsorbable};
};

struct WindGustDesc {
    math::Vec3 origin{};
    math::Vec3 direction{0.0f, 0.0f, 1.0f};
    f32        intensity{1.0f};
    u8         eligibility{kNullifiable | kAbsorbable};
};

struct EnhancementDesc {
    f32 duration{10.0f};
    f32 speedScale{1.35f};
    f32 jumpScale{1.6f};
    f32 strengthScale{1.8f}; // read by the game for melee blows
    f32 intensity{1.0f};
    u8  eligibility{kNullifiable | kAbsorbable};
};

// The caster's own gravity turned to a direction (v0.6.7C): a sustained
// manifestation carried by the character, as an enhancement is. While it
// lives ArcanaWorld writes the character's personal gravity
// (CharacterController::setPersonalGravity), which takes the place of the
// world's and of every field's for that character alone; when it ends, for
// whatever reason, the personal gravity is cleared and the character has the
// gravity that is left, from where it is and with the velocity it has. One
// per caster: casting again replaces it (EndReason::Replaced).
struct GravityShiftDesc {
    math::Vec3 direction{0.0f, -1.0f, 0.0f}; // where "down" goes; any length but zero
    f32        scale{1.0f};                   // times the world's gravity (ArcanaConfig::maxShiftScale at most)
    f32        duration{0.0f};                // seconds; <= 0: until something ends it
    math::Vec3 anchor{};                      // the point of the surface it was aimed at (presentation)
    f32        intensity{1.0f};
    // Nullified or absorbed by an antimagic blade its own wielder raises in
    // guard, like an enhancement. Never reflected: it travels nowhere.
    u8         eligibility{kNullifiable | kAbsorbable};
};

// Experimental defaults: enough to try the mechanics, not a balance.
struct ArcanaConfig {
    // Telekinesis: a critically damped spring between the body and the hold
    // point, with implicit gains (stable for any frequency and tick), bounded
    // in force, torque and carrying speed.
    f32 telekinesisFrequency{3.0f};        // Hz. 3 Hz settles in about a third of a second
    f32 telekinesisDamping{1.0f};          // ratio. 1: no overshoot, so no energy pumped into contacts
    f32 telekinesisMaxForce{6000.0f};      // N. Lifts 76 kg briskly, 318 kg slowly, not 612 kg (drags it)
    // m/s, upper limit. The speed a body is actually carried at also falls
    // with its mass: no faster than the force left after its weight can brake
    // (7.9 m/s for 76 kg, 1 m/s for 318 kg at the defaults).
    f32 telekinesisMaxCarrySpeed{9.0f};
    f32 telekinesisAngularFrequency{2.5f}; // Hz
    f32 telekinesisMaxTorque{900.0f};      // N*m
    f32 telekinesisRange{14.0f};           // m to pick; the link breaks beyond 1.25x
    f32 telekinesisThrowSpeed{17.0f};      // m/s for a body light enough
    f32 telekinesisThrowImpulse{2800.0f};  // N*s: a 318 kg barrel leaves at 8.8 m/s
    f32 telekinesisEnergy{15.0f};
    // v0.6.6: whether a body taken by telekinesis is swept from then on
    // (RigidBody::sweptCcd; the flag stays when the hold ends: what was
    // thrown is still in flight). On by default since the closing of v0.6.6,
    // for the integrity of what is thrown: its centre does not cross what it
    // collides with at any speed or wall thickness, it is stopped where it
    // touches within the solver's slop, the impact that is reported is the
    // speed it arrived with, and its speed costs the world no substeps (a
    // crate at 17 m/s made the whole world step three times). The blow it
    // lands is the solver's, as without the sweep: the village's thrown crate
    // moves the top of the stack 1.41 m (1.43 m without). Off is kept and
    // tested as it was (agi_telekinesis_throw_tests, agi_arcana_village_tests).
    // What is not promised is in RigidBody::sweptCcd: the centre, not the
    // whole body, and nothing for kinematic bodies or teleports.
    bool sweepHeldBodies{true};

    // Gravity fields
    u32 maxFieldsPerCaster{3};
    f32 fieldCoreFraction{0.15f};      // core radius = max(fieldCoreMin, fraction * radius)
    f32 fieldCoreMin{0.45f};
    f32 attractCoreRadius{1.0f};       // inside it the pull fades to zero at the centre
    f32 maxRadialAcceleration{60.0f};  // m/s^2, sum of every attract/repel field at a point
    f32 fieldEnergy{40.0f};
    // v0.6.6: the edge of a field. A field acts whole up to
    // radius - edge and fades linearly to nothing at the radius, with
    // edge = min(radius, max(fieldEdgeMin, fieldEdgeFraction * radius)): the
    // gravity a body is under is continuous across it. Where the field
    // opposes what is outside it (an inverted field's top, the upper side of
    // a repelling one) the two cancel somewhere inside the edge, and the edge
    // brakes motion along that opposition with fieldEdgeDamping times the
    // critical damping of the spring the fading makes there: what falls
    // upwards comes to rest at the edge instead of bouncing across it.
    // Motion across the opposition (skimming the edge sideways) and fields
    // that only weaken, strengthen or tilt gravity are not braked.
    // Both fractions at 0 give the hard edge of v0.6.0 to v0.6.5.
    f32 fieldEdgeFraction{0.15f};
    f32 fieldEdgeMin{0.30f};           // m
    f32 fieldEdgeDamping{1.0f};        // ratio; 0: no braking, a conservative edge

    // Energy slash
    u32 maxSlashesPerCaster{8};
    f32 slashBodyImpulse{260.0f};      // N*s on a dynamic body, per unit of intensity
    f32 slashMaxBodySpeed{10.0f};      // m/s: a light body is not fired away
    f32 slashCharacterImpulse{360.0f}; // N*s on a character (4.5 m/s on 80 kg)
    f32 parryKnockback{0.25f};         // share of it that a guard lets through
    f32 guardArc{math::radians(75.0f)}; // half-angle in front of the guard direction
    u8  maxReflections{3};             // after these a slash can no longer be reflected
    f32 reflectRetention{0.9f};        // intensity kept at each reflection
    f32 slashEnergy{25.0f};

    // Gravity shift (v0.6.7C)
    f32 shiftEnergy{30.0f};            // what an absorbing artifact takes from one
    f32 maxShiftScale{4.0f};           // times the world's gravity
    f32 shiftReferenceGravity{9.81f};  // m/s^2, used where the world itself has no gravity

    // Enhancement
    f32 enhancementEnergy{30.0f};
    // Whether update() writes the active enhancement's speed and jump scales
    // into the character's CharacterModifiers. Off (v0.6.1) when another
    // system owns those modifiers and derives them from the manifestation
    // itself (the RPG core's effects, in the village): two writers of the
    // same value would be two modifier systems.
    bool driveCharacterModifiers{true};

    // Elemental manifestations (v0.6.2). Their intensity scales how far from
    // the world's temperature a blaze or a cold is, a pulse's charge, the mass
    // of water, and the force of a gust (its speed by the square root).
    u32 maxBoltsPerCaster{8};
    u32 maxZonesPerCaster{4};
    u32 maxGustsPerCaster{2};
    f32 boltSpeed{26.0f};          // m/s (lightning: lightningSpeed)
    f32 lightningSpeed{90.0f};
    f32 boltRange{30.0f};
    f32 boltRadius{0.18f};
    f32 fireTemperature{900.0f};   // deg C of a blaze at intensity 1
    f32 frostTemperature{-150.0f}; // deg C of a magical cold at intensity 1
    f32 zoneConductance{1200.0f};  // W/(m^2*K) at the centre of a zone
    f32 zoneRadius{1.4f};
    f32 zoneDuration{4.0f};
    f32 zoneCoreFraction{0.45f};   // of the radius: what an artifact has to touch
    f32 impactSeconds{0.5f};       // of that exchange, given at once to what a bolt strikes
    f32 lightningCharge{100.0f};   // units of charge at intensity 1
    f32 waterMass{8.0f};           // kg
    f32 waterSplashRadius{1.3f};
    f32 waterConductivity{0.5f};   // 0..1 of conjured water
    f32 waterImpulse{80.0f};       // N*s on a dynamic body it bursts on
    f32 gustSpeed{70.0f};          // m/s: a hurricane in a narrow column
    f32 gustLength{12.0f};
    f32 gustRadius{1.5f};
    f32 gustDuration{0.7f};
    f32 boltEnergy{20.0f};         // what an absorbing artifact takes from each
    f32 zoneEnergy{25.0f};
    f32 gustEnergy{15.0f};
};

enum class EventType : u8 {
    Cast,              // a manifestation began
    Ended,             // a manifestation ended (reason says why; actor says who caused it)
    Reflected,         // an energy slash was redirected
    SlashHitBody,      // an energy slash reached a physics body
    SlashHitCharacter, // an energy slash reached an unguarded character
    SlashBlocked,      // an energy slash was stopped by a guard
    AbsorbRefused,     // the absorbing artifact had no room for it
    ElementImpact      // an elemental bolt landed (v0.6.2)
};

// What happened, for presentation only: effects, HUD, audio, messages. The
// list is bounded and drops what does not fit (ArcanaStats::eventsDropped), so
// nothing a rule depends on may be read from it. What gameplay has to act on
// is returned by the call that caused it (ArtifactOutcome, the cast handles)
// or listed by update() in slashContacts() and guardOutcome().
struct ArcanaEvent {
    EventType           type{EventType::Cast};
    ManifestationKind   kind{ManifestationKind::Telekinesis};
    Element             element{Element::Fire};      // elemental kinds only
    EndReason           reason{EndReason::Released}; // Ended only
    ManifestationHandle manifestation{};             // stale for Ended
    u32                 serial{0};
    CasterId            source{kNoCaster};
    CasterId            owner{kNoCaster};
    CasterId            actor{kNoCaster}; // who caused it (the artifact wielder, the guard)
    BodyHandle          body{};           // SlashHitBody; the target of an ended telekinesis
    math::Vec3          position{};
    math::Vec3          direction{};
    f32                 magnitude{0.0f};  // impulse (N*s) for hits, energy for Absorbed / AbsorbRefused
};

// The guard of a character in one tick.
struct Guard {
    bool         active{false};
    ArtifactKind artifact{ArtifactKind::None}; // None: a plain blade, it only parries
    // Where the wielder aims: the middle of the guarded arc, and where a
    // reflected manifestation is sent.
    math::Vec3   direction{0.0f, 0.0f, 1.0f};
    f32          absorbRoom{0.0f};             // energy the absorbing artifact can still take
};

// The character Arcana acts on in this tick (gravity fields, enhancement,
// energy slashes). Passed to update() every tick: no pointer to it is kept.
struct CharacterLink {
    CharacterController* controller{nullptr};
    CasterId             caster{kNoCaster};
    Guard                guard{};
    // The character as matter (v0.6.2): what a bolt that lands on it heats,
    // chills, wets or charges. Null: bolts still land, on nobody's matter.
    elements::ObjectHandle matter{};
};

// The blade of an artifact at one instant of an attack.
struct ArtifactSweep {
    ArtifactKind artifact{ArtifactKind::None};
    CasterId     wielder{kNoCaster};
    Capsule      blade{};
    math::Vec3   redirect{0.0f, 0.0f, 1.0f}; // Reflector: where a touched slash is sent
    f32          absorbRoom{0.0f};           // Absorber: energy it can still take
};

struct ArtifactOutcome {
    u32 nullified{0};
    u32 reflected{0};
    u32 absorbed{0};
    u32 refused{0};       // absorbable, but more than the room left
    f32 energyAbsorbed{0.0f};
    // Of the nullified, reflected and absorbed, how many answered to somebody
    // other than the wielder (v0.6.3): acting on somebody else's magic and
    // undoing one's own are different results for whoever counts practice.
    u32 foreign{0};
};

// What an energy slash reached in one update() (v0.6.1): the authoritative
// record for whoever resolves its consequences (damage). A slash ends at the
// first thing it reaches, so there is at most one contact per slash, and one
// that an artifact nullified, absorbed or reflected reached nothing.
enum class SlashContactKind : u8 {
    Body,      // a physics body (static geometry included)
    Character, // the character, unguarded
    Parried    // the character, stopped by its guard
};

struct SlashContact {
    SlashContactKind kind{SlashContactKind::Body};
    u8               reflections{0};
    u32              serial{0};            // of the manifestation: never reused, the identity of this hit
    CasterId         source{kNoCaster};    // who cast it
    CasterId         owner{kNoCaster};     // who answered for it when it landed (its last reflector)
    CasterId         character{kNoCaster}; // Character, Parried: who was reached
    BodyHandle       body{};               // Body
    math::Vec3       point{};
    math::Vec3       direction{};          // of travel
    f32              intensity{0.0f};      // of the slash when it landed
    f32              impulse{0.0f};        // N*s it applied
};

// What an elemental bolt reached in one update() (v0.6.2), for whoever counts
// hits and tells the player. It carries no damage: what the bolt did went
// into the ElementWorld (heat, charge, water), and what that costs in health
// comes back from there (exposures, electricHits), with the same attribution.
struct ElementContact {
    Element          element{Element::Fire};
    SlashContactKind kind{SlashContactKind::Body}; // Body or Character
    u8               reflections{0};
    u32              serial{0};
    CasterId         source{kNoCaster};
    CasterId         owner{kNoCaster};
    CasterId         character{kNoCaster};
    BodyHandle       body{};
    math::Vec3       point{};
    math::Vec3       direction{};
    f32              intensity{0.0f};
};

struct ArcanaStats {
    std::array<u32, kManifestationKindCount> active{};
    u32 bodiesUnderFields{0}; // dynamic bodies whose gravity a field is setting
    u32 castTotal{0};
    u32 endedTotal{0};
    u32 eventsDropped{0};     // events not recorded because nobody cleared the list
};

// Owns the active manifestations of one PhysicsWorld and advances them.
//
// Per fixed tick: gather commands (cast, hold, end), update(), then
// CharacterController::update and PhysicsWorld::stepFixed. Forces are applied
// by update() and consumed by that step, so a manifestation that ended is not
// felt by the following step.
//
// Rule for overlapping gravity fields, recomputed from nothing every tick
// (nothing accumulates). A body, or the character, is inside a field while its
// centre is inside the sphere. Among the Directional fields that contain it,
// the most recently cast one replaces the world's gravity. Every Attract and
// Repel field that contains it then adds its acceleration, in casting order,
// the sum limited to maxRadialAcceleration. A body that leaves every field,
// or whose fields end, gets the world's gravity back at once.
// v0.6.6: each field counts with a weight that is 1 up to its edge and falls
// to 0 at its radius (ArcanaConfig::fieldEdgeFraction): a Directional field
// replaces what came before it by that weight, a radial one adds that share
// of its acceleration. Ending a field takes its gravity away and nothing
// else: pose and velocity are whatever the field had made of them.
//
// Arcana owns RigidBody::gravityOverride of the bodies inside its fields, and
// the gravity override and CharacterModifiers of the character it is given.
// v0.6.7C: while that character's caster has a gravity shift, Arcana also
// writes its personal gravity, and clears it when the shift is gone (unless
// somebody else has written another one since: the value is compared).
// The PhysicsWorld must outlive this object. Main thread only.
class ArcanaWorld final : public NonCopyable {
public:
    explicit ArcanaWorld(PhysicsWorld& world, const ArcanaConfig& config = {});

    // The matter elemental manifestations act on (v0.6.2). It must outlive
    // this object or be taken away with setElements(nullptr). Without one,
    // elemental casts are refused; every other kind is as it was.
    void setElements(elements::ElementWorld* elements) noexcept { m_elements = elements; }
    [[nodiscard]] elements::ElementWorld* elements() const noexcept { return m_elements; }

    // ---- Casting ---------------------------------------------------------------
    // Each returns a null handle when refused: unknown or non-dynamic target,
    // out of range, non-finite numbers, or the store is full. Per-caster
    // limits are kept by ending the oldest (EndReason::Replaced): one
    // telekinesis and one enhancement per caster, maxFieldsPerCaster fields,
    // maxSlashesPerCaster slashes.
    ManifestationHandle castTelekinesis(CasterId caster, const TelekinesisDesc& desc);
    ManifestationHandle castGravityField(CasterId caster, const GravityFieldDesc& desc);
    ManifestationHandle castEnergySlash(CasterId caster, const EnergySlashDesc& desc);
    ManifestationHandle castEnhancement(CasterId caster, const EnhancementDesc& desc);
    // v0.6.7C. Refused for no caster, a direction that is zero or not finite,
    // a scale that is negative, not finite or above maxShiftScale.
    ManifestationHandle castGravityShift(CasterId caster, const GravityShiftDesc& desc);
    // v0.6.2. A bolt travels until it reaches a body, a character or its
    // range; then fire and frost give their heat to what they struck and
    // leave a zone there, lightning releases its pulse into it, water bursts
    // over it. Limits per caster: maxBoltsPerCaster, maxZonesPerCaster,
    // maxGustsPerCaster.
    ManifestationHandle castElementBolt(CasterId caster, const ElementBoltDesc& desc);
    ManifestationHandle castElementZone(CasterId caster, const ElementZoneDesc& desc);
    ManifestationHandle castWindGust(CasterId caster, const WindGustDesc& desc);

    // ---- Telekinesis control -----------------------------------------------------
    // Where the body should be and how it should be turned, from the next
    // update() on. `holdVelocity` is how the hold point itself moves (the
    // caster's velocity); the body then follows without lagging behind.
    bool setTelekinesisHold(ManifestationHandle handle, const math::Vec3& anchor, const math::Vec3& holdPoint,
                            const math::Quat& holdRotation, const math::Vec3& holdVelocity = {}) noexcept;
    // Ends the hold with an impulse along `direction` (EndReason::Thrown).
    bool throwTelekinesis(ManifestationHandle handle, const math::Vec3& direction);

    // ---- Ending ------------------------------------------------------------------
    // Ends one manifestation. False for a null or stale handle. `actor` is
    // recorded in the event.
    bool end(ManifestationHandle handle, EndReason reason, CasterId actor = kNoCaster);
    // Ends every manifestation of `kind` that `owner` answers for.
    u32 endAll(CasterId owner, ManifestationKind kind, EndReason reason);
    // Ends everything (EndReason::Reset), gives every body its gravity back and
    // drops pending events. The character's gravity and modifiers are restored
    // by the next update() that receives it.
    void clear();

    // ---- Per tick ----------------------------------------------------------------
    // Advances every manifestation by one fixed tick. Non-finite or
    // non-positive dt is ignored.
    void update(f32 dt, const CharacterLink& character = {});

    // ---- Artifacts -----------------------------------------------------------------
    // Applies an artifact's blade to the manifestations it touches right now:
    //   Nullifier ends what is nullifiable (any kind);
    //   Reflector redirects reflectable energy slashes along `redirect`,
    //             keeping the manifestation (same handle and serial, new owner);
    //   Absorber  ends what is absorbable and reports its energy, while it fits
    //             in `absorbRoom`; what does not fit is left untouched.
    // A blade touches an energy slash or an elemental bolt by overlapping it,
    // a gravity field or an elemental zone by reaching its core, a gust by
    // entering its column, a telekinesis by touching the body it holds. A
    // wielder's own slashes, bolts and gusts are never touched. Enhancements
    // are not reached by a blade: see Guard.
    // Only manifestations are touched. Fire that already burns by itself,
    // heat already given, water already on the ground and bodies already in
    // motion are not magic any more, and no artifact acts on them.
    ArtifactOutcome sweepArtifact(const ArtifactSweep& sweep);

    // ---- Queries -------------------------------------------------------------------
    [[nodiscard]] const Manifestation* get(ManifestationHandle handle) const noexcept { return m_items.get(handle); }
    [[nodiscard]] bool isActive(ManifestationHandle handle) const noexcept { return m_items.contains(handle); }
    // Dense, read-only; order is unspecified and changes when one ends.
    [[nodiscard]] std::span<const Manifestation> manifestations() const noexcept { return m_items.dense(); }
    [[nodiscard]] ManifestationHandle handleAt(usize denseIndex) const noexcept { return m_items.handleAt(denseIndex); }
    [[nodiscard]] usize count() const noexcept { return m_items.size(); }
    // The most recent manifestation of `kind` that `owner` answers for (null if none).
    [[nodiscard]] ManifestationHandle find(CasterId owner, ManifestationKind kind) const noexcept;
    // Gravity at `point` under the overlap rule above (edges included). False
    // (and `out` = worldGravity) when no field contains the point.
    [[nodiscard]] bool fieldGravityAt(const math::Vec3& point, const math::Vec3& worldGravity, math::Vec3& out) const noexcept;
    // Which field has the say at a point, for diagnostics (v0.6.7C-R2): the
    // last Directional one that contains it (else the last of any kind), how
    // far inside its radius the point is and what that field counts for
    // there (1 whole, falling to 0 across its edge).
    struct FieldInfluence {
        bool inside{false};
        u32  serial{0};     // of the manifestation
        u32  fields{0};     // how many fields contain the point
        f32  depth{0.0f};   // m inside the radius
        f32  edge{0.0f};    // m of fading edge that field has
        f32  weight{0.0f};
    };
    [[nodiscard]] FieldInfluence fieldInfluenceAt(const math::Vec3& point) const noexcept;

    // ---- Results of the last update() (v0.6.1) ---------------------------------
    // Authoritative, and independent of the event list: every energy slash
    // that reached a body or the character in the last update(), in the order
    // they were stepped. Replaced by each update(); never drops (there is room
    // for one contact per manifestation the store can hold).
    [[nodiscard]] std::span<const SlashContact> slashContacts() const noexcept { return m_slashContacts; }
    // What the character's guard artifact did in the last update(): slashes
    // nullified, reflected, absorbed or refused, the enhancement it stripped
    // from its wielder, and the energy an absorber took.
    [[nodiscard]] const ArtifactOutcome& guardOutcome() const noexcept { return m_guardOutcome; }
    // Every elemental bolt that landed in the last update() (v0.6.2). Never drops.
    [[nodiscard]] std::span<const ElementContact> elementContacts() const noexcept { return m_elementContacts; }

    // Presentation events since the last clearEvents(), oldest first.
    [[nodiscard]] std::span<const ArcanaEvent> events() const noexcept { return m_events; }
    void clearEvents() noexcept { m_events.clear(); }

    [[nodiscard]] const ArcanaStats& stats() const noexcept { return m_stats; }
    [[nodiscard]] ArcanaConfig& config() noexcept { return m_config; }
    [[nodiscard]] const ArcanaConfig& config() const noexcept { return m_config; }
    [[nodiscard]] PhysicsWorld& world() noexcept { return *m_world; }
    // Width of the fading edge a field of this radius is cast with (v0.6.6).
    [[nodiscard]] f32 fieldEdgeWidth(f32 radius) const noexcept;

    static constexpr usize kMaxManifestations = 256;
    static constexpr usize kMaxEvents         = 512;

private:
    struct FieldRef {
        u32 serial{0};
        u32 dense{0};
    };
    // A zone a bolt asked for when it landed, made once the bolts were stepped.
    struct PendingZone {
        Element    element{Element::Fire};
        math::Vec3 center{};
        f32        intensity{1.0f};
        CasterId   source{kNoCaster};
        CasterId   owner{kNoCaster};
    };

    ManifestationHandle add(const Manifestation& m);
    void enforceLimit(CasterId owner, ManifestationKind kind, u32 limit);
    void pushEvent(EventType type, const Manifestation& m, ManifestationHandle handle, CasterId actor,
                   const math::Vec3& position, const math::Vec3& direction, f32 magnitude,
                   BodyHandle body = {}, EndReason reason = EndReason::Released);
    [[nodiscard]] math::Vec3 positionOf(const Manifestation& m) const noexcept;

    // What the fields make of a point (v0.6.6): the gravity there and, inside
    // an edge where a field opposes what is outside it, the axis along which
    // the edge brakes and how hard (1/s; 0: no braking).
    struct FieldSample {
        math::Vec3 gravity{};
        math::Vec3 brakeAxis{};
        f32        brakeRate{0.0f};
    };
    [[nodiscard]] bool sampleFields(const math::Vec3& point, const math::Vec3& worldGravity, FieldSample& out) const noexcept;
    void rebuildFieldOrder();
    void applyFieldsToBodies();
    void applyFieldsToCharacter(const CharacterLink& character);
    void applyEnhancement(const CharacterLink& character);
    void applyShift(const CharacterLink& character);
    void applyGuardToWielder(const CharacterLink& character, f32& absorbRoom);
    void pushContact(SlashContactKind kind, const Manifestation& m, CasterId character, BodyHandle body,
                     const math::Vec3& point, f32 impulse) noexcept;
    void stepTelekinesis(ManifestationHandle handle, f32 dt);
    void stepSlash(ManifestationHandle handle, f32 dt, const CharacterLink& character, f32& absorbRoom);
    void stepBolt(ManifestationHandle handle, f32 dt, const CharacterLink& character, f32& absorbRoom);
    void landBolt(ManifestationHandle handle, const math::Vec3& point, BodyHandle body, const CharacterLink* character);
    void spillWater(const Manifestation& m);
    void releaseElemental(const Manifestation& m) noexcept;
    ManifestationHandle makeZone(Element element, const math::Vec3& center, f32 intensity, f32 duration, u8 eligibility,
                                 CasterId source, CasterId owner);
    [[nodiscard]] f32 elementTemperature(Element element, f32 intensity) const noexcept;
    void reflect(ManifestationHandle handle, CasterId reflector, const math::Vec3& direction);
    // True when the artifact ended or redirected the manifestation.
    bool applyArtifact(ManifestationHandle handle, ArtifactKind artifact, CasterId wielder, const math::Vec3& redirect,
                       f32& absorbRoom, ArtifactOutcome& outcome);

    PhysicsWorld*                            m_world;
    elements::ElementWorld*                  m_elements{nullptr};
    ArcanaConfig                             m_config;
    SlotMap<Manifestation, ManifestationTag> m_items;
    std::vector<ArcanaEvent>                 m_events;
    std::vector<SlashContact>                m_slashContacts; // capacity kMaxManifestations, reserved
    std::vector<ElementContact>              m_elementContacts; // capacity kMaxManifestations, reserved
    std::vector<PendingZone>                 m_pendingZones;    // capacity kMaxManifestations, reserved
    ArtifactOutcome                          m_guardOutcome{};
    ArcanaStats                              m_stats{};
    u32                                      m_nextSerial{1};
    bool                                     m_inUpdate{false};
    bool                                     m_fieldsDirty{false};
    f32                                      m_fieldDt{0.0f}; // tick the field edges brake over; 0 outside update()
    bool                                     m_characterGravity{false}; // we set the character's gravity override
    bool                                     m_characterShift{false};   // we set the character's personal gravity
    math::Vec3                               m_shiftWritten{};          // and this is what we wrote

    // Scratch and bookkeeping, reused: no allocation per tick in steady state.
    std::vector<FieldRef>   m_fieldOrder;     // gravity fields by casting order
    std::vector<BodyHandle> m_queryScratch;
    std::vector<u64>        m_touched;        // handle bits of bodies overlapping any field, sorted
    std::vector<u64>        m_affected;       // bodies whose gravity override we set, sorted
    std::vector<u64>        m_affectedNext;
};

} // namespace arcana
} // namespace agi
