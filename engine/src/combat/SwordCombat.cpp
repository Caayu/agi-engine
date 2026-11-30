#include "agi/combat/SwordCombat.hpp"

#include <algorithm>
#include <cmath>

namespace agi::combat {

namespace {

using math::Vec3;

// Where the blade rests and where it is held in guard (yaw, pitch, extend).
constexpr SwordPose kRestPose{math::radians(6.0f), math::radians(30.0f), 0.72f};
constexpr SwordPose kGuardPose{math::radians(-50.0f), math::radians(18.0f), 0.80f};

[[nodiscard]] f32 smooth(f32 t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

[[nodiscard]] SwordPose mix(const SwordPose& a, const SwordPose& b, f32 t) noexcept {
    return {a.yaw + (b.yaw - a.yaw) * t, a.pitch + (b.pitch - a.pitch) * t, a.extend + (b.extend - a.extend) * t};
}

} // namespace

std::string_view attackKindName(AttackKind kind) noexcept {
    switch (kind) {
        case AttackKind::None:   return "nenhum";
        case AttackKind::Light:  return "ataque leve";
        case AttackKind::Heavy:  return "ataque forte";
        case AttackKind::Arcane: return "corte arcano";
    }
    return "?";
}

std::string_view swordPhaseName(SwordPhase phase) noexcept {
    switch (phase) {
        case SwordPhase::Idle:     return "pronta";
        case SwordPhase::Guard:    return "defesa";
        case SwordPhase::Windup:   return "preparação";
        case SwordPhase::Active:   return "golpe";
        case SwordPhase::Recovery: return "recuperação";
    }
    return "?";
}

SwordFighter::SwordFighter(const SwordConfig& config) : m_config(config) {
    m_hits.reserve(kMaxStruck);
    m_sweeps.reserve(64);
    m_scratch.reserve(32);
}

void SwordFighter::reset() noexcept {
    m_phase        = SwordPhase::Idle;
    m_attack       = AttackKind::None;
    m_buffered     = AttackKind::None;
    m_time         = 0.0f;
    m_bufferAge    = 0.0f;
    m_mirrored     = false;
    m_lastWasLight = false;
    m_struckCount  = 0;
    m_events       = SwordEvents{};
    m_hits.clear();
    m_sweeps.clear();
    m_resolver.invalidate(); // wherever the wielder is now, the sword is placed there, not swept there
    m_recoverFrom  = SwordPose{};
    m_onPath       = true;
    m_stopPending  = false;
    m_settled      = true;
}

bool SwordFighter::interrupt() noexcept {
    m_buffered  = AttackKind::None;
    m_bufferAge = 0.0f;
    switch (m_phase) {
        case SwordPhase::Guard:
            enter(SwordPhase::Idle);
            return true;
        case SwordPhase::Windup:
        case SwordPhase::Active:
            m_recoverFrom = pose();
            m_stopPending = false;
            m_phase       = SwordPhase::Recovery; // the attack's own recovery, from here
            m_time        = 0.0f;
            return true;
        case SwordPhase::Idle:
        case SwordPhase::Recovery:
            break;
    }
    return false;
}

const AttackConfig& SwordFighter::attackConfig(AttackKind kind) const noexcept {
    switch (kind) {
        case AttackKind::Heavy:  return m_config.heavy;
        case AttackKind::Arcane: return m_config.arcane;
        case AttackKind::Light:
        case AttackKind::None:   break;
    }
    return m_config.light;
}

bool SwordFighter::isGuarding() const noexcept {
    return m_phase == SwordPhase::Guard && m_time >= m_config.guardRaise;
}

void SwordFighter::enter(SwordPhase phase) noexcept {
    m_phase = phase;
    m_time  = 0.0f;
    if (phase == SwordPhase::Idle || phase == SwordPhase::Guard) {
        m_attack = AttackKind::None;
    }
}

void SwordFighter::startAttack() {
    const bool chained = m_phase == SwordPhase::Recovery;
    const AttackKind kind = m_buffered;
    m_buffered  = AttackKind::None;
    m_bufferAge = 0.0f;
    // A light attack chained to a light attack comes back the other way.
    m_mirrored     = (kind == AttackKind::Light && chained && m_lastWasLight) ? !m_mirrored : false;
    m_lastWasLight = kind == AttackKind::Light;
    m_attack       = kind;
    m_phase        = SwordPhase::Windup;
    m_time         = 0.0f;
    m_struckCount  = 0;
    ++m_attackSerial; // never reset: a blow of before a respawn is not mistaken for one after it
    m_events.attackStarted = true;
    m_events.attack        = kind;
}

// The remembered command has reached the moment it would begin. Begins it, or,
// if the wielder cannot pay for it now, drops it and says so: the command is
// not kept to try again, so a refusal is one answer to one press.
bool SwordFighter::startOrRefuse(const SwordInput& input) {
    const bool allowed = m_buffered == AttackKind::Heavy ? input.heavyAllowed
                       : m_buffered == AttackKind::Arcane ? input.arcaneAllowed : input.lightAllowed;
    // No room for the sword: nothing to attack with. Refused like an attack
    // that cannot be paid for, at once and at no cost (v0.6.7C-R1).
    const bool room = canStrike();
    if (allowed && room) {
        startAttack();
        return true;
    }
    m_events.noRoom         = !room;
    m_events.commandRefused = true;
    m_events.refused        = m_buffered;
    m_buffered              = AttackKind::None;
    m_bufferAge             = 0.0f;
    return false;
}

void SwordFighter::arcAngles(f32 u, f32& yaw, f32& pitch) const noexcept {
    const AttackConfig& atk = attackConfig(m_attack);
    u     = std::clamp(u, 0.0f, 1.0f);
    yaw   = atk.yawStart + (atk.yawEnd - atk.yawStart) * u;
    pitch = atk.pitchStart + (atk.pitchEnd - atk.pitchStart) * u;
    if (m_mirrored) {
        yaw = -yaw;
    }
}

namespace {

// The wielder's axes: aim, right of it, and above it.
struct Axes {
    Vec3 forward{};
    Vec3 right{};
    Vec3 above{};
};

[[nodiscard]] Axes axesOf(const SwordFrame& frame) noexcept {
    Axes axes{};
    axes.forward = frame.forward.normalized();
    Vec3 right   = Vec3::cross(frame.up, axes.forward);
    if (right.lengthSquared() < 1.0e-6f) {
        right = Vec3::cross(Vec3::unitZ(), axes.forward); // aiming along up: any level axis
        if (right.lengthSquared() < 1.0e-6f) {
            right = Vec3::unitX();
        }
    }
    axes.right = right.normalized();
    axes.above = Vec3::cross(axes.forward, axes.right);
    return axes;
}

} // namespace

BladePose SwordFighter::worldPose(const SwordFrame& frame, const SwordPose& pose) const noexcept {
    const Axes axes = axesOf(frame);
    const Vec3 dir  = (axes.forward * std::cos(pose.yaw) + axes.right * std::sin(pose.yaw)) * std::cos(pose.pitch) + axes.above * std::sin(pose.pitch);
    return {frame.origin, dir, m_config.gripDistance * pose.extend};
}

SwordPose SwordFighter::relativePose(const SwordFrame& frame, const BladePose& pose) const noexcept {
    const Axes axes = axesOf(frame);
    SwordPose out{};
    out.yaw    = std::atan2(Vec3::dot(pose.direction, axes.right), Vec3::dot(pose.direction, axes.forward));
    out.pitch  = std::asin(std::clamp(Vec3::dot(pose.direction, axes.above), -1.0f, 1.0f));
    out.extend = m_config.gripDistance > 1.0e-4f ? pose.grip / m_config.gripDistance : 1.0f;
    return out;
}

// The blade is rigid: reach - gripDistance long whatever the arm does. Held
// closer (extend below 1), the guard comes back along the blade and the tip
// with it.
Capsule SwordFighter::bladeAt(const SwordFrame& frame, f32 yaw, f32 pitch, f32 extend) const noexcept {
    const BladePose pose = worldPose(frame, {yaw, pitch, extend});
    return {pose.guard(), pose.guard() + pose.direction * (m_config.reach - m_config.gripDistance), m_config.bladeRadius};
}

SwordPose SwordFighter::pose() const noexcept {
    const AttackConfig& atk = attackConfig(m_attack);
    switch (m_phase) {
        case SwordPhase::Idle:
            return kRestPose;
        case SwordPhase::Guard:
            return mix(kRestPose, kGuardPose, smooth(m_time / std::max(m_config.guardRaise, 1.0e-4f)));
        case SwordPhase::Windup: {
            SwordPose start{};
            arcAngles(0.0f, start.yaw, start.pitch);
            return mix(kRestPose, start, smooth(m_time / std::max(atk.windup, 1.0e-4f)));
        }
        case SwordPhase::Active: {
            SwordPose now{};
            arcAngles(m_time / std::max(atk.active, 1.0e-4f), now.yaw, now.pitch);
            return now;
        }
        case SwordPhase::Recovery:
            // From where the cut ended: the end of its arc, or where it met something.
            return mix(m_recoverFrom, kRestPose, smooth(m_time / std::max(atk.recovery, 1.0e-4f)));
    }
    return kRestPose;
}

Capsule SwordFighter::blade(const SwordFrame& frame) const noexcept {
    if (hasSolidPose()) {
        const BladePose& kept = m_resolver.pose();
        return {kept.guard(), kept.tip(m_resolver.shape()), m_config.bladeRadius};
    }
    const SwordPose now = pose();
    return bladeAt(frame, now.yaw, now.pitch, now.extend);
}

void SwordFighter::syncResolver() noexcept {
    m_resolver.shape()  = m_config.bladeShape();
    m_resolver.tuning() = m_config.solid;
}

// The cut ends where the sword met something: the active window gives way to
// a recovery that starts from that pose, not from the end of the arc.
void SwordFighter::stopCut(const SwordPose& at, const BladeContact& contact) noexcept {
    m_events.bladeStopped = true;
    m_events.bladeContact = contact;
    m_events.attack       = m_attack;
    m_recoverFrom         = at;
    m_stopPending         = false;
    m_phase               = SwordPhase::Recovery;
    m_time                = 0.0f;
}

void SwordFighter::settle(const SwordFrame& frame, const PhysicsWorld& world, const QueryFilter& filter, f32 dt) {
    if (m_settled) {
        return; // once per update(): a tick the fighter was not updated in has nothing to settle
    }
    m_settled = true;
    if (!m_config.solidBlade || !std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    syncResolver();
    BladeRequest request{};
    request.wanted  = worldPose(frame, pose());
    // A cut that is on its arc stops at what it meets; everything else gives way.
    request.intent  = (m_phase == SwordPhase::Active && m_onPath) ? BladeIntent::Cut : BladeIntent::Carry;
    request.up      = frame.up;
    request.forward = frame.forward;
    request.dt      = dt;
    request.bodyFeet   = frame.feet;
    request.bodyHeight = frame.bodyHeight;
    request.bodyRadius = frame.bodyRadius;
    request.atRest     = m_phase == SwordPhase::Idle || m_phase == SwordPhase::Guard;
    const bool wasOnPath = m_onPath;
    m_onPath             = m_resolver.resolve(request, world, filter) == BladeStatus::Free;
    if (m_phase == SwordPhase::Active && wasOnPath && !m_onPath) {
        m_stopPending = true; // met while the wielder or the world moved: the next update() ends the cut there
    }
}

// Is something solid on the straight line from `from` to a point on the
// target? Static geometry always counts; kinematic and dynamic bodies count
// if they are barriers (SwordConfig::blockerCategories). The last 5 cm are
// not looked at: a target standing against a wall is still struck.
bool SwordFighter::blockedFrom(const Vec3& from, const Vec3& point, BodyHandle target, const PhysicsWorld& world,
                               const QueryFilter& filter) const noexcept {
    const Vec3 to      = point - from;
    const f32 distance = to.length();
    if (distance <= 1.0e-3f) {
        return false;
    }
    const Vec3 dir    = to / distance;
    // Static geometry, or what moves and is a barrier: one query (v0.6.7A).
    QueryFilter sight        = filter;
    sight.bodyTypes          = kQueryAllBodies;
    sight.movingCategoryBits = m_config.blockerCategories;
    sight.ignoreBody         = target;
    const RaycastHit solid   = world.raycast(from, dir, distance, sight);
    return solid.hit && solid.distance < distance - 0.05f;
}

void SwordFighter::strike(const Capsule& blade, const Vec3& direction, const SwordFrame& frame, PhysicsWorld& world,
                          const QueryFilter& filter, f32 strength) {
    const AttackConfig& atk = attackConfig(m_attack);
    world.overlapCapsule(blade, m_scratch, filter);
    for (const BodyHandle handle : m_scratch) {
        if (std::find(m_struck.begin(), m_struck.begin() + m_struckCount, handle) != m_struck.begin() + m_struckCount) {
            continue; // one hit per body per attack
        }
        const RigidBody* body = world.getBody(handle);
        if (body == nullptr) {
            continue;
        }
        const Vec3 point = SpatialQuery::closestSegmentBody(*body, blade.pointA, blade.pointB).onBody;
        // The blade is a volume and would reach through a wall: what solid
        // geometry hides from the shoulder is not hit (it may still be, later
        // in the arc, once the way is clear). v0.6.6: nor is what the blade
        // itself would have to pass through something solid to reach (the
        // line from its base to the point struck), and a barrier that moves
        // (a door) hides like a wall.
        if (blockedFrom(frame.origin, point, handle, world, filter) || blockedFrom(blade.pointA, point, handle, world, filter)) {
            ++m_events.hitsBlocked;
            continue;
        }
        if (m_struckCount >= kMaxStruck) {
            return;
        }
        m_struck[m_struckCount++] = handle;

        MeleeHit hit{};
        hit.body      = handle;
        hit.bodyType  = body->type;
        hit.attack    = m_attack;
        hit.attackSerial = m_attackSerial;
        hit.point     = point;
        hit.direction = direction;
        if (body->hasFiniteMass()) {
            RigidBody* struck = world.getBodyMut(handle);
            hit.impulse       = std::min(atk.impulse * strength, struck->mass * m_config.maxHitSpeed);
            struck->applyImpulseAtPoint(direction * hit.impulse, point);
        }
        m_hits.push_back(hit); // capacity kMaxStruck, reserved
    }
}

// Sweeps the arc from fromTime to toTime and strikes what the blade reaches.
// Returns the seconds of the window that were travelled: all of them, unless
// the solid sword met something on the way. Then the cut ends there (stopCut):
// only the part of the arc the sword did travel strikes, the pose of contact
// included.
f32 SwordFighter::sweep(f32 fromTime, f32 toTime, const SwordFrame& frame, PhysicsWorld& world, const QueryFilter& filter,
                        f32 strength, f32 dt) {
    const AttackConfig& atk = attackConfig(m_attack);
    const f32 duration      = std::max(atk.active, 1.0e-4f);
    const f32 u0            = std::clamp(fromTime / duration, 0.0f, 1.0f);
    const f32 u1            = std::clamp(toTime / duration, 0.0f, 1.0f);
    const bool first        = fromTime <= 0.0f; // the pose the window opens with is sampled once
    if (!first && !(u1 > u0)) {
        return toTime - fromTime;
    }
    f32 yaw0 = 0.0f, pitch0 = 0.0f, yaw1 = 0.0f, pitch1 = 0.0f;
    arcAngles(u0, yaw0, pitch0);
    arcAngles(u1, yaw1, pitch1);

    // What a pose of the blade strikes. The blow goes where the tip of the
    // arc is moving at u, carried forward a little.
    const auto strikeWith = [&](const Capsule& blade, f32 u) {
        f32 yawA = 0.0f, pitchA = 0.0f, yawB = 0.0f, pitchB = 0.0f;
        arcAngles(u - 0.02f, yawA, pitchA);
        arcAngles(u + 0.02f, yawB, pitchB);
        const Vec3 motion = (bladeAt(frame, yawB, pitchB).pointB - bladeAt(frame, yawA, pitchA).pointB).normalized();
        const Vec3 blow   = (motion * 0.7f + frame.forward.normalized() * 0.6f + frame.up * 0.15f).normalized();
        if (m_sweeps.size() < m_sweeps.capacity()) {
            m_sweeps.push_back(blade);
        }
        strike(blade, blow, frame, world, filter, strength);
    };

    // The solid sword: is the way to the end of this stretch of the arc free?
    f32 uEnd      = u1;
    bool stopped  = false;
    bool onlyLast = false;
    BladeContact contact{};
    if (hasSolidPose()) {
        contact = m_resolver.probe(worldPose(frame, {yaw1, pitch1, 1.0f}), world, filter, dt);
        if (!m_onPath) {
            // The sword was held back before the cut reached it (the windup
            // ended against a wall, a ceiling, somebody standing close): it
            // is not on the arc. While the way to the arc is not free, what
            // strikes is the sword where it is, pressed against what holds
            // it: the wall is struck, and so is an enemy too close for a full
            // cut. When the way is free the sword joins the arc at the end of
            // this stretch, and from there on the cut is an ordinary one.
            if (contact.touching) {
                strikeWith(blade(frame), u1);
                return toTime - fromTime;
            }
            onlyLast = true;
        } else if (contact.touching) {
            stopped = true;
            uEnd    = u0 + (u1 - u0) * std::clamp(contact.time, 0.0f, 1.0f);
        }
    }

    // Between two samples the tip moves no more than the blade is thick, so
    // nothing wider than the blade passes between them however long the tick
    // is: the arc is covered, not the instants.
    const f32 travel = std::hypot(yaw1 - yaw0, pitch1 - pitch0) * m_config.reach;
    const u32 steps  = (u1 > u0)
        ? static_cast<u32>(std::clamp(std::ceil(travel / std::max(m_config.bladeRadius, 0.01f)), 1.0f, 48.0f))
        : 0u; // the window opened at the very end of the tick: only its first pose
    const auto sample = [&](f32 u) {
        f32 yaw = 0.0f, pitch = 0.0f;
        arcAngles(u, yaw, pitch);
        strikeWith(bladeAt(frame, yaw, pitch), u);
    };
    if (onlyLast) {
        sample(u1);
        return toTime - fromTime;
    }
    for (u32 k = first ? 0u : 1u; k <= steps; ++k) {
        const f32 u = steps == 0u ? u0 : u0 + (u1 - u0) * (static_cast<f32>(k) / static_cast<f32>(steps));
        if (stopped && u > uEnd) {
            break; // the sword never got there
        }
        sample(u);
    }
    if (!stopped) {
        return toTime - fromTime;
    }
    sample(uEnd); // the pose of contact: what stopped the sword is within the blade's reach there
    f32 yawEnd = 0.0f, pitchEnd = 0.0f;
    arcAngles(uEnd, yawEnd, pitchEnd);
    stopCut({yawEnd, pitchEnd, 1.0f}, contact);
    return std::max((uEnd - u0) * duration, 0.0f);
}

void SwordFighter::update(const SwordInput& input, const SwordFrame& frame, PhysicsWorld& world, const QueryFilter& filter,
                          f32 strength, f32 dt) {
    m_events = SwordEvents{};
    m_hits.clear();
    m_sweeps.clear();
    if (!std::isfinite(dt) || dt <= 0.0f) {
        return;
    }
    if (!std::isfinite(strength) || strength < 0.0f) {
        strength = 1.0f;
    }
    if (m_config.solidBlade) {
        syncResolver();
        if (m_deferred && !m_settled) {
            settle(frame, world, filter, dt); // the late half of the last tick was never run: now, before anything else
        }
        m_resolver.beginTick();
    }
    m_settled = false;

    // The command slot: the newest press replaces what was remembered.
    const AttackKind pressed = input.heavyPressed ? AttackKind::Heavy
                             : input.arcanePressed ? AttackKind::Arcane
                             : input.lightPressed ? AttackKind::Light : AttackKind::None;
    if (pressed != AttackKind::None) {
        m_buffered  = pressed;
        m_bufferAge = 0.0f;
    } else if (m_buffered != AttackKind::None) {
        m_bufferAge += dt;
        if (m_bufferAge > m_config.inputBuffer) {
            m_buffered              = AttackKind::None;
            m_events.commandExpired = true;
        }
    }

    // Phases, with the time left over carried into the next one: a phase that
    // ends inside this tick does not wait for the tick to end.
    f32 remaining = dt;
    for (u32 pass = 0; pass < 16u; ++pass) {
        if (m_phase == SwordPhase::Idle || m_phase == SwordPhase::Guard) {
            if (m_buffered != AttackKind::None && startOrRefuse(input)) {
                continue; // from guard too: attacking lowers it
            }
            const SwordPhase wanted = input.guardHeld ? SwordPhase::Guard : SwordPhase::Idle;
            if (wanted != m_phase) {
                enter(wanted);
                continue;
            }
            const bool held = isGuarding();
            m_time += remaining;
            m_events.guardRaised = !held && isGuarding();
            break;
        }

        const AttackConfig& atk = attackConfig(m_attack);
        if (m_phase == SwordPhase::Windup) {
            const f32 left = atk.windup - m_time;
            if (remaining < left) {
                m_time += remaining;
                break;
            }
            remaining -= std::max(left, 0.0f);
            enter(SwordPhase::Active);
            m_events.activeStarted = true;
            m_events.attack        = m_attack;
            continue;
        }
        if (m_phase == SwordPhase::Active) {
            if (!canStrike()) {
                // The sword left the hand in the middle of a cut (the wielder
                // was pressed into a place with no room for it): the cut ends
                // here, strikes nothing and reports no contact (v0.6.7C-R1).
                m_events.bladeWithdrawn = true;
                m_events.attack         = m_attack;
                m_recoverFrom           = kRestPose;
                m_stopPending           = false;
                enter(SwordPhase::Recovery);
                continue;
            }
            if (m_stopPending && hasSolidPose()) {
                // The cut met something after the last update() (the wielder
                // walked the blade into it, or it came to the blade): it ends
                // where the sword is, and what the sword rests against is struck.
                const Capsule kept = blade(frame);
                if (m_sweeps.size() < m_sweeps.capacity()) {
                    m_sweeps.push_back(kept);
                }
                strike(kept, frame.forward.normalized(), frame, world, filter, strength);
                stopCut(relativePose(frame, m_resolver.pose()), m_resolver.contact());
                continue;
            }
            m_stopPending  = false;
            const f32 step = std::min(remaining, std::max(atk.active - m_time, 0.0f));
            const f32 used = sweep(m_time, m_time + step, frame, world, filter, strength, dt);
            remaining     -= used;
            if (m_phase != SwordPhase::Active) {
                continue; // stopped by what it met: the recovery has begun, from there
            }
            m_time += used;
            if (m_time >= atk.active - 1.0e-6f) {
                arcAngles(1.0f, m_recoverFrom.yaw, m_recoverFrom.pitch);
                m_recoverFrom.extend = 1.0f;
                enter(SwordPhase::Recovery);
                continue;
            }
            break;
        }

        // Recovery: the next attack or the guard may cut it short.
        if (m_buffered != AttackKind::None && m_time >= atk.attackCancel) {
            if (startOrRefuse(input)) {
                m_events.attackEnded = true; // the one it cut short
                continue;
            }
            // Refused: nothing is remembered any more and the recovery goes on.
        }
        if (m_buffered == AttackKind::None && input.guardHeld && m_time >= atk.guardCancel) {
            m_events.attackEnded = true;
            enter(SwordPhase::Guard);
            continue;
        }
        f32 until = atk.recovery; // the next moment something can change
        if (m_buffered != AttackKind::None) {
            until = std::min(until, atk.attackCancel);
        } else if (input.guardHeld) {
            until = std::min(until, atk.guardCancel);
        }
        until = std::max(until, m_time);
        if (remaining < until - m_time) {
            m_time += remaining;
            break;
        }
        remaining -= until - m_time;
        m_time     = until;
        if (m_time >= atk.recovery) {
            m_events.attackEnded = true;
            enter(SwordPhase::Idle);
        }
    }
    if (m_config.solidBlade && !m_deferred) {
        settle(frame, world, filter, dt);
    }
}

} // namespace agi::combat
