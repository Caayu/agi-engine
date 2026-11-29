#pragma once

#include "agi/core/NonCopyable.hpp"
#include "agi/core/SlotMap.hpp"
#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/physics/PhysicsWorld.hpp"
#include <array>
#include <span>
#include <string_view>
#include <vector>

// AGI Elements (v0.6.2): the matter side of fire, frost, water, electricity
// and wind. Nothing here is a spell or a type of damage. Bodies are made of a
// substance (agi::Substance, carried by their PhysicsMaterial) with intrinsic
// properties; each one that is out of equilibrium has a small mutable state
// (temperature, water and ice on it, whether it burns and how much fuel is
// left); the ground can hold localized water that freezes and melts; and a few
// kinds of source act on those properties: something hot or cold, a pulse of
// electric charge, a mass of water, moving air.
//
// What follows from that is not written anywhere as a rule between elements:
// wet wood does not catch because the heat it receives boils its water first,
// meltwater is where the next pulse of charge travels, a frozen puddle is a
// slab of ice the solver and the character slide on, a draught feeds an
// established fire and puts out a young one.
//
// Simplified models, on purpose. Every body is one lumped temperature of an
// outer layer (SubstanceProps::thermalDepth); heat moves by conductances
// (W/K), integrated exactly per tick so no rate can blow up; latent heats are
// effective, not the real ones; water is a mass on a surface, not a fluid.
// Units are SI and degrees Celsius. docs/V0_6_2_ELEMENTS.md lists every
// simplification and its number.
//
// Depends on physics only. It knows no Arcana, no RPG core, no character
// controller, no window: magic creates sources here, gameplay reads the
// results (exposures(), electricHits()) and decides what they cost in health.
// Nothing authoritative travels through the presentation lists.
namespace agi::elements {

struct ObjectTag;
struct PatchTag;
struct HeatSourceTag;
struct WindTag;
// Generational runtime identities (ADR 0003); stale handles resolve to nothing.
using ObjectHandle     = Handle<ObjectTag>;
using PatchHandle      = Handle<PatchTag>;
using HeatSourceHandle = Handle<HeatSourceTag>;
using WindHandle       = Handle<WindTag>;

// Who answers for something physical: the number of whoever is responsible now
// and of whoever authored it (they differ after a reflection). The numbers are
// opaque here (they are arcana::CasterId / rpg::ActorId); 0 is nobody. They are
// copied from a source to what it sets alight, so a fire still names who lit it.
struct Attribution {
    u32 owner{0};
    u32 origin{0};
};

// Intrinsic properties of a substance. Never written by the simulation: what
// changes is the state of each instance.
struct SubstanceProps {
    std::string_view name{"?"};
    f32 specificHeat{800.0f};           // J/(kg*K)
    // m. Thickness of the outer layer that follows a surface exchange: the
    // effective heat capacity of a body is specificHeat * density *
    // min(volume, area * thermalDepth). Thin for an insulator (the surface of
    // wood chars while its core is cold), deep for a metal.
    f32 thermalDepth{0.006f};
    f32 contactConductance{60.0f};      // W/(m^2*K) passed to a body it touches
    f32 electricalConductivity{0.0f};   // 0..1, relative to a metal: share of a pulse the dry material passes on
    f32 flammability{0.0f};             // 0: never burns. Otherwise scales how fast it burns
    f32 ignitionTemperature{300.0f};    // deg C at which it catches (read only when flammable)
    f32 flameTemperature{800.0f};       // deg C of its flames
    f32 burnSecondsPerMeter{120.0f};    // s of burning per metre of characteristic size (6 * volume / area)
    f32 absorbency{0.3f};               // kg of water per m^2 of surface it can hold
    f32 regulation{0.0f};               // 1/s: pull towards restTemperature (a living body keeps its warmth)
    f32 restTemperature{15.0f};         // deg C, read when regulation > 0
    bool melts{false};                  // the body itself is ice: it melts into water at 0 deg C
};

// Experimental defaults, to be judged by playing. Temperatures in deg C.
struct ElementConfig {
    std::array<SubstanceProps, kSubstanceCount> substances{};

    f32 ambientTemperature{15.0f};
    // W/(m^2*K): what a surface exchanges with still air and the ground it
    // rests on. Several times the real figure, so that things come back to
    // equilibrium in a minute or two instead of an hour.
    f32 ambientConductance{60.0f};
    f32 windCoolingPerSpeed{0.5f};      // s/m: ambientConductance is multiplied by 1 + this * wind speed
    f32 maxEffectiveMass{600.0f};       // kg: cap of the layer of one body that takes part
    // m. A body whose bounding radius is larger than this is ground, not an
    // object: it has no temperature of its own (one number cannot stand for a
    // plateau or a hall that is hot at one end). Water still gathers on it.
    f32 maxLumpedExtent{3.0f};

    // Water. Latent heats are effective: fusion is about a third of the real
    // 334 kJ/kg so that freezing and melting take seconds; vaporization is real.
    f32 waterSpecificHeat{4186.0f};
    f32 iceSpecificHeat{2100.0f};
    f32 latentFusion{120.0e3f};         // J/kg
    f32 latentVaporization{2.26e6f};    // J/kg
    // kg/(m^2*s*K) boiled off a hot body per degree its surface is above 100
    // deg C: the body can be hotter than the water on it, which takes its
    // heat at this rate.
    f32 boilCoefficient{4.0e-4f};
    // kg/(m^2*s). Water on the ground is itself what has the temperature: it
    // never passes 100 deg C, and under heat that would take it further it
    // boils at no more than this (the rest of that heat leaves with the steam).
    f32 poolBoilRate{0.04f};
    // kg/(m^2*s) a wet body dries by in still air at ambient temperature, a
    // rate of the game (the heat for it is not taken from the body).
    f32 ambientDrying{0.004f};
    f32 dryingPerDegree{0.05f};         // 1/K: that rate is multiplied by 1 + this * (T - ambient), up to 100 deg C
    f32 dryingPerWindSpeed{0.08f};      // s/m: and by 1 + this * wind speed
    f32 conductivityMeltwater{0.25f};   // 0..1: water that was ice carries little to conduct with
    f32 iceConductivityFactor{0.02f};   // frozen water conducts this share of what it would as a liquid

    // Localized water on the ground.
    f32 patchNominalDepth{2.0f};        // kg/m^2 (= mm of water): the film a spreading puddle keeps
    f32 patchMinRadius{0.35f};          // m
    f32 patchMaxRadius{3.0f};           // m: water beyond it is lost (there is no run-off)
    f32 groundCapacity{5000.0f};        // J/(m^2*K) of ground that follows the water on it
    f32 groundConductance{8.0f};        // W/(m^2*K) between that ground and the world's temperature
    f32 poolAmbientEvaporation{0.0f};   // kg/(m^2*s): a puddle at ambient temperature persists
    f32 iceSlabThreshold{0.5f};         // kg/m^2 of ice from which a patch is a walkable slab of ice
    f32 slabThickness{0.016f};          // m
    f32 patchPollInterval{0.2f};        // s between a puddle's looks at what stands in it
    f32 wettingFraction{0.35f};         // of its capacity that a body standing in water soaks up

    // Combustion.
    f32 sustainFraction{0.7f};          // a fire dies below ignitionTemperature * this (above ambient)
    f32 flameConductance{300.0f};       // W/(m^2*K) from an established fire to what is within reach
    f32 flameSelfConductance{150.0f};   // W/(m^2*K) by which an established fire keeps itself hot
    f32 flameReach{0.6f};               // m beyond the burning body's surface
    f32 flameYoung{0.25f};              // strength of a fire that has just caught (0..1)
    f32 flameGrowthSeconds{5.0f};       // s for it to become established
    f32 windFeedSpeed{10.0f};           // m/s at which a draught feeds a fire all it can
    f32 windFeedGain{0.8f};             // burn rate and flame conductance are multiplied by up to 1 + this
    // 1/m. Moving air tears a flame off its fuel before it is established:
    // its strength falls by this * wind speed * (1 - strength) per second,
    // against the growth above. A young flame is blown out by a breeze; an
    // established fire is not touched by this (it is cooled, and fed).
    f32 windStripPerSpeed{0.05f};
    u32 maxBurning{48};                 // bodies alight at once: past it nothing new catches
    bool staticCombustion{true};        // whether static bodies (buildings, trees) can burn

    // Neighbours of a hot or burning body, found through the broadphase.
    f32 neighbourInterval{0.25f};       // s between searches
    f32 contactGap{0.06f};              // m: bodies this close exchange heat by contact and pass charge
    f32 emitterDelta{40.0f};            // K from ambient at which a body starts to look for neighbours

    // Exposure reported for the objects that asked (reportExposure): time
    // integrals of how far their temperature is past these thresholds.
    f32 burnThreshold{55.0f};           // deg C
    f32 chillThreshold{20.0f};          // deg C
    f32 exposureInterval{0.25f};        // s between entries of exposures() for one object

    // Electricity.
    f32 pulseHopRetention{0.7f};        // share of a pulse that survives each step along its path
    f32 pulseMinimum{4.0f};             // a branch weaker than this ends
    u32 pulseMaxHops{6};
    u32 pulseMaxNodes{24};              // objects and puddles one pulse may reach
    f32 strikeHeat{4000.0f};            // J per unit of charge left in what is struck directly

    // Wind: F = 0.5 * airDensity * dragCoefficient * exposed area * |v|^2.
    f32 airDensity{1.2f};               // kg/m^3
    f32 dragCoefficient{1.2f};
    f32 maxWindAcceleration{60.0f};     // m/s^2 on a body, whatever its exposure and mass
    f32 maxActorWindAcceleration{18.0f}; // m/s^2 on a character

    // Sleep: a state this close to equilibrium is dropped.
    f32 restDelta{1.5f};                // K
    f32 restWater{0.002f};              // kg

    ElementConfig();
};

[[nodiscard]] std::string_view substanceName(Substance substance) noexcept;

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
inline constexpr u16 kObjectPinned        = 1u << 0; // kept when at rest (bound on purpose, not found by a source)
inline constexpr u16 kObjectActor         = 1u << 1; // a free volume (a character), not a rigid body
inline constexpr u16 kObjectReports       = 1u << 2; // listed in exposures()
inline constexpr u16 kObjectBurning       = 1u << 3;
inline constexpr u16 kObjectCharred       = 1u << 4; // burnt out: no fuel left
inline constexpr u16 kObjectConsumed      = 1u << 5; // melted away: its body is parked until reset()
inline constexpr u16 kObjectActive        = 1u << 6; // out of equilibrium: stepped every tick
inline constexpr u16 kObjectSubstanceSet  = 1u << 7; // substance given by bind(), not read from the body
inline constexpr u16 kObjectStifled       = 1u << 8; // hot enough to catch, refused because maxBurning was reached

// One body (or the several bodies of one thing, or a character) as matter.
// Plain data; read it through ElementWorld::get().
struct ElementObject {
    BodyHandle  body{};                 // its first body; null for an actor
    Substance   substance{Substance::Generic};
    u16         flags{0};
    u32         actor{0};               // who this is, if anybody: wind and pulses of this number do not act on it
    // Geometry and capacities, derived when bound and when it melts.
    f32         area{1.0f};             // m^2 of surface
    f32         size{0.5f};             // m, characteristic (6 * volume / area)
    f32         extent{0.5f};           // m, radius of the bounding sphere
    f32         heatCapacity{1000.0f};  // J/K of the dry layer
    f32         maxWater{0.3f};         // kg it can hold
    math::Vec3  position{};             // centre, as of the last update
    f32         actorHalfHeight{0.0f};  // actors: half the distance between the capsule's ends
    math::Vec3  actorAxis{0.0f, 1.0f, 0.0f}; // actors: along the capsule (its radius is baseCollider.radius)
    f32         actorMass{80.0f};
    // State.
    f32         temperature{15.0f};     // deg C
    f32         water{0.0f};            // kg of liquid on it
    f32         ice{0.0f};              // kg frozen on it (for a body of ice: what is left of it)
    f32         waterConductivity{0.0f}; // 0..1 of the water on it
    f32         fuel{1.0f};             // 1 untouched .. 0 burnt out
    f32         flame{0.0f};            // 0..1 strength of its fire
    f32         wind{0.0f};             // m/s of air over it in the last update
    f32         massFraction{1.0f};     // of the original body that is left (melting)
    f32         baseIce{0.0f};          // kg the body of ice was when whole
    Attribution heatBy{};               // the last source that warmed it
    Attribution coldBy{};               // the last source that cooled it
    Attribution ignitedBy{};            // who its fire answers to
    // Exposure bookkeeping.
    f32         heatDose{0.0f};         // K*s past burnThreshold since the last entry
    f32         coldDose{0.0f};         // K*s past chillThreshold since the last entry
    f32         doseClock{0.0f};
    u32         dosePulse{0};
    // Scratch of one update: conductances towards other temperatures and heat given directly.
    f32         gSum{0.0f};             // W/K
    f32         gtSum{0.0f};            // W/K * deg C
    f32         heatIn{0.0f};           // J
    // Neighbours within reach (bodies; refreshed every neighbourInterval).
    static constexpr usize kMaxNeighbours = 6;
    std::array<BodyHandle, kMaxNeighbours> neighbours{};
    std::array<f32, kMaxNeighbours>        neighbourGap{}; // m between the surfaces
    u8          neighbourCount{0};
    f32         neighbourTimer{0.0f};
    u32         activeIndex{0};
    // What the body was, to put it back (melting shrinks it, consumption parks it).
    Collider        baseCollider{};
    CollisionFilter baseFilter{};
    f32             baseGravityScale{1.0f};
    f32             appliedScale{1.0f};  // linear scale of the collider now

    [[nodiscard]] bool has(u16 flag) const noexcept { return (flags & flag) != 0u; }
    [[nodiscard]] bool burning() const noexcept { return has(kObjectBurning); }
    [[nodiscard]] f32 wetness() const noexcept { return maxWater > 0.0f ? (water < maxWater ? water / maxWater : 1.0f) : 0.0f; }
};

inline constexpr u8 kPatchFixture = 1u << 0; // placed by a scene: reset() puts it back
inline constexpr u8 kPatchFrozen  = 1u << 1; // has its slab of ice

// Water and ice on a piece of ground: a disc. Its liquid wets what stands in
// it and carries charge; frozen, it is a thin static body of ice (so bodies and
// the character slide on it by the friction physics already has).
struct SurfacePatch {
    math::Vec3 center{};                // on the ground
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    f32        radius{0.5f};            // m
    f32        water{0.0f};             // kg, liquid
    f32        ice{0.0f};               // kg, frozen
    f32        temperature{15.0f};      // deg C (0 while both phases are present)
    f32        conductivity{0.25f};     // 0..1 of its water
    u8         flags{0};
    BodyHandle slab{};                  // while frozen
    f32        slabRadius{0.0f};
    f32        pollTimer{0.0f};
    f32        gSum{0.0f};
    f32        gtSum{0.0f};
    f32        heatIn{0.0f};
    Attribution by{};                   // last source that acted on it

    [[nodiscard]] f32 area() const noexcept { return 3.14159265f * radius * radius; }
    [[nodiscard]] bool frozen() const noexcept { return (flags & kPatchFrozen) != 0u; }
};

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------
// Something at a temperature that exchanges heat with what is near it: a
// flame, a magical blaze or a magical cold (temperature below ambient). It
// transfers heat; it sets nothing alight by decree.
struct HeatSourceDesc {
    math::Vec3  position{};
    f32         radius{1.4f};           // m; the exchange fades linearly to nothing at this distance from a surface
    f32         temperature{900.0f};    // deg C
    f32         conductance{1200.0f};   // W/(m^2*K) at its centre
    f32         duration{0.0f};         // s; <= 0: until removed
    Attribution by{};
};

struct HeatSource {
    HeatSourceDesc desc{};
    f32            age{0.0f};
};

// Air moving through a capsule: from origin along direction.
struct WindDesc {
    math::Vec3  origin{};
    math::Vec3  direction{0.0f, 0.0f, 1.0f};
    f32         length{12.0f};          // m
    f32         radius{1.5f};           // m
    f32         speed{70.0f};           // m/s at the origin; 30% of it at the far end
    f32         duration{0.7f};         // s; <= 0: until removed
    Attribution by{};                   // by.owner's own object is not pushed
};

struct Wind {
    WindDesc desc{};
    f32      age{0.0f};
};

// A pulse of charge released at a point, into a body if it struck one.
struct DischargeDesc {
    math::Vec3   point{};
    BodyHandle   body{};                // what it struck (may be null)
    ObjectHandle object{};              // or the actor it struck (may be null)
    f32          charge{100.0f};        // arbitrary units; damage is the game's to derive
    Attribution  by{};
};

// ---------------------------------------------------------------------------
// Results of the last update(): authoritative, never dropped
// ---------------------------------------------------------------------------
enum class ExposureKind : u8 { Heat, Cold };

// How far past a threshold an object's temperature has been since its last
// entry, for the objects that asked. One entry per object, kind and
// exposureInterval at most: a stable identity (object, kind, pulse) for
// whoever turns it into damage.
struct ThermalExposure {
    ObjectHandle object{};
    ExposureKind kind{ExposureKind::Heat};
    u32          pulse{0};              // counts up per object: never repeats
    f32          dose{0.0f};            // K*s
    f32          seconds{0.0f};         // over which it was gathered
    f32          temperature{0.0f};     // of the object now
    bool         burning{false};        // the object itself is alight
    Attribution  by{};
};

// One object or puddle reached by one pulse. A pulse reaches each at most once.
struct ElectricHit {
    u32          pulse{0};              // of this ElementWorld: never reused
    u32          hop{0};                // 0: what was struck
    ObjectHandle object{};              // null for a body nobody bound and for a puddle
    BodyHandle   body{};                // the body it entered by (null for an actor or a puddle)
    PatchHandle  patch{};               // when it is a puddle
    f32          level{0.0f};           // charge that arrived
    math::Vec3   point{};
    math::Vec3   from{};                // where it came from (the strike point for hop 0)
    Attribution  by{};
};

// Presentation only (bounded, may drop): things worth a flash or a puff.
struct ElementEvent {
    enum class Type : u8 { Ignited, Extinguished, BurntOut, Froze, Thawed, Melted, Splash, Steam, Arc };
    Type       type{Type::Ignited};
    math::Vec3 position{};
    math::Vec3 other{};                 // Arc: the far end
    f32        magnitude{0.0f};
};

struct ElementStats {
    u32 objects{0};          // records held
    u32 activeObjects{0};    // stepped in the last update
    u32 burning{0};
    u32 patches{0};
    u32 frozenPatches{0};
    u32 heatSources{0};
    u32 winds{0};
    u32 neighbourLinks{0};   // cached neighbour entries of the active objects
    u32 spatialQueries{0};   // broadphase queries issued by the last update
    u32 pulses{0};           // resolved by the last update
    u32 pulseNodes{0};       // objects and puddles they reached
    u32 windPushed{0};       // bodies pushed by wind in the last update
    u32 exposures{0};
    // Saturation of the bounded structures, since clear(): what was refused.
    u32 recordsRefused{0};   // a body out of equilibrium that got no record
    u32 ignitionsRefused{0}; // bodies that reached ignition with maxBurning already alight
    u32 pulsesRefused{0};    // discharge() with the queue full
    u32 patchesRefused{0};   // water that found no room for a new puddle
    u32 eventsDropped{0};
    f32 waterLost{0.0f};     // kg that ran off or found no puddle
    f32 updateMicros{0.0f};  // wall time of the last update
};

struct BindDesc {
    bool      setSubstance{false};
    Substance substance{Substance::Generic}; // when setSubstance: instead of the body's own
    bool      reportExposure{false};
    u32       actor{0};
};

struct ActorDesc {
    Substance substance{Substance::Flesh};
    f32       mass{80.0f};       // kg
    f32       radius{0.35f};
    f32       height{1.8f};
    bool      reportExposure{true};
    u32       actor{0};
};

// What gameplay may want to show about a body it points at.
struct ObjectView {
    bool      known{false};      // false: not a body
    bool      tracked{false};    // has a state record (otherwise the values are those of equilibrium)
    Substance substance{Substance::Generic};
    const SubstanceProps* props{nullptr};
    f32       temperature{15.0f};
    f32       water{0.0f};
    f32       ice{0.0f};
    f32       wetness{0.0f};
    f32       conductivity{0.0f}; // effective, with the water on it
    f32       fuel{1.0f};
    f32       flame{0.0f};
    f32       massFraction{1.0f};
    bool      burning{false};
    bool      charred{false};
    bool      consumed{false};
};

// Owns the elemental state of one PhysicsWorld.
//
// Per fixed tick: whoever acts adds sources (addHeatSource, addWind,
// discharge, addWater, exposeTo) as things happen, then update(dt) once, before
// PhysicsWorld::stepFixed (wind is a force of that step). The results of that
// update are valid until the next one.
//
// Cost is proportional to what is out of equilibrium: a body at rest has no
// record, a puddle nothing touches is looked at five times a second, and the
// world's bodies are only ever reached through spatial queries around sources,
// burning bodies and puddles. No allocation per tick in steady state.
// The PhysicsWorld must outlive this object. Main thread only.
class ElementWorld final : public NonCopyable {
public:
    explicit ElementWorld(PhysicsWorld& world, const ElementConfig& config = {});

    // ---- Binding ------------------------------------------------------------------
    // A body takes part without being bound: the first source that reaches it
    // gives it a record, read from its PhysicsMaterial::substance, and the
    // record goes away when it is back at rest. Binding is for what has to be
    // known by handle or reported: a combatant's body, a body whose substance
    // is not its material's. Binding a bound body returns its object.
    ObjectHandle bind(BodyHandle body, const BindDesc& desc = {});
    // Another body of the same thing (the colliders of one fixture, the
    // proxies of a character): heat, water and charge reaching any of them
    // reach the object once.
    bool addBody(ObjectHandle object, BodyHandle body);
    void removeBody(BodyHandle body) noexcept;
    // A character: a free capsule placed every tick with setActorCapsule().
    ObjectHandle createActor(const ActorDesc& desc = {});
    bool setActorCapsule(ObjectHandle actor, const Capsule& capsule) noexcept;
    // Forgets the object (its body is put back as it was if it had melted).
    bool unbind(ObjectHandle object);

    [[nodiscard]] ObjectHandle objectOf(BodyHandle body) const noexcept;
    [[nodiscard]] const ElementObject* get(ObjectHandle object) const noexcept { return m_objects.get(object); }
    [[nodiscard]] std::span<const ElementObject> objects() const noexcept { return m_objects.dense(); }
    [[nodiscard]] ObjectHandle objectAt(usize denseIndex) const noexcept { return m_objects.handleAt(denseIndex); }
    // Intrinsic properties and current state of any body (equilibrium values
    // for one nothing has touched).
    [[nodiscard]] ObjectView inspect(BodyHandle body) const noexcept;
    [[nodiscard]] ObjectView inspect(ObjectHandle object) const noexcept;
    // Effective share of a pulse a body passes on: its substance's, or that of
    // the water on it if it is wetter than it is conductive.
    [[nodiscard]] f32 conductivityOf(const ElementObject& object) const noexcept;
    // 1 for a body that is whole, less while it melts, 0 once it is gone
    // (drawing uses the cube root as a scale).
    [[nodiscard]] f32 massFraction(BodyHandle body) const noexcept;
    // Force (N) the winds of the last update put on an actor: the caller
    // applies it to its character.
    [[nodiscard]] math::Vec3 actorWindForce(ObjectHandle actor) const noexcept;

    // ---- Sources ------------------------------------------------------------------
    // Each returns a null handle when refused (non-finite numbers, store full).
    HeatSourceHandle addHeatSource(const HeatSourceDesc& desc);
    bool moveHeatSource(HeatSourceHandle source, const math::Vec3& position) noexcept;
    bool removeHeatSource(HeatSourceHandle source) noexcept;
    [[nodiscard]] const HeatSource* get(HeatSourceHandle source) const noexcept { return m_sources.get(source); }
    [[nodiscard]] std::span<const HeatSource> heatSources() const noexcept { return m_sources.dense(); }

    WindHandle addWind(const WindDesc& desc);
    bool removeWind(WindHandle wind) noexcept;
    [[nodiscard]] std::span<const Wind> winds() const noexcept { return m_winds.dense(); }
    // Speed (m/s) and direction of the air at a point, from every wind.
    [[nodiscard]] math::Vec3 windAt(const math::Vec3& point) const noexcept;

    // One instant of contact with something at `temperature`: what `seconds`
    // of a heat source of `conductance` at no distance would do, at once (the
    // strike of a bolt). `body` or `object` names what was struck.
    bool exposeTo(BodyHandle body, ObjectHandle object, f32 temperature, f32 conductance, f32 seconds, const Attribution& by);

    // A pulse of charge, resolved by the next update(). False when refused
    // (queue full, non-finite numbers): nothing is dropped in silence.
    bool discharge(const DischargeDesc& desc);

    // Water set down at a point: it wets the bodies and actors within `radius`
    // and what is left gathers on the ground below (within 3 m), where it
    // stays. Returns the kilograms that found a place.
    f32 addWater(const math::Vec3& point, f32 radius, f32 kilograms, f32 conductivity, const Attribution& by = {});
    // A puddle (or, below 0 deg C, a sheet of ice) placed by a scene. reset()
    // puts fixtures back as they were described.
    PatchHandle addPatch(const math::Vec3& groundPoint, f32 radius, f32 kilograms, f32 conductivity, f32 temperature,
                         bool fixture = false);

    [[nodiscard]] const SurfacePatch* get(PatchHandle patch) const noexcept { return m_patches.get(patch); }
    [[nodiscard]] std::span<const SurfacePatch> patches() const noexcept { return m_patches.dense(); }
    [[nodiscard]] PatchHandle patchHandleAt(usize denseIndex) const noexcept { return m_patches.handleAt(denseIndex); }
    // The puddle or ice a point of the ground is in (null if none).
    [[nodiscard]] PatchHandle patchAt(const math::Vec3& point) const noexcept;
    // The puddle whose slab of ice this body is (null for any other body).
    [[nodiscard]] PatchHandle patchOfSlab(BodyHandle body) const noexcept;

    // ---- Per tick ---------------------------------------------------------------------
    // Non-finite or non-positive dt is ignored.
    void update(f32 dt);

    // ---- Results of the last update() -----------------------------------------------
    [[nodiscard]] std::span<const ThermalExposure> exposures() const noexcept { return m_exposures; }
    [[nodiscard]] std::span<const ElectricHit> electricHits() const noexcept { return m_hits; }
    // Presentation events since the last clearEvents(), oldest first.
    [[nodiscard]] std::span<const ElementEvent> events() const noexcept { return m_events; }
    void clearEvents() noexcept { m_events.clear(); }

    // ---- Life cycle -------------------------------------------------------------------
    // Everything back to equilibrium: sources and pulses gone, every state at
    // rest, melted bodies whole again, fires out, fuel restored, puddles
    // removed and the fixtures placed again. Bindings and actors stay.
    void reset();
    // Forgets everything, bindings included (the PhysicsWorld was cleared or
    // is about to be). Bodies still alive are put back as they were.
    void clear();

    [[nodiscard]] const ElementStats& stats() const noexcept { return m_stats; }
    [[nodiscard]] ElementConfig& config() noexcept { return m_config; }
    [[nodiscard]] const ElementConfig& config() const noexcept { return m_config; }
    [[nodiscard]] const SubstanceProps& props(Substance substance) const noexcept {
        return m_config.substances[static_cast<usize>(substance) < kSubstanceCount ? static_cast<usize>(substance) : 0u];
    }
    [[nodiscard]] PhysicsWorld& world() noexcept { return *m_world; }
    // Bytes held by every store and scratch buffer (capacity, not use).
    [[nodiscard]] usize memoryBytes() const noexcept;

    static constexpr usize kMaxObjects     = 512;
    static constexpr usize kMaxPatches     = 64;
    static constexpr usize kMaxHeatSources = 64;
    static constexpr usize kMaxWinds       = 16;
    static constexpr usize kMaxPulses      = 16;  // queued per update
    static constexpr usize kMaxPulseNodes  = 64;  // hard bound of ElementConfig::pulseMaxNodes
    static constexpr usize kMaxEvents      = 256;

private:
    struct BodyLink {
        u64          body{0};
        ObjectHandle object{};
        PatchHandle  patch{};   // the body is that patch's slab
    };
    struct FixtureDesc {
        math::Vec3 point{};
        f32        radius{0.0f};
        f32        kilograms{0.0f};
        f32        conductivity{0.0f};
        f32        temperature{15.0f};
    };
    struct PulseNode {
        ObjectHandle object{};
        BodyHandle   body{};
        PatchHandle  patch{};
        f32          level{0.0f};
        u32          hop{0};
        math::Vec3   point{};
        math::Vec3   from{};
        bool         expanded{false};
    };
    struct ActorWind {
        ObjectHandle actor{};
        math::Vec3   force{};
    };
    // One thing a source or a splash reached, by its object (several bodies of
    // one thing sort together and count once).
    struct SourceHit {
        u64 object{0};
        f32 distance{0.0f};
    };

    [[nodiscard]] const BodyLink* findLink(BodyHandle body) const noexcept;
    void link(BodyHandle body, ObjectHandle object, PatchHandle patch);
    void unlink(BodyHandle body) noexcept;
    // The record of a body, created if it has none and there is room (null otherwise).
    ElementObject* touch(BodyHandle body, ObjectHandle* outHandle = nullptr);
    void describeBody(ElementObject& object, const RigidBody& body) const noexcept;
    [[nodiscard]] f32 restTemperature(const ElementObject& object) const noexcept;
    void feed(ObjectHandle handle, ElementObject& object, f32 conductance, f32 temperature, const Attribution& by);
    void activate(ObjectHandle handle, ElementObject& object);
    void deactivate(ElementObject& object) noexcept;
    void release(ObjectHandle handle);
    void restoreBody(ElementObject& object) noexcept;
    void pushEvent(ElementEvent::Type type, const math::Vec3& position, f32 magnitude, const math::Vec3& other = {}) noexcept;

    void stepSources(f32 dt);
    void stepWinds(f32 dt);
    void stepNeighbours(ObjectHandle handle, f32 dt);
    void stepObject(ObjectHandle handle, f32 dt);
    void stepPatches(f32 dt);
    void stepPulses();
    void resolvePulse(const DischargeDesc& desc, u32 serial);
    bool addPulseNode(const PulseNode& node);
    [[nodiscard]] f32 nodeConductivity(const PulseNode& node) const noexcept;
    void applyHeat(f32& temperature, f32& water, f32& ice, f32 capacity, f32 area, f32 gSum, f32 gtSum, f32 heatIn, f32 dt,
                   bool bulkWater, f32& evaporated) const noexcept;
    void meltBody(ElementObject& object);
    void ignite(ElementObject& object, const Attribution& by);
    void extinguish(ElementObject& object, bool burntOut);
    f32  wetObject(ElementObject& object, f32 kilograms, f32 conductivity) noexcept;
    f32  depositOnGround(const math::Vec3& point, f32 kilograms, f32 conductivity, f32 temperature, const Attribution& by);
    void updateSlab(PatchHandle handle, SurfacePatch& patch);
    void removePatch(PatchHandle handle);
    void placeFixture(const FixtureDesc& fixture);
    [[nodiscard]] f32 exchangeArea(const ElementObject& object, f32 sourceRadius) const noexcept;
    [[nodiscard]] f32 surfaceDistance(const ElementObject& object, const math::Vec3& point) const noexcept;

    PhysicsWorld*                             m_world;
    ElementConfig                             m_config;
    SlotMap<ElementObject, ObjectTag>         m_objects;
    SlotMap<SurfacePatch, PatchTag>           m_patches;
    SlotMap<HeatSource, HeatSourceTag>        m_sources;
    SlotMap<Wind, WindTag>                    m_winds;
    std::vector<BodyLink>                     m_links;      // sorted by body bits
    std::vector<ObjectHandle>                 m_active;     // objects out of equilibrium, in the order they became so
    std::vector<ObjectHandle>                 m_actors;
    std::vector<ActorWind>                    m_actorWind;
    std::vector<FixtureDesc>                  m_fixtures;
    std::vector<DischargeDesc>                m_pulseQueue;
    std::vector<PulseNode>                    m_pulseNodes;
    std::vector<ThermalExposure>              m_exposures;
    std::vector<ElectricHit>                  m_hits;
    std::vector<ElementEvent>                 m_events;
    std::vector<BodyHandle>                   m_queryScratch;
    std::vector<SourceHit>                    m_sourceHits;
    ElementStats                              m_stats{};
    u32                                       m_nextPulse{1};
    u32                                       m_burning{0};
    u32                                       m_tick{0};
};

} // namespace agi::elements
