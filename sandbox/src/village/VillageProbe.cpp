#include "VillageProbe.hpp"

#include "agi/platform/KeyCodes.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <sstream>

namespace agi::village {

using math::Vec3;

namespace {

constexpr f32 kGapCap = 2.0f; // m: farther than this is "far"

[[nodiscard]] u16 keyCode(const std::string& name) noexcept {
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'a' && c <= 'z') return static_cast<u16>(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return static_cast<u16>(c);
        return 0;
    }
    if (name == "Space") return static_cast<u16>(Key::Space);
    if (name == "Shift") return static_cast<u16>(Key::Shift);
    if (name == "Control") return static_cast<u16>(Key::Control);
    if (name == "Alt") return static_cast<u16>(Key::Alt); // v0.6.7D: the dodge
    if (name == "Tab") return static_cast<u16>(Key::Tab);
    if (name == "Escape") return static_cast<u16>(Key::Escape);
    if (name == "Enter") return static_cast<u16>(Key::Enter);
    if (name.size() >= 2 && name[0] == 'F') {
        const int n = std::atoi(name.c_str() + 1);
        if (n >= 1 && n <= 12) return static_cast<u16>(0x70 + n - 1);
    }
    return 0;
}

} // namespace

bool VillageProbe::load(const std::filesystem::path& script, std::string* error) {
    std::ifstream in(script);
    if (!in) {
        if (error != nullptr) *error = "script not found: " + script.string();
        return false;
    }
    const auto bad = [&](u32 line, const std::string& text) {
        if (error != nullptr) *error = std::format("script line {}: {}", line, text);
        return false;
    };
    std::string text;
    u32 lineNumber = 0;
    while (std::getline(in, text)) {
        ++lineNumber;
        const usize hash = text.find('#');
        if (hash != std::string::npos) text.erase(hash);
        std::istringstream ls(text);
        std::string first;
        if (!(ls >> first)) {
            continue;
        }
        if (first == "pose") {
            if (!(ls >> m_posePosition.x >> m_posePosition.y >> m_posePosition.z >> m_poseYaw >> m_posePitch)) return bad(lineNumber, "pose X Y Z YAW PITCH");
            m_hasPose = true;
            continue;
        }
        if (first == "rate") {
            std::string value;
            ls >> value;
            if (value == "irregular") {
                m_irregular = true;
            } else {
                m_rate = static_cast<f32>(std::atof(value.c_str()));
                if (!(m_rate >= 10.0f && m_rate <= 1000.0f)) return bad(lineNumber, "rate HZ (10 to 1000) or irregular");
            }
            continue;
        }
        ProbeEvent e{};
        e.frame = static_cast<u32>(std::strtoul(first.c_str(), nullptr, 10));
        std::string what, arg, mode;
        if (!(ls >> what)) return bad(lineNumber, "a command after the frame");
        if (what == "key" || what == "mouse") {
            if (!(ls >> arg >> mode)) return bad(lineNumber, what + " NAME down|up|tap");
            if (what == "key") {
                e.code = keyCode(arg);
                if (e.code == 0) return bad(lineNumber, "unknown key " + arg);
            } else {
                e.code = arg == "L" ? u16{0} : (arg == "R" ? u16{1} : u16{2});
            }
            const ProbeEvent::Kind down = what == "key" ? ProbeEvent::Kind::KeyDown : ProbeEvent::Kind::MouseDown;
            const ProbeEvent::Kind up   = what == "key" ? ProbeEvent::Kind::KeyUp : ProbeEvent::Kind::MouseUp;
            if (mode == "down" || mode == "tap") {
                e.kind = down;
                m_events.push_back(e);
            }
            if (mode == "up" || mode == "tap") {
                e.kind = up;
                if (mode == "tap") e.frame += 2u; // held for two frames, as a finger would
                m_events.push_back(e);
            }
            if (mode != "down" && mode != "up" && mode != "tap") return bad(lineNumber, "down, up or tap");
            continue;
        }
        if (what == "look") {
            e.kind = ProbeEvent::Kind::Look;
            if (!(ls >> e.a >> e.b)) return bad(lineNumber, "look YAW PITCH");
        } else if (what == "turn") {
            e.kind = ProbeEvent::Kind::Turn;
            if (!(ls >> e.a >> e.b >> e.frames) || e.frames == 0u) return bad(lineNumber, "turn DYAW DPITCH FRAMES");
        } else if (what == "ability") {
            e.kind = ProbeEvent::Kind::Ability;
            if (!(ls >> e.number)) return bad(lineNumber, "ability N [VARIANT]");
            ls >> e.frames; // the variant, 0 when not given
        } else if (what == "view") {
            e.kind = ProbeEvent::Kind::View;
            ls >> arg;
            e.number = arg == "third" ? 1 : 0;
        } else if (what == "colliders") {
            e.kind = ProbeEvent::Kind::Colliders;
            ls >> arg;
            e.number = arg == "off" ? 0 : 1;
        } else {
            return bad(lineNumber, "unknown command " + what);
        }
        m_events.push_back(e);
    }
    // A turn is its share on each of its frames.
    std::vector<ProbeEvent> spread;
    for (const ProbeEvent& e : m_events) {
        if (e.kind != ProbeEvent::Kind::Turn) {
            spread.push_back(e);
            continue;
        }
        for (u32 i = 0; i < e.frames; ++i) {
            ProbeEvent step = e;
            step.frame      = e.frame + i;
            step.a          = e.a / static_cast<f32>(e.frames);
            step.b          = e.b / static_cast<f32>(e.frames);
            step.frames     = 1u;
            spread.push_back(step);
        }
    }
    m_events = std::move(spread);
    std::stable_sort(m_events.begin(), m_events.end(), [](const ProbeEvent& l, const ProbeEvent& r) { return l.frame < r.frame; });
    m_active = true;
    return true;
}

f32 VillageProbe::frameDt(u32 frame) const noexcept {
    if (m_irregular) {
        constexpr f32 rates[] = {144.0f, 37.0f, 240.0f, 90.0f, 61.0f};
        return 1.0f / rates[frame % 5u];
    }
    return 1.0f / m_rate;
}

std::span<const ProbeEvent> VillageProbe::eventsAt(u32 frame) const noexcept {
    const auto lo = std::lower_bound(m_events.begin(), m_events.end(), frame, [](const ProbeEvent& e, u32 f) { return e.frame < f; });
    auto hi       = lo;
    while (hi != m_events.end() && hi->frame == frame) {
        ++hi;
    }
    return {m_events.data() + (lo - m_events.begin()), static_cast<usize>(hi - lo)};
}

const VisualWorld& VillageProbe::drawn(const SceneManifest& manifest) {
    if (!m_drawnBuilt) {
        VisualWorld::Selection selection{};
        selection.skipArchetypes = {"mountains"};
        (void)m_drawn.addManifest(manifest, selection, nullptr);
        m_drawn.finish();
        m_drawnBuilt = true;
    }
    return m_drawn;
}

f32 VillageProbe::solidGap(const PhysicsWorld& world, const QueryFilter& filter, std::span<const Capsule> solids, std::vector<BodyHandle>& scratch) {
    f32 gap = kGapCap;
    for (const Capsule& solid : solids) {
        AABB box = solid.bounds();
        box.min -= Vec3{kGapCap};
        box.max += Vec3{kGapCap};
        world.overlapAabb(box, scratch, filter);
        for (const BodyHandle handle : scratch) {
            const RigidBody* body = world.getBody(handle);
            if (body == nullptr) {
                continue;
            }
            const SegmentSeparation s = SpatialQuery::separationSegmentBody(*body, solid.pointA, solid.pointB, solid.radius);
            if (s.valid) {
                gap = std::min(gap, s.separation);
            }
        }
    }
    return gap;
}

void VillageProbe::measure(ProbeSample& sample, const SceneManifest& manifest, const PhysicsWorld& world, const QueryFilter& filter,
                           const combat::BladeShape& shape, std::span<const Capsule> solids) {
    const VisualWorld& seen = drawn(manifest);
    // The eyes.
    const Capsule eye = Capsule::sphere(sample.eye, 0.0f);
    sample.eyeSolidGap = solidGap(world, filter, std::span<const Capsule>{&eye, 1}, m_scratch);
    const VisualNearest eyeNear = seen.nearest(sample.eye, sample.eye, kGapCap);
    sample.eyeDrawnGap          = eyeNear.found ? eyeNear.distance : kGapCap;
    // The sword, as drawn.
    sample.bladeSolidGap = kGapCap;
    sample.bladeDrawnGap = kGapCap;
    sample.bladeThrough  = 0.0f;
    if (!sample.bladeValid) {
        return;
    }
    sample.bladeSolidGap = solidGap(world, filter, solids, m_scratch);
    for (const Capsule& solid : solids) {
        const VisualNearest near = seen.nearest(solid.pointA, solid.pointB, kGapCap);
        if (near.found) {
            sample.bladeDrawnGap = std::min(sample.bladeDrawnGap, near.distance - solid.radius);
        }
    }
    const Vec3 guard  = sample.blade.guard();
    const VisualHit h = seen.raycast(guard, sample.blade.direction, shape.length);
    if (h.hit) {
        sample.bladeThrough = shape.length - h.distance;
    }
}

bool VillageProbe::write(const std::filesystem::path& file) const {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    std::ofstream out(file);
    if (!out) {
        return false;
    }
    out << "frame,time,alpha,ticks,feet_x,feet_y,feet_z,up_x,up_y,up_z,vel_x,vel_y,vel_z,grav_x,grav_y,grav_z,"
           "grounded,weightless,aligned,personal,field,reoriented,reorient_blocked,crushed,"
           "eye_x,eye_y,eye_z,look_x,look_y,look_z,eye_solid_gap,eye_drawn_gap,"
           "blade_status,blade_valid,blade_snapped,blade_reported,blade_origin_x,blade_origin_y,blade_origin_z,"
           "blade_dir_x,blade_dir_y,blade_dir_z,blade_grip,blade_solid_gap,blade_drawn_gap,blade_through,health,camup_x,camup_y,camup_z,frame_dt\n";
    for (const ProbeSample& s : m_samples) {
        out << std::format("{},{:.4f},{:.3f},{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},{:.3f},"
                           "{},{},{},{},{},{},{},{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},"
                           "{},{},{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.1f},{:.4f},{:.4f},{:.4f},{:.6f}\n",
                           s.frame, s.time, s.alpha, s.ticks, s.feet.x, s.feet.y, s.feet.z, s.up.x, s.up.y, s.up.z, s.velocity.x, s.velocity.y,
                           s.velocity.z, s.gravity.x, s.gravity.y, s.gravity.z, s.grounded ? 1 : 0, s.weightless ? 1 : 0, s.aligned ? 1 : 0,
                           s.personal ? 1 : 0, s.field ? 1 : 0, s.reoriented ? 1 : 0, s.reorientBlocked ? 1 : 0, s.crushed ? 1 : 0, s.eye.x,
                           s.eye.y, s.eye.z, s.look.x, s.look.y, s.look.z, s.eyeSolidGap, s.eyeDrawnGap, combat::bladeStatusName(s.bladeStatus),
                           s.bladeValid ? 1 : 0, s.bladeSnapped ? 1 : 0, s.bladeReported, s.blade.origin.x, s.blade.origin.y, s.blade.origin.z,
                           s.blade.direction.x, s.blade.direction.y, s.blade.direction.z, s.blade.grip, s.bladeSolidGap, s.bladeDrawnGap,
                           s.bladeThrough, s.health, s.cameraUp.x, s.cameraUp.y, s.cameraUp.z, s.frameDt);
    }
    return static_cast<bool>(out);
}

bool VillageProbe::writeTicks(const std::filesystem::path& file) const {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    std::ofstream out(file);
    if (!out) {
        return false;
    }
    out << "tick,time,feet_x,feet_y,feet_z,up_x,up_y,up_z,want_x,want_y,want_z,up_error_deg,turn_deg_s,vel_x,vel_y,vel_z,"
           "grav_x,grav_y,grav_z,source,field,fields,field_depth,field_weight,grounded,weightless,aligned,reoriented,reorient_blocked,"
           "crushed,landed,landing_speed,ground_nx,ground_ny,ground_nz,ground,eye_x,eye_y,eye_z,cam_x,cam_y,cam_z,"
           "look_x,look_y,look_z,camup_x,camup_y,camup_z,yaw_deg,pitch_deg,move_x,move_y,move_z,jump,crouch,state,health\n";
    const f32 deg = 57.29578f;
    for (const ProbeTick& t : m_ticks) {
        out << std::format("{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.2f},{:.1f},{:.3f},{:.3f},{:.3f},"
                           "{:.3f},{:.3f},{:.3f},{},{},{},{:.3f},{:.3f},{},{},{},{},{},{},{},{:.2f},{:.3f},{:.3f},{:.3f},{},"
                           "{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.2f},{:.2f},"
                           "{:.2f},{:.2f},{:.2f},{},{},{},{:.1f}\n",
                           t.tick, t.time, t.feet.x, t.feet.y, t.feet.z, t.up.x, t.up.y, t.up.z, t.wantedUp.x, t.wantedUp.y, t.wantedUp.z,
                           t.upError * deg, t.turnSpeed * deg, t.velocity.x, t.velocity.y, t.velocity.z, t.gravity.x, t.gravity.y, t.gravity.z,
                           t.source, t.fieldSerial, t.fields, t.fieldDepth, t.fieldWeight, t.grounded ? 1 : 0, t.weightless ? 1 : 0,
                           t.aligned ? 1 : 0, t.reoriented ? 1 : 0, t.reorientBlocked ? 1 : 0, t.crushed ? 1 : 0, t.landed ? 1 : 0, t.landingSpeed,
                           t.groundNormal.x, t.groundNormal.y, t.groundNormal.z, t.ground.empty() ? "-" : t.ground, t.eye.x, t.eye.y, t.eye.z,
                           t.cameraEye.x, t.cameraEye.y, t.cameraEye.z, t.cameraLook.x, t.cameraLook.y, t.cameraLook.z, t.cameraUp.x, t.cameraUp.y,
                           t.cameraUp.z, t.yaw * deg, t.pitch * deg, t.move.x, t.move.y, t.move.z, t.jump ? 1 : 0, t.crouch ? 1 : 0,
                           static_cast<u32>(t.moveState), t.health);
    }
    return static_cast<bool>(out);
}

// Every stretch in which the body was not aligned with its gravity: when it
// began, how long it lasted, how much of it was on the ground or held back,
// how fast the body and the view turned and how far the eyes went in a tick.
std::string VillageProbe::tickSummary() const {
    std::string text;
    const f32 deg = 57.29578f;
    usize i = 0;
    u32 stretches = 0;
    while (i < m_ticks.size()) {
        if (m_ticks[i].aligned || m_ticks[i].weightless) {
            ++i;
            continue;
        }
        const usize first = i;
        u32 blocked = 0, touching = 0, grounded = 0;
        f32 fastest = 0.0f, eyeStep = 0.0f, error = 0.0f, speedIn = 0.0f;
        while (i < m_ticks.size() && !(m_ticks[i].aligned || m_ticks[i].weightless)) {
            const ProbeTick& t = m_ticks[i];
            blocked  += t.reorientBlocked ? 1u : 0u;
            grounded += t.grounded ? 1u : 0u;
            fastest   = std::max(fastest, t.turnSpeed);
            error     = std::max(error, t.upError);
            if (i > first) {
                eyeStep = std::max(eyeStep, (t.eye - m_ticks[i - 1].eye).length());
            }
            if (t.landed) {
                speedIn = std::max(speedIn, t.landingSpeed);
            }
            touching += (i > first && (t.velocity - m_ticks[i - 1].velocity).length() > 2.0f) ? 1u : 0u;
            ++i;
        }
        const f32 dt = m_ticks.size() > 1 ? m_ticks[1].time - m_ticks[0].time : 1.0f / 120.0f;
        ++stretches;
        if (stretches <= 12) {
            text += std::format("PROBE turn at {:.2f} s: {:.0f} deg to make, {:.2f} s out of line ({} ticks on the ground, {} held back), body up to "
                                "{:.0f} deg/s, eyes up to {:.1f} cm a tick, {} sudden changes of velocity, source {}\n",
                                m_ticks[first].time, error * deg, static_cast<f32>(i - first) * dt, grounded, blocked, fastest * deg, eyeStep * 100.0f,
                                touching, m_ticks[first].source);
        }
    }
    text += std::format("PROBE turns: {}", stretches);
    return text;
}

std::string VillageProbe::summary() const {
    if (m_samples.empty()) {
        return "PROBE: no frames";
    }
    f32 minBladeSolid = kGapCap, minBladeDrawn = kGapCap, maxThrough = 0.0f, minEyeSolid = kGapCap, minEyeDrawn = kGapCap;
    u32 atBladeSolid = 0, atBladeDrawn = 0, atThrough = 0, atEyeSolid = 0, atEyeDrawn = 0;
    u32 obstructed = 0, stowed = 0, snapped = 0, throughFrames = 0, turning = 0, gravityChanges = 0, groundLost = 0, blocked = 0;
    f32 maxTurn = 0.0f, maxViewTurn = 0.0f;
    for (usize i = 0; i < m_samples.size(); ++i) {
        const ProbeSample& s = m_samples[i];
        if (s.bladeValid) {
            if (s.bladeSolidGap < minBladeSolid) { minBladeSolid = s.bladeSolidGap; atBladeSolid = s.frame; }
            if (s.bladeDrawnGap < minBladeDrawn) { minBladeDrawn = s.bladeDrawnGap; atBladeDrawn = s.frame; }
            if (s.bladeThrough > maxThrough) { maxThrough = s.bladeThrough; atThrough = s.frame; }
            throughFrames += s.bladeThrough > 0.02f ? 1u : 0u;
            obstructed += s.bladeStatus == combat::BladeStatus::Obstructed ? 1u : 0u;
            stowed += s.bladeStatus == combat::BladeStatus::Stowed ? 1u : 0u;
            snapped += s.bladeSnapped ? 1u : 0u;
        }
        if (s.eyeSolidGap < minEyeSolid) { minEyeSolid = s.eyeSolidGap; atEyeSolid = s.frame; }
        if (s.eyeDrawnGap < minEyeDrawn) { minEyeDrawn = s.eyeDrawnGap; atEyeDrawn = s.frame; }
        turning += s.aligned ? 0u : 1u;
        blocked += s.reorientBlocked ? 1u : 0u;
        if (i > 0) {
            const ProbeSample& p = m_samples[i - 1];
            // The body turns in the simulation's time (a frame may hold no
            // tick, or several); the view turns in the frame's own. (Until
            // v0.6.7C-R2 both were divided by the simulation's: at 240 frames
            // a second the view read 15,000 deg/s on the frames with no tick.)
            if (s.time > p.time) {
                maxTurn = std::max(maxTurn, std::acos(std::clamp(Vec3::dot(s.up, p.up), -1.0f, 1.0f)) / (s.time - p.time));
            }
            const f32 dt = s.frameDt > 0.0f ? s.frameDt : std::max(s.time - p.time, 1.0e-4f);
            maxViewTurn  = std::max(maxViewTurn, std::atan2(Vec3::cross(s.look, p.look).length(), Vec3::dot(s.look, p.look)) / dt);
            const f32 gs = s.gravity.length(), gp = p.gravity.length();
            if (gs > 0.3f && gp > 0.3f && Vec3::dot(s.gravity, p.gravity) / (gs * gp) < 0.99985f) {
                ++gravityChanges; // its direction changed by more than a degree between two frames
            }
            groundLost += p.grounded && !s.grounded ? 1u : 0u;
        }
    }
    const f32 deg = 57.29578f;
    return std::format(
        "PROBE: {} frames, {:.2f} s\n"
        "PROBE sword vs solid:  nearest {:+.3f} m (frame {}); obstructed {} frames, stowed {}, placed anew {}\n"
        "PROBE sword vs drawn:  nearest {:+.3f} m (frame {}); through a triangle on {} frames, up to {:.3f} m of blade (frame {})\n"
        "PROBE eyes:            {:.3f} m from the nearest body (frame {}), {:.3f} m from the nearest triangle drawn (frame {})\n"
        "PROBE gravity:         direction changed on {} frames; up turning on {} frames, up to {:.0f} deg/s; view up to {:.0f} deg/s; "
        "ground lost {} times; turn refused {} frames",
        m_samples.size(), m_samples.back().time, minBladeSolid, atBladeSolid, obstructed, stowed, snapped, minBladeDrawn, atBladeDrawn,
        throughFrames, maxThrough, atThrough, minEyeSolid, atEyeSolid, minEyeDrawn, atEyeDrawn, gravityChanges, turning, maxTurn * deg,
        maxViewTurn * deg, groundLost, blocked);
}

} // namespace agi::village
