#include "CombatPresentation.hpp"

#include <algorithm>

namespace agi::sandbox {

GripProfile gripProfileOf(inventory::VisualId) noexcept {
    // One shape for every weapon today (the fighter's); a weapon with a
    // handle of its own gets its own row here.
    return {};
}

void CombatPresentation::reset() noexcept {
    m_serialSeen = 0;
    m_castAge = 1.0e9f;
    m_wasGuard = false;
    m_wasHolding = false;
}

void CombatPresentation::afterTick(const ArcanaGame& game, f32 dt) noexcept {
    // A spell of the player's that was not there before: a cast (the sword's
    // energy slash is the attack's own, shown by the attack).
    u32 newest = m_serialSeen;
    bool cast = false;
    for (const arcana::Manifestation& m : game.arcana().manifestations()) {
        if (m.source != game.playerCaster() || m.serial <= m_serialSeen) continue;
        newest = std::max(newest, m.serial);
        if (m.kind != arcana::ManifestationKind::EnergySlash) cast = true;
    }
    m_serialSeen = newest;
    m_castAge = cast ? 0.0f : m_castAge + (std::isfinite(dt) && dt > 0.0f ? dt : 0.0f);
    if (cast) ++m_castsSeen;
    // Episodes: a guard raised again, a hold begun again, is a new action.
    const bool guard = game.fighter().phase() == combat::SwordPhase::Guard;
    if (guard && !m_wasGuard) ++m_guardEpisode;
    m_wasGuard = guard;
    const bool holding = game.isHolding();
    if (holding && !m_wasHolding) {
        ++m_sustainEpisode;
        m_holdAge = 0.0f;
    } else if (holding) {
        m_holdAge += std::isfinite(dt) && dt > 0.0f ? dt : 0.0f;
    }
    m_wasHolding = holding;
}

CombatFrame CombatPresentation::frame(const ArcanaGame& game, f32 alpha, f32 fixedDt) const noexcept {
    CombatFrame f{};
    const combat::SwordFighter& fighter = game.fighter();
    const f32 ahead = std::clamp(alpha, 0.0f, 1.0f) * std::max(fixedDt, 0.0f); // the frame is this far past the last tick

    // What is in the hand, and where the solid sword is drawn this frame.
    f.drawInHand = game.armed();
    // Every weapon is the fighter's one shape today: a one-handed blade.
    f.equipment = game.armed() ? std::string_view{"one_handed_blade"} : std::string_view{"none"};
    if (fighter.hasSolidPose()) {
        f.status = fighter.solid().status();
        if (fighter.canStrike()) {
            const combat::BladePose pose = fighter.renderPose(alpha);
            const inventory::ItemDef* def = game.inventory().equippedDef(kPlayerHolder, inventory::EquipSlot::MainHand);
            const GripProfile grip = gripProfileOf(def ? def->visual : inventory::kNoVisual);
            f.held.active = true;
            f.held.guard = pose.guard();
            f.held.axis = pose.direction;
            f.held.holdNominal = grip.nominal;
            f.held.holdMin = grip.min;
            f.held.holdMax = grip.max;
            f.held.handleRadius = grip.radius;
        }
    }
    f.faceAim = f.held.active;
    if (!game.armed()) {
        for (const inventory::CarriedItem& item : game.inventory().items(kPlayerHolder)) {
            const inventory::ItemDef* def = game.inventory().catalog().find(item.def);
            if (def && def->kind == inventory::ItemKind::Weapon) {
                f.stowed = true;
                break;
            }
        }
    }

    // The action, by priority: the sword's (attack, guard), a spell held, a
    // spell's release. Progress is the gameplay's clock carried to this frame.
    const combat::AttackKind attack = fighter.attack();
    const auto progressOf = [&](f32 duration) {
        return duration > 1.0e-5f ? std::clamp((fighter.phaseTime() + ahead) / duration, 0.0f, 1.0f) : 1.0f;
    };
    const combat::AttackConfig& cfg = attack == combat::AttackKind::Heavy    ? fighter.config().heavy
                                    : attack == combat::AttackKind::Arcane ? fighter.config().arcane
                                                                           : fighter.config().light;
    PlayerActionState& a = f.action;
    switch (fighter.phase()) {
        case combat::SwordPhase::Windup:
        case combat::SwordPhase::Active:
        case combat::SwordPhase::Recovery:
            a.action = attack == combat::AttackKind::Heavy    ? PlayerAction::HeavyAttack
                     : attack == combat::AttackKind::Arcane ? PlayerAction::ArcaneAttack
                                                             : PlayerAction::LightAttack;
            a.phase = fighter.phase() == combat::SwordPhase::Windup ? motion::ActionPhase::Enter
                    : fighter.phase() == combat::SwordPhase::Active ? motion::ActionPhase::Active
                                                                    : motion::ActionPhase::Recover;
            a.progress = progressOf(fighter.phase() == combat::SwordPhase::Windup   ? cfg.windup
                                    : fighter.phase() == combat::SwordPhase::Active ? cfg.active
                                                                                    : cfg.recovery);
            a.phaseTime = fighter.phaseTime() + ahead;
            a.instance = fighter.attackSerial() * 4u;
            break;
        case combat::SwordPhase::Guard:
            a.action = PlayerAction::Guard;
            a.phase = motion::ActionPhase::Hold;
            a.phaseTime = fighter.phaseTime() + ahead;
            a.progress = progressOf(fighter.config().guardRaise);
            a.instance = m_guardEpisode * 4u + 1u;
            break;
        case combat::SwordPhase::Idle:
            if (game.isHolding()) {
                a.action = PlayerAction::CastSustain;
                a.phase = motion::ActionPhase::Hold;
                a.phaseTime = m_holdAge + ahead; // the hold's own age (counted here, after each tick)
                a.instance = m_sustainEpisode * 4u + 2u;
            } else if (m_castAge + ahead < castFollowThrough) {
                // The release is over in the rules; what shows is its way out.
                a.action = PlayerAction::CastRelease;
                a.phase = motion::ActionPhase::Exit;
                a.progress = std::clamp((m_castAge + ahead) / castFollowThrough, 0.0f, 1.0f);
                a.phaseTime = m_castAge + ahead;
                a.instance = m_castsSeen * 4u + 3u;
            }
            break;
    }
    return f;
}

} // namespace agi::sandbox
