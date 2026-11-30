// v0.6.7C-R1 — what the village's colliders cost, before and after they were
// made to follow what is drawn. Not a test (not in CTest): a short bench that
// builds against the tree of v0.6.7C too (it uses nothing newer), so the same
// source measures both. One line per measurement, medians of `--runs N` (7).
//
//   bodies        how many the scene makes, by type
//   broadphase    bodies whose box overlaps a character-sized box, at 400
//                 places round the houses, the forge and the longhouse
//   raycast       rays from those places at the buildings
//   character     CharacterController::update, walking round house_sw close
//                 to its walls, corners and posts
//   sword         SwordFighter::update and settle, carried round the same
//                 house at rest and attacking every second and a half
//   step          PhysicsWorld::stepFixed with everything asleep, and with
//                 every dynamic body of the village awake

#include "../sandbox/src/village/VillageAssetBuilder.hpp"
#include "agi/Engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace agi;
using namespace agi::combat;
using math::Quat;
using math::Vec3;
using Clock = std::chrono::steady_clock;

constexpr f32 kDt = 1.0f / 120.0f;

[[nodiscard]] f64 nanos(Clock::time_point from) { return std::chrono::duration<f64, std::nano>(Clock::now() - from).count(); }
[[nodiscard]] f64 median(std::vector<f64> v) {
    std::sort(v.begin(), v.end());
    return v.empty() ? 0.0 : v[v.size() / 2];
}

[[nodiscard]] std::filesystem::path findVillageAssetsDir() {
    std::filesystem::path dir = std::filesystem::current_path();
    for (int i = 0; i < 6; ++i) {
        std::error_code ec;
        if (std::filesystem::exists(dir / "assets" / "village" / "kenney", ec)) {
            return std::filesystem::weakly_canonical(dir / "assets" / "village", ec);
        }
        dir = dir.parent_path();
    }
    return std::filesystem::current_path() / "assets" / "village";
}

struct Village {
    SceneManifest              manifest{};
    PhysicsWorld               world{};
    std::vector<SceneBodyInfo> bodies;
    bool                       ok{false};
    Village() {
        const std::filesystem::path dir = findVillageAssetsDir();
        std::string err;
        ok = village::ensureVillageAssetsOnDisk(dir, &err) && manifest.loadFromFile(dir / "nordic_village.scene", &err);
        world.config().fixedDeltaTime = kDt;
        ok = ok && manifest.instantiatePhysicsOnly(world, &err, &bodies);
        if (!ok) {
            std::cerr << "village did not load: " << err << "\n";
        }
    }
    [[nodiscard]] const SceneObjectDesc* object(std::string_view name) const {
        for (const SceneObjectDesc& o : manifest.objects()) {
            if (o.name == name) {
                return &o;
            }
        }
        return nullptr;
    }
};

// Places round the buildings: rings 0.6 m and 2 m outside the footprint of each, 1 m up.
[[nodiscard]] std::vector<Vec3> placesRound(const Village& v) {
    struct Footprint { const char* name; f32 hx; f32 hz; };
    const Footprint houses[] = {{"house_sw", 3.4f, 2.8f}, {"house_nw", 4.0f, 3.0f}, {"house_ne", 3.4f, 2.8f}, {"house_east", 4.0f, 3.0f},
                                {"village_blacksmith", 3.5f, 2.5f}, {"jarl_longhouse", 7.1f, 4.6f}, {"south_watchtower", 2.2f, 2.2f},
                                {"village_well", 1.15f, 1.15f}};
    std::vector<Vec3> out;
    for (const Footprint& h : houses) {
        const SceneObjectDesc* o = v.object(h.name);
        if (o == nullptr) {
            continue;
        }
        for (const f32 margin : {0.6f, 2.0f}) {
            for (int k = 0; k < 25; ++k) {
                const f32 a = math::kTwoPi * static_cast<f32>(k) / 25.0f;
                const f32 c = std::cos(a), s = std::sin(a);
                const f32 t = 1.0f / std::max(std::fabs(c) / (h.hx + margin), std::fabs(s) / (h.hz + margin)); // on the rectangle
                out.push_back(o->position + o->rotation.rotate(Vec3{c * t, 1.0f, s * t}));
            }
        }
    }
    return out;
}

void bodiesOf(const Village& v) {
    u32 statics = 0, dynamics = 0, kinematics = 0;
    for (const RigidBody& b : v.world.bodies()) {
        statics    += b.type == BodyType::Static ? 1u : 0u;
        dynamics   += b.type == BodyType::Dynamic ? 1u : 0u;
        kinematics += b.type == BodyType::Kinematic ? 1u : 0u;
    }
    std::cout << std::format("bodies        {} static, {} dynamic, {} kinematic\n", statics, dynamics, kinematics);
}

void broadphase(const Village& v, int runs) {
    const std::vector<Vec3> places = placesRound(v);
    std::vector<BodyHandle> near;
    u64 total = 0;
    usize most = 0;
    std::vector<f64> each;
    for (int r = 0; r < runs; ++r) {
        total = 0;
        const auto t0 = Clock::now();
        for (int rep = 0; rep < 50; ++rep) {
            for (const Vec3& p : places) {
                const AABB box{p - Vec3{0.45f, 1.0f, 0.45f}, p + Vec3{0.45f, 1.0f, 0.45f}};
                total += v.world.overlapAabb(box, near);
                most = std::max(most, near.size());
            }
        }
        each.push_back(nanos(t0) / (50.0 * static_cast<f64>(places.size())));
    }
    std::cout << std::format("broadphase    {:.2f} bodies near a character-sized box on average ({} at most), {:.0f} ns a query, {} places\n",
                             static_cast<f64>(total) / (50.0 * static_cast<f64>(places.size())), most, median(each), places.size());
}

void raycasts(const Village& v, int runs) {
    const std::vector<Vec3> places = placesRound(v);
    std::vector<f64> each;
    u64 hits = 0;
    for (int r = 0; r < runs; ++r) {
        hits = 0;
        const auto t0 = Clock::now();
        for (int rep = 0; rep < 10; ++rep) {
            for (usize i = 0; i < places.size(); ++i) {
                for (int k = 0; k < 8; ++k) {
                    const f32 a = math::kTwoPi * static_cast<f32>(k) / 8.0f + 0.1f * static_cast<f32>(i);
                    const Vec3 dir = Vec3{std::cos(a), 0.25f * static_cast<f32>(k % 3) - 0.2f, std::sin(a)}.normalized();
                    hits += v.world.raycast(places[i] + Vec3{0.0f, 0.5f, 0.0f}, dir, 12.0f).hit ? 1u : 0u;
                }
            }
        }
        each.push_back(nanos(t0) / (10.0 * 8.0 * static_cast<f64>(places.size())));
    }
    std::cout << std::format("raycast       {:.0f} ns a ray of 12 m ({} of {} hit)\n", median(each), hits, 80u * places.size());
}

// Round house_sw, 0.75 m from its walls: corners, posts, the porch step, the eaves overhead.
void characterAndSword(int runs) {
    std::vector<f64> character, sword;
    u32 blocked = 0;
    f32 walked  = 0.0f;
    BladeStats work{};
    for (int r = 0; r < runs; ++r) {
        Village v;
        const SceneObjectDesc* house = v.object("house_sw");
        if (!v.ok || house == nullptr) {
            return;
        }
        const auto at = [&](f32 x, f32 z) { return house->position + house->rotation.rotate(Vec3{x, 0.05f, z}); };
        const Vec3 route[] = {at(3.95f, -3.5f), at(3.95f, 3.35f), at(-3.95f, 3.35f), at(-3.95f, -3.5f)};
        CharacterController body(v.world);
        body.teleport(route[0]);
        SwordFighter fighter{};
        fighter.setDeferredSettle(true);
        usize next   = 1;
        f64 tBody    = 0.0, tSword = 0.0;
        const int ticks = 2160; // 18 s: three times round
        blocked = 0;
        walked  = 0.0f;
        for (int i = 0; i < ticks; ++i) {
            Vec3 to = route[next] - body.position();
            to.y    = 0.0f;
            if (to.length() < 0.4f) {
                next = (next + 1) % 4;
                to   = route[next] - body.position();
                to.y = 0.0f;
            }
            const Vec3 ahead = to.normalized();
            // The view is kept a little towards the house: the sword is on that side.
            Vec3 inwards = house->position - body.position();
            inwards.y    = 0.0f;
            const Vec3 look = (ahead + inwards.normalized() * 0.6f).normalized();
            CharacterInput in{};
            in.move = ahead;
            const Vec3 before = body.position();
            SwordInput press{};
            press.lightPressed = i % 180 == 90;
            press.heavyPressed = i % 180 == 0 && i > 0;
            const Vec3 right = Vec3::cross(body.up(), look);
            SwordFrame frame{body.position() + body.up() * 1.42f + right * 0.20f + look * 0.15f, look, body.up()};
            auto t0 = Clock::now();
            fighter.update(press, frame, v.world, body.queryFilter(), 1.0f, kDt);
            tSword += nanos(t0);
            t0 = Clock::now();
            body.update(in, kDt);
            tBody += nanos(t0);
            v.world.stepFixed(kDt);
            frame.origin = body.position() + body.up() * 1.42f + right * 0.20f + look * 0.15f;
            t0 = Clock::now();
            fighter.settle(frame, v.world, body.queryFilter(), kDt);
            tSword += nanos(t0);
            walked  += (body.position() - before).length();
            blocked += fighter.solid().status() != BladeStatus::Free ? 1u : 0u;
            work.casts       += fighter.solid().stats().casts;
            work.evaluations += fighter.solid().stats().evaluations;
            work.candidates  += fighter.solid().stats().candidates;
        }
        character.push_back(tBody / ticks);
        sword.push_back(tSword / ticks);
    }
    const f64 ticksAll = 2160.0 * runs;
    std::cout << std::format("character     {:.0f} ns an update, round house_sw close to its walls ({:.0f} m walked in 18 s)\n", median(character), walked);
    std::cout << std::format("sword         {:.0f} ns a tick (update and settle), not at the pose asked for on {} of 2160 ticks; a tick: {:.1f} bodies near, "
                             "{:.1f} sweeps, {:.0f} distances\n",
                             median(sword), blocked, work.candidates / ticksAll, work.casts / ticksAll, work.evaluations / ticksAll);
}

void steps(int runs) {
    std::vector<f64> asleep, awake;
    u32 contacts = 0, pairs = 0;
    for (int r = 0; r < runs; ++r) {
        Village v;
        if (!v.ok) {
            return;
        }
        for (int i = 0; i < 240; ++i) {
            v.world.stepFixed(kDt); // what is not at rest when loaded comes to rest
        }
        auto t0 = Clock::now();
        for (int i = 0; i < 600; ++i) {
            v.world.stepFixed(kDt);
        }
        asleep.push_back(nanos(t0) / 600.0);
        // Every dynamic body of the village thrown up half a metre: all awake, all landing on what they stood on.
        for (const SceneBodyInfo& info : v.bodies) {
            if (RigidBody* b = v.world.getBodyMut(info.body); b != nullptr && b->type == BodyType::Dynamic) {
                b->linearVelocity = {0.3f, 3.0f, 0.2f};
                v.world.wakeBody(info.body);
            }
        }
        contacts = 0;
        pairs    = 0;
        t0 = Clock::now();
        for (int i = 0; i < 360; ++i) {
            v.world.stepFixed(kDt);
            contacts = std::max(contacts, v.world.lastStepStats().contactPoints);
            pairs    = std::max(pairs, v.world.lastStepStats().activePairs);
        }
        awake.push_back(nanos(t0) / 360.0);
    }
    std::cout << std::format("step          {:.0f} ns with everything asleep; {:.0f} ns with every dynamic body awake (at most {} pairs, {} contact points)\n",
                             median(asleep), median(awake), pairs, contacts);
}

} // namespace

int main(int argc, char** argv) {
    int runs = 7;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--runs") == 0) {
            runs = std::max(1, std::atoi(argv[i + 1]));
        }
    }
    Village v;
    if (!v.ok) {
        return 1;
    }
    bodiesOf(v);
    broadphase(v, runs);
    raycasts(v, runs);
    characterAndSword(runs);
    steps(runs);
    return 0;
}
