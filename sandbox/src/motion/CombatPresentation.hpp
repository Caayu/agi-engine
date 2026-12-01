#pragma once

// AGI Motion M7: what the player's combat and equipment look like, read from
// the gameplay and handed to the body (VillageMotion). Read only: nothing here
// changes a rule, a time, a cost or a command, and nothing the animation does
// comes back to the gameplay. ArcanaGame and VillageApp only call these hooks.
//
// Authority, piece by piece:
//   - the sword's pose: combat::SwordFighter / BladeResolver, the solid pose
//     drawn this frame (renderPose). The hand is brought to it; it is never
//     placed where an animation would like it;
//   - the action and its phase: the fighter's phase and its clock (windup,
//     active, recovery, guard), the attack's serial (a new attack, even of the
//     same kind, is a new action); a spell's cast: ArcanaWorld's manifestation
//     serials, read after every tick (several ticks in one frame lose nothing
//     and count nothing twice);
//   - what is in the hand: the inventory's main hand (armed()). With nothing
//     there the fighter strikes with the fist (the existing rule): no sword is
//     drawn in the hand, a carried weapon is drawn in its socket instead.

#include "VillageMotion.hpp"

#include "../arcana/ArcanaGame.hpp"

namespace agi::sandbox {

// How a hand holds a weapon of one look (VisualId), along its handle: metres
// from the guard, negative towards the pommel. The handle drawn is
// (guard - 0.19 m, guard - 0.01 m) for every weapon today: the fighter has one
// shape for all of them (combat::SwordConfig::bladeShape).
struct GripProfile {
    f32 nominal{-0.06f};
    f32 min{-0.14f};
    f32 max{-0.05f};
    f32 radius{0.019f}; // of the handle (the drawn grip is 0.034 m across, square: its corners at 0.024)
};
[[nodiscard]] GripProfile gripProfileOf(inventory::VisualId visual) noexcept;

struct CombatFrame {
    HeldPiece         held{};         // the hand's request (active: the fighter's weapon is in the hand)
    bool              drawInHand{false}; // a sword is drawn in the hand (armed)
    bool              stowed{false};  // a carried weapon is drawn in its socket (unarmed)
    PlayerActionState action{};
    combat::BladeStatus status{combat::BladeStatus::Free};
    bool              faceAim{false}; // the body faces where the sword is held (the aim)
    std::string_view  equipment{"none"}; // what is in the hand, as the asset's actions name it
};

class CombatPresentation {
public:
    // After every fixed tick (after ArcanaGame::lateTick).
    void afterTick(const ArcanaGame& game, f32 dt) noexcept;
    // Once per frame, `alpha` of a fixed tick of `fixedDt` after the last one.
    [[nodiscard]] CombatFrame frame(const ArcanaGame& game, f32 alpha, f32 fixedDt) const noexcept;
    // Scene reloaded, respawn: forget what was being shown.
    void reset() noexcept;

    // How long a spell's release shows after the cast (visual only: the cast
    // itself is instantaneous in the rules and over by then).
    f32 castFollowThrough{0.45f};

    [[nodiscard]] u32 castsSeen() const noexcept { return m_castsSeen; }

private:
    u32  m_serialSeen{0};      // the newest manifestation of the player seen
    u32  m_castsSeen{0};       // spells the player cast (not the sword's slash)
    f32  m_castAge{1.0e9f};    // s since the last one
    u32  m_guardEpisode{0};    // a new guard raised
    u32  m_sustainEpisode{0};
    f32  m_holdAge{0.0f};      // s the present hold has lasted (the rules expose no clock of it)
    bool m_wasGuard{false};
    bool m_wasHolding{false};
};

} // namespace agi::sandbox
