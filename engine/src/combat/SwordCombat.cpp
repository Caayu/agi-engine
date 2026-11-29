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
    if (allowed) {
        startAttack();
        return true;
    }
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

Capsule SwordFighter::bladeAt(const SwordFrame& frame, f32 yaw, f32 pitch, f32 extend) const noexcept {
    const Vec3 forward = frame.forward.normalized();
    Vec3 right         = Vec3::cross(frame.up, forward);
    if (right.lengthSquared() < 1.0e-6f) {
        right = Vec3::cross(Vec3::unitZ(), forward); // aiming along up: any level axis
        if (right.lengthSquared() < 1.0e-6f) {
            right = Vec3::unitX();
        }
    }
    right             = right.normalized();
    const Vec3 above  = Vec3::cross(forward, right);
    const Vec3 dir    = (forward * std::cos(yaw) + right * std::sin(yaw)) * std::cos(pitch) + above * std::sin(pitch);
    return {frame.origin + dir * (m_config.gripDistance * extend), frame.origin + dir * (m_config.reach * extend),
            m_config.bladeRadius};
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
        case SwordPhase::Recovery: {
            SwordPose finish{};
            arcAngles(1.0f, finish.yaw, finish.pitch);
            return mix(finish, kRestPose, smooth(m_time / std::max(atk.recovery, 1.0e-4f)));
        }
    }
    return kRestPose;
}

Capsule SwordFighter::blade(const SwordFrame& frame) const noexcept {
    const SwordPose now = pose();
    return bladeAt(frame, now.yaw, now.pitch, now.extend);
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
    QueryFilter sight = filter;
    sight.bodyTypes   = kQueryStatic;
    sight.ignoreBody  = target;
    const RaycastHit wall = world.raycast(from, dir, distance, sight);
    if (wall.hit && wall.distance < distance - 0.05f) {
        return true;
    }
    if (m_config.blockerCategories != 0u) {
        sight.bodyTypes    = static_cast<u8>(kQueryKinematic | kQueryDynamic);
        sight.categoryBits = 0xFFFFFFFFu;
        sight.maskBits     = m_config.blockerCategories;
        const RaycastHit barrier = world.raycast(from, dir, distance, sight);
        if (barrier.hit && barrier.distance < distance - 0.05f) {
            return true;
        }
    }
    return false;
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

void SwordFighter::sweep(f32 fromTime, f32 toTime, const SwordFrame& frame, PhysicsWorld& world, const QueryFilter& filter,
                         f32 strength) {
    const AttackConfig& atk = attackConfig(m_attack);
    const f32 duration      = std::max(atk.active, 1.0e-4f);
    const f32 u0            = std::clamp(fromTime / duration, 0.0f, 1.0f);
    const f32 u1            = std::clamp(toTime / duration, 0.0f, 1.0f);
    const bool first        = fromTime <= 0.0f; // the pose the window opens with is sampled once
    if (!first && !(u1 > u0)) {
        return;
    }
    f32 yaw0 = 0.0f, pitch0 = 0.0f, yaw1 = 0.0f, pitch1 = 0.0f;
    arcAngles(u0, yaw0, pitch0);
    arcAngles(u1, yaw1, pitch1);
    // Between two samples the tip moves no more than the blade is thick, so
    // nothing wider than the blade passes between them however long the tick
    // is: the arc is covered, not the instants.
    const f32 travel = std::hypot(yaw1 - yaw0, pitch1 - pitch0) * m_config.reach;
    const u32 steps  = (u1 > u0)
        ? static_cast<u32>(std::clamp(std::ceil(travel / std::max(m_config.bladeRadius, 0.01f)), 1.0f, 48.0f))
        : 0u; // the window opened at the very end of the tick: only its first pose
    for (u32 k = first ? 0u : 1u; k <= steps; ++k) {
        const f32 u = steps == 0u ? u0 : u0 + (u1 - u0) * (static_cast<f32>(k) / static_cast<f32>(steps));
        f32 yaw = 0.0f, pitch = 0.0f;
        arcAngles(u, yaw, pitch);
        const Capsule blade = bladeAt(frame, yaw, pitch);
        // The blow goes where the tip is moving, carried forward a little.
        f32 yawA = 0.0f, pitchA = 0.0f, yawB = 0.0f, pitchB = 0.0f;
        arcAngles(u - 0.02f, yawA, pitchA);
        arcAngles(u + 0.02f, yawB, pitchB);
        const Vec3 motion = (bladeAt(frame, yawB, pitchB).pointB - bladeAt(frame, yawA, pitchA).pointB).normalized();
        const Vec3 blow   = (motion * 0.7f + frame.forward.normalized() * 0.6f + frame.up * 0.15f).normalized();
        if (m_sweeps.size() < m_sweeps.capacity()) {
            m_sweeps.push_back(blade);
        }
        strike(blade, blow, frame, world, filter, strength);
    }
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
            const f32 step = std::min(remaining, std::max(atk.active - m_time, 0.0f));
            sweep(m_time, m_time + step, frame, world, filter, strength);
            m_time    += step;
            remaining -= step;
            if (m_time >= atk.active - 1.0e-6f) {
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
}

} // namespace agi::combat
