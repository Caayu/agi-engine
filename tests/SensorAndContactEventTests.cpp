// v0.6.6C Sensors & Contact Events: what PhysicsWorld tells of bodies meeting
// volumes and each other, read after the step.
//
//   sensors    enter and exit once; staying is a state; a body asleep inside
//              stays inside and is not woken; a sensor created, moved or
//              edited looks at everything; teleports; removal of body and of
//              sensor; filters; a disabled sensor; the character's proxies;
//              a fast body crossing a thin sensor inside one step; several
//              sensors; clear(); no effect on the simulation; no allocation
//   contacts   begin and end for bodies that ask; resting and sleeping are
//              not an end; bounce; removal; nobody asked, nothing listed; no
//              effect on the simulation
//
// `--report` prints the measurements the assertions are made on.

#include "agi/Engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <memory>
#include <vector>

namespace {

using namespace agi;
using math::Quat;
using math::Vec3;

int  g_failures = 0;
bool g_report   = false;

void check(bool condition, const char* expr, const char* file, int line) {
    if (!condition) {
        std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        ++g_failures;
    }
}
#define AGI_EXPECT(cond) check((cond), #cond, __FILE__, __LINE__)

void report(const std::string& text) {
    if (g_report) {
        std::cout << text << "\n";
    }
}

constexpr f32 kDt = 1.0f / 120.0f;

BodyHandle addFloor(PhysicsWorld& world) {
    return world.createBody(BodyType::Static, Collider::makeBox({30.0f, 0.5f, 30.0f}), PhysicsMaterial::stone(), {0.0f, -0.5f, 0.0f});
}
BodyHandle addBox(PhysicsWorld& world, const Vec3& half, const Vec3& position, BodyType type = BodyType::Dynamic) {
    return world.createBody(type, Collider::makeBox(half), PhysicsMaterial::wood(), position);
}
SensorHandle addSensor(PhysicsWorld& world, const Collider& shape, const Vec3& position, u64 userData = 0) {
    SensorDesc desc{};
    desc.shape    = shape;
    desc.position = position;
    desc.userData = userData;
    return world.createSensor(desc);
}

// Events of the last step, counted.
struct Seen {
    u32 enters{0};
    u32 exits{0};
    void add(const PhysicsWorld& world, SensorHandle sensor = {}, BodyHandle body = {}) {
        for (const SensorEvent& e : world.sensorEvents()) {
            if ((!sensor.isNull() && e.sensor != sensor) || (!body.isNull() && e.body != body)) continue;
            enters += e.type == SensorEventType::Enter ? 1u : 0u;
            exits  += e.type == SensorEventType::Exit ? 1u : 0u;
        }
    }
};
u32 countEvents(const PhysicsWorld& world, SensorEventType type) {
    u32 n = 0;
    for (const SensorEvent& e : world.sensorEvents()) n += e.type == type ? 1u : 0u;
    return n;
}

// ---------------------------------------------------------------------------
// Sensors
// ---------------------------------------------------------------------------
void testEnterStayExit() {
    PhysicsWorld world{};
    addFloor(world);
    const SensorHandle zone = addSensor(world, Collider::makeBox({1.0f, 0.5f, 1.0f}), {0.0f, 3.0f, 0.0f}, 77u);
    const BodyHandle ball   = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::rubber(), {0.0f, 6.0f, 0.0f});
    AGI_EXPECT(!zone.isNull() && world.sensorCount() == 1u && world.isAlive(zone));

    Seen seen{};
    int enterTick = -1, exitTick = -1, ticksInside = 0;
    std::vector<BodyHandle> inside;
    for (int i = 0; i < 200; ++i) {
        world.stepFixed(kDt);
        const u32 before = seen.enters + seen.exits;
        seen.add(world);
        for (const SensorEvent& e : world.sensorEvents()) {
            AGI_EXPECT(e.sensor == zone && e.body == ball && e.userData == 77u);
            if (e.type == SensorEventType::Enter) enterTick = i;
            if (e.type == SensorEventType::Exit) {
                exitTick = i;
                AGI_EXPECT(e.reason == SensorExitReason::Left);
            }
        }
        (void)before;
        if (world.sensorContains(zone, ball)) {
            ++ticksInside;
            AGI_EXPECT(world.sensorOverlaps(zone, inside) == 1u && inside[0] == ball);
            // Inside by the shapes, not by the centre: the ball is within reach of the box.
            const f32 y = world.getBody(ball)->position.y;
            AGI_EXPECT(y < 3.5f + 0.2f + 0.05f && y > 2.5f - 0.2f - 0.05f);
        }
        if (exitTick >= 0) break;
    }
    report(std::format("\n== Ball through a 1 m tall sensor: enters at tick {}, exits at tick {}, inside for {} ticks,"
                       " {} enter / {} exit events ==", enterTick, exitTick, ticksInside, seen.enters, seen.exits));
    AGI_EXPECT(seen.enters == 1u && seen.exits == 1u);
    AGI_EXPECT(enterTick > 0 && exitTick > enterTick);
    AGI_EXPECT(ticksInside == exitTick - enterTick); // contained from the Enter until the step of the Exit
    AGI_EXPECT(!world.sensorContains(zone, ball) && world.sensorOverlaps(zone, inside) == 0u);
    AGI_EXPECT(world.lastStepStats().sensorOverlaps == 0u);
    // A sensor is not a body and nothing collides with it or hits it.
    AGI_EXPECT(world.bodyCount() == 2u);
    AGI_EXPECT(!world.raycast({-5.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 10.0f).hit);
    AGI_EXPECT(world.overlapSphere({0.0f, 3.0f, 0.0f}, 0.4f, inside) == 0u);
}

void testSleepingBodies() {
    PhysicsWorld world{};
    addFloor(world);
    const SensorHandle zone = addSensor(world, Collider::makeBox({2.0f, 1.0f, 2.0f}), {0.0f, 1.0f, 0.0f});
    const BodyHandle crate  = addBox(world, {0.3f, 0.3f, 0.3f}, {0.0f, 0.31f, 0.0f});
    u32 enters = 0, exits = 0, eventsWhileAsleep = 0;
    for (int i = 0; i < 4 * 120; ++i) {
        world.stepFixed(kDt);
        enters += countEvents(world, SensorEventType::Enter);
        exits  += countEvents(world, SensorEventType::Exit);
        if (world.getBody(crate)->isSleeping) eventsWhileAsleep += static_cast<u32>(world.sensorEvents().size());
    }
    AGI_EXPECT(world.getBody(crate)->isSleeping);
    AGI_EXPECT(enters == 1u && exits == 0u && eventsWhileAsleep == 0u);
    AGI_EXPECT(world.sensorContains(zone, crate) && world.lastStepStats().sensorOverlaps == 1u);

    // A second sensor made around the sleeping crate: it enters, still asleep.
    const SensorHandle late = addSensor(world, Collider::makeSphere(1.0f), {0.2f, 0.3f, 0.0f});
    world.stepFixed(kDt);
    Seen seen{};
    seen.add(world, late, crate);
    AGI_EXPECT(seen.enters == 1u && seen.exits == 0u);
    AGI_EXPECT(world.getBody(crate)->isSleeping);

    // The first one moved away: it exits, still asleep. Moved back: it enters.
    AGI_EXPECT(world.setSensorPose(zone, {20.0f, 1.0f, 0.0f}, Quat::identity()));
    world.stepFixed(kDt);
    seen = {};
    seen.add(world, zone, crate);
    AGI_EXPECT(seen.enters == 0u && seen.exits == 1u && !world.sensorContains(zone, crate));
    AGI_EXPECT(world.setSensorPose(zone, {0.0f, 1.0f, 0.0f}, Quat::identity()));
    world.stepFixed(kDt);
    seen = {};
    seen.add(world, zone, crate);
    AGI_EXPECT(seen.enters == 1u && seen.exits == 0u && world.sensorContains(zone, crate));
    AGI_EXPECT(world.getBody(crate)->isSleeping); // a sensor never wakes a body

    // Nothing moves, nothing is said, however long.
    u32 quiet = 0;
    for (int i = 0; i < 240; ++i) {
        world.stepFixed(kDt);
        quiet += static_cast<u32>(world.sensorEvents().size());
    }
    AGI_EXPECT(quiet == 0u && world.sensorContains(zone, crate) && world.sensorContains(late, crate));

    // Shoved out of both.
    world.getBodyMut(crate)->applyImpulse({world.getBody(crate)->mass * 9.0f, 0.0f, 0.0f});
    exits = 0;
    for (int i = 0; i < 3 * 120; ++i) {
        world.stepFixed(kDt);
        exits += countEvents(world, SensorEventType::Exit);
    }
    report(std::format("\n== Crate shoved out of two sensors: {} exits, now at x = {:.2f} m ==", exits, world.getBody(crate)->position.x));
    AGI_EXPECT(exits == 2u && !world.sensorContains(zone, crate) && !world.sensorContains(late, crate));
}

void testTeleportsAndRemoval() {
    PhysicsWorld world{};
    addFloor(world);
    const SensorHandle zone = addSensor(world, Collider::makeBox({1.0f, 1.0f, 1.0f}), {0.0f, 1.0f, 0.0f}, 5u);
    const BodyHandle a      = addBox(world, {0.2f, 0.2f, 0.2f}, {10.0f, 0.21f, 0.0f});
    const BodyHandle lift   = addBox(world, {0.2f, 0.2f, 0.2f}, {12.0f, 3.0f, 0.0f}, BodyType::Kinematic);
    for (int i = 0; i < 2 * 120; ++i) world.stepFixed(kDt);
    AGI_EXPECT(world.getBody(a)->isSleeping && !world.sensorContains(zone, a));

    // Teleported in: enters where it is, in the next step. No sweep.
    world.teleportBody(a, {0.0f, 0.21f, 0.0f}, Quat::identity());
    world.stepFixed(kDt);
    Seen seen{};
    seen.add(world, zone, a);
    AGI_EXPECT(seen.enters == 1u && world.sensorContains(zone, a));
    // A kinematic body at rest, moved by hand: not simulated, still seen.
    world.teleportBody(lift, {0.5f, 1.0f, 0.5f}, Quat::identity());
    world.stepFixed(kDt);
    seen = {};
    seen.add(world, zone, lift);
    AGI_EXPECT(seen.enters == 1u && world.sensorContains(zone, lift));
    world.getBodyMut(lift)->position = {30.0f, 1.0f, 0.0f}; // a pose written through getBodyMut
    world.stepFixed(kDt);
    seen = {};
    seen.add(world, zone, lift);
    AGI_EXPECT(seen.exits == 1u && !world.sensorContains(zone, lift));

    // Removed while inside: an Exit with the handle it had.
    for (int i = 0; i < 2 * 120; ++i) world.stepFixed(kDt);
    AGI_EXPECT(world.removeBody(a));
    AGI_EXPECT(world.sensorEvents().empty() || world.sensorEvents()[0].body != a); // told by the next step, not now
    world.stepFixed(kDt);
    bool told = false;
    for (const SensorEvent& e : world.sensorEvents()) {
        told |= e.type == SensorEventType::Exit && e.reason == SensorExitReason::BodyRemoved && e.body == a && e.sensor == zone &&
                e.userData == 5u;
    }
    AGI_EXPECT(told && !world.isAlive(a));
    world.stepFixed(kDt);
    AGI_EXPECT(world.sensorEvents().empty());
    // A new body in the freed slot is a new body: it enters as itself.
    const BodyHandle b = addBox(world, {0.2f, 0.2f, 0.2f}, {0.0f, 0.21f, 0.0f});
    world.stepFixed(kDt);
    seen = {};
    seen.add(world, zone, b);
    AGI_EXPECT(seen.enters == 1u && b != a && world.sensorContains(zone, b) && !world.sensorContains(zone, a));

    // The sensor removed: what was inside exits, with its userData.
    AGI_EXPECT(world.removeSensor(zone));
    AGI_EXPECT(!world.isAlive(zone) && world.getSensor(zone) == nullptr && !world.removeSensor(zone));
    world.stepFixed(kDt);
    told = false;
    for (const SensorEvent& e : world.sensorEvents()) {
        told |= e.type == SensorEventType::Exit && e.reason == SensorExitReason::SensorRemoved && e.body == b && e.sensor == zone &&
                e.userData == 5u;
    }
    AGI_EXPECT(told && world.sensorEvents().size() == 1u);
    std::vector<BodyHandle> inside;
    AGI_EXPECT(world.sensorOverlaps(zone, inside) == 0u && !world.sensorContains(zone, b));
    AGI_EXPECT(!world.setSensorPose(zone, {}, Quat::identity()) && world.getSensorMut(zone) == nullptr);

    // Removal with no body left in the world is still told.
    PhysicsWorld small{};
    const SensorHandle s = addSensor(small, Collider::makeSphere(1.0f), {0.0f, 0.0f, 0.0f});
    const BodyHandle only = addBox(small, {0.1f, 0.1f, 0.1f}, {0.0f, 0.0f, 0.0f}, BodyType::Kinematic);
    small.stepFixed(kDt);
    AGI_EXPECT(small.sensorContains(s, only));
    small.removeBody(only);
    small.stepFixed(kDt);
    AGI_EXPECT(small.sensorEvents().size() == 1u && small.sensorEvents()[0].reason == SensorExitReason::BodyRemoved);

    // clear() takes the sensors with it and what was not read.
    small.clear();
    AGI_EXPECT(small.sensorCount() == 0u && !small.isAlive(s) && small.sensorEvents().empty());
    small.stepFixed(kDt);
    AGI_EXPECT(small.sensorEvents().empty());
    // Refused: shapes that are not volumes, poses that are not numbers.
    AGI_EXPECT(small.createSensor(SensorDesc{Collider::makeSphere(0.0f)}).isNull());
    AGI_EXPECT(small.createSensor(SensorDesc{Collider::makeBox({1.0f, -1.0f, 1.0f})}).isNull());
    SensorDesc bad{};
    bad.shape    = Collider::makeSphere(1.0f);
    bad.position = {std::nanf(""), 0.0f, 0.0f};
    AGI_EXPECT(small.createSensor(bad).isNull());
}

void testFiltersAndDisabling() {
    PhysicsWorld world{};
    const BodyHandle floor = addFloor(world);
    // Statics are not seen by default: the floor crosses this sensor.
    const SensorHandle plain = addSensor(world, Collider::makeBox({2.0f, 1.0f, 2.0f}), {0.0f, 0.5f, 0.0f});
    SensorDesc desc{};
    desc.shape            = Collider::makeBox({2.0f, 1.0f, 2.0f});
    desc.position         = {0.0f, 0.5f, 0.0f};
    desc.filter.bodyTypes = kQueryAllBodies;
    const SensorHandle everything = world.createSensor(desc);
    desc.filter.bodyTypes = static_cast<u8>(kQueryKinematic | kQueryDynamic);
    desc.filter.maskBits  = 0x2u; // only bodies of category 2
    const SensorHandle picky = world.createSensor(desc);
    const BodyHandle one = addBox(world, {0.2f, 0.2f, 0.2f}, {-0.5f, 0.21f, 0.0f});
    const BodyHandle two = addBox(world, {0.2f, 0.2f, 0.2f}, {0.5f, 0.21f, 0.0f});
    world.setCollisionFilter(two, CollisionFilter{0x2u, 0xFFFFFFFFu});
    desc.filter            = QueryFilter{};
    desc.filter.bodyTypes  = static_cast<u8>(kQueryKinematic | kQueryDynamic);
    desc.filter.ignoreBody = one;
    const SensorHandle notOne = world.createSensor(desc);
    world.stepFixed(kDt);
    std::vector<BodyHandle> inside;
    AGI_EXPECT(world.sensorOverlaps(plain, inside) == 2u && !world.sensorContains(plain, floor));
    AGI_EXPECT(world.sensorOverlaps(everything, inside) == 3u && world.sensorContains(everything, floor));
    AGI_EXPECT(world.sensorOverlaps(picky, inside) == 1u && inside[0] == two);
    AGI_EXPECT(world.sensorOverlaps(notOne, inside) == 1u && inside[0] == two);
    AGI_EXPECT(world.sensorEvents().size() == 7u && countEvents(world, SensorEventType::Enter) == 7u);

    // A body whose category changes leaves the sensors that no longer accept it and enters the others.
    world.setCollisionFilter(one, CollisionFilter{0x2u, 0xFFFFFFFFu});
    world.stepFixed(kDt);
    AGI_EXPECT(world.sensorContains(picky, one) && world.sensorEvents().size() == 1u);
    world.setCollisionFilter(two, CollisionFilter{0x1u, 0xFFFFFFFFu});
    world.stepFixed(kDt);
    AGI_EXPECT(!world.sensorContains(picky, two) && world.sensorContains(picky, one));
    AGI_EXPECT(world.sensorEvents().size() == 1u && world.sensorEvents()[0].type == SensorEventType::Exit);

    // Disabled: empty at once (told by the step); enabled: full again.
    world.getSensorMut(plain)->enabled = false;
    world.stepFixed(kDt);
    Seen seen{};
    seen.add(world, plain);
    AGI_EXPECT(seen.exits == 2u && seen.enters == 0u && world.sensorOverlaps(plain, inside) == 0u);
    for (int i = 0; i < 30; ++i) {
        world.stepFixed(kDt);
        seen = {};
        seen.add(world, plain);
        AGI_EXPECT(seen.enters == 0u && seen.exits == 0u);
    }
    world.getSensorMut(plain)->enabled = true;
    world.stepFixed(kDt);
    seen = {};
    seen.add(world, plain);
    AGI_EXPECT(seen.enters == 2u && world.sensorOverlaps(plain, inside) == 2u);
    // Its shape edited to something small: both leave.
    world.getSensorMut(plain)->shape = Collider::makeSphere(0.05f);
    world.getSensorMut(plain)->position = {0.0f, 5.0f, 0.0f};
    world.stepFixed(kDt);
    AGI_EXPECT(world.sensorOverlaps(plain, inside) == 0u);
}

void testFastBodyAndSubsteps() {
    // A small ball at 60 m/s crosses a sensor 10 cm thick in a fraction of a
    // step. The step takes CCD substeps for it; the sensor sees them all and
    // tells the crossing once.
    PhysicsWorld world{};
    world.config().gravity = {0.0f, 0.0f, 0.0f};
    const SensorHandle sheet = addSensor(world, Collider::makeBox({0.05f, 2.0f, 2.0f}), {0.0f, 0.0f, 0.0f});
    const BodyHandle ball    = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.1f), PhysicsMaterial::metal(), {-3.3f, 0.0f, 0.0f});
    world.getBodyMut(ball)->linearVelocity = {60.0f, 0.0f, 0.0f};
    world.getBodyMut(ball)->material.linearDamping = 0.0f;
    Seen seen{};
    u32 stepsWithBoth = 0, substeps = 0, mostEventsInAStep = 0;
    for (int i = 0; i < 24; ++i) {
        world.stepFixed(kDt);
        substeps = std::max(substeps, world.lastStepStats().ccdSubSteps);
        Seen now{};
        now.add(world, sheet, ball);
        seen.enters += now.enters;
        seen.exits  += now.exits;
        stepsWithBoth += (now.enters == 1u && now.exits == 1u) ? 1u : 0u;
        mostEventsInAStep = std::max(mostEventsInAStep, static_cast<u32>(world.sensorEvents().size()));
    }
    report(std::format("\n== Ball at 60 m/s (0.5 m a step, {} substeps) through a 10 cm sensor: {} enter, {} exit, both in one step: {} ==",
                       substeps, seen.enters, seen.exits, stepsWithBoth));
    AGI_EXPECT(substeps >= 8u);
    AGI_EXPECT(seen.enters == 1u && seen.exits == 1u);
    AGI_EXPECT(mostEventsInAStep == 2u && stepsWithBoth == 1u); // in and out inside the seventh step (-0.3 m to 0.2 m)
    AGI_EXPECT(!world.sensorContains(sheet, ball));

    // Substeps do not multiply what is told of a body that stays inside.
    PhysicsWorld inside{};
    inside.config().gravity = {0.0f, 0.0f, 0.0f};
    const SensorHandle room = addSensor(inside, Collider::makeBox({40.0f, 2.0f, 2.0f}), {0.0f, 0.0f, 0.0f});
    const BodyHandle fast   = inside.createBody(BodyType::Dynamic, Collider::makeSphere(0.1f), PhysicsMaterial::metal(), {-30.0f, 0.0f, 0.0f});
    inside.getBodyMut(fast)->linearVelocity = {60.0f, 0.0f, 0.0f};
    u32 events = 0;
    for (int i = 0; i < 60; ++i) {
        inside.stepFixed(kDt);
        events += static_cast<u32>(inside.sensorEvents().size());
    }
    AGI_EXPECT(events == 1u && inside.sensorContains(room, fast));
}

void testCharacterAndSeveralSensors() {
    PhysicsWorld world{};
    addFloor(world);
    SensorDesc desc{};
    desc.shape               = Collider::makeBox({1.0f, 1.5f, 1.0f});
    desc.position            = {4.0f, 1.5f, 0.0f};
    desc.filter.categoryBits = 0xFFFFFFFFu;
    desc.filter.maskBits     = kCharacterCollisionCategory; // the character only
    const SensorHandle door  = world.createSensor(desc);
    desc.filter.maskBits     = 0xFFFFFFFFu;
    desc.position            = {4.5f, 1.5f, 0.0f};
    const SensorHandle wide  = world.createSensor(desc);
    const BodyHandle crate   = addBox(world, {0.3f, 0.3f, 0.3f}, {4.2f, 0.31f, 0.5f});

    CharacterController character(world);
    character.teleport({0.0f, 0.0f, 0.0f});
    CharacterInput walk{};
    walk.move = {1.0f, 0.0f, 0.0f};
    auto isProxy = [&](BodyHandle h) {
        const std::span<const BodyHandle> proxies = character.proxyBodies();
        return std::find(proxies.begin(), proxies.end(), h) != proxies.end();
    };
    u32 characterEnters = 0, characterExits = 0, crateInDoor = 0;
    bool wasInside = false, cameIn = false, wentOut = false;
    for (int i = 0; i < 6 * 120; ++i) {
        character.update(walk, kDt);
        world.stepFixed(kDt);
        for (const SensorEvent& e : world.sensorEvents()) {
            if (e.sensor != door) continue;
            if (e.body == crate) ++crateInDoor;
            if (isProxy(e.body)) {
                characterEnters += e.type == SensorEventType::Enter ? 1u : 0u;
                characterExits  += e.type == SensorEventType::Exit ? 1u : 0u;
            }
        }
        // "The character is inside" for the game: any of its proxies is.
        bool inside = false;
        for (const BodyHandle proxy : character.proxyBodies()) inside |= world.sensorContains(door, proxy);
        cameIn  |= inside && !wasInside;
        wentOut |= !inside && wasInside;
        wasInside = inside;
    }
    report(std::format("\n== Character walking through a sensor that sees only it: {} proxy enters, {} proxy exits, feet at x = {:.2f} m ==",
                       characterEnters, characterExits, character.position().x));
    AGI_EXPECT(character.position().x > 6.0f);
    AGI_EXPECT(cameIn && wentOut);
    AGI_EXPECT(characterEnters == characterExits && characterEnters >= 1u && characterEnters <= character.proxyBodies().size());
    AGI_EXPECT(crateInDoor == 0u);                 // the filter keeps the crate out of this one
    AGI_EXPECT(world.sensorContains(wide, crate)); // and it is in the other
}

// A scene with things falling, the same with and without sensors: the bodies
// must end bit for bit where they would have.
u64 fallHash(bool withSensors, bool listenContacts) {
    PhysicsWorld world{};
    addFloor(world);
    if (withSensors) {
        addSensor(world, Collider::makeBox({3.0f, 1.0f, 3.0f}), {0.0f, 1.0f, 0.0f});
        addSensor(world, Collider::makeSphere(2.0f), {1.0f, 3.0f, 0.0f});
    }
    std::vector<BodyHandle> bodies;
    for (int i = 0; i < 12; ++i) {
        const f32 x = static_cast<f32>(i % 4) * 0.7f - 1.0f;
        const f32 y = 1.0f + static_cast<f32>(i) * 0.6f;
        bodies.push_back((i % 3 == 0)
            ? world.createBody(BodyType::Dynamic, Collider::makeSphere(0.25f), PhysicsMaterial::rubber(), {x, y, 0.1f * static_cast<f32>(i % 2)})
            : addBox(world, {0.25f, 0.2f, 0.3f}, {x, y, 0.0f}));
        world.getBodyMut(bodies.back())->reportContacts = listenContacts;
    }
    for (int i = 0; i < 5 * 120; ++i) world.stepFixed(kDt);
    u64 hash = 1469598103934665603ull;
    for (const BodyHandle h : bodies) {
        const RigidBody& b = *world.getBody(h);
        const f32 values[7] = {b.position.x, b.position.y, b.position.z, b.rotation.x, b.rotation.y, b.rotation.z, b.rotation.w};
        for (const f32 v : values) {
            u32 bits = 0;
            std::memcpy(&bits, &v, sizeof(bits));
            hash = (hash ^ bits) * 1099511628211ull;
        }
    }
    return hash;
}

void testNoEffectOnSimulation() {
    const u64 plain = fallHash(false, false);
    AGI_EXPECT(fallHash(true, false) == plain);
    AGI_EXPECT(fallHash(false, true) == plain);
    AGI_EXPECT(fallHash(true, true) == plain);
}

void testSensorSteadyState() {
    PhysicsWorld world{};
    addFloor(world);
    const SensorHandle zone = addSensor(world, Collider::makeBox({1.0f, 0.4f, 1.0f}), {0.0f, 1.2f, 0.0f});
    const BodyHandle ball   = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::rubber(), {0.0f, 3.0f, 0.0f});
    for (int i = 0; i < 240; ++i) world.stepFixed(kDt); // capacities settle
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    u32 events = 0;
    for (int i = 0; i < 2400; ++i) {
        world.stepFixed(kDt);
        events += static_cast<u32>(world.sensorEvents().size());
        if ((i % 240) == 239) {
            world.teleportBody(ball, {0.0f, 3.0f, 0.0f}, Quat::identity()); // dropped through again
            world.getBodyMut(ball)->linearVelocity = Vec3::zero();
        }
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== Ball dropped through a sensor for 20 s: {} events, {} allocations{} ==", events, delta.allocations,
                       MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    AGI_EXPECT(events >= 20u && world.isAlive(zone));
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

// ---------------------------------------------------------------------------
// Contact events
// ---------------------------------------------------------------------------
void testContactBeginAndEnd() {
    PhysicsWorld world{};
    const BodyHandle floor = addFloor(world);
    const BodyHandle ball  = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::rubber(), {0.0f, 2.0f, 0.0f});
    const BodyHandle quiet = world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::rubber(), {5.0f, 2.0f, 0.0f});
    world.getBodyMut(ball)->reportContacts = true;
    u32 begins = 0, ends = 0, eventsAtRest = 0;
    f32 firstImpulse = 0.0f;
    int lastEvent = 0;
    std::vector<ContactPair> pairs;
    for (int i = 0; i < 8 * 120; ++i) {
        world.stepFixed(kDt);
        for (const ContactEvent& e : world.contactEvents()) {
            AGI_EXPECT((e.bodyA == ball || e.bodyB == ball) && (e.bodyA == floor || e.bodyB == floor)); // never the one that did not ask
            AGI_EXPECT(e.bodyA.index < e.bodyB.index && !e.bodyRemoved);
            if (e.type == ContactEventType::Begin) {
                ++begins;
                if (firstImpulse == 0.0f) firstImpulse = e.peakNormalImpulse;
                AGI_EXPECT(world.areTouching(ball, floor) || ends + 1u == begins);
            } else {
                ++ends;
            }
            lastEvent = i;
        }
        if (world.getBody(ball)->isSleeping) eventsAtRest += static_cast<u32>(world.contactEvents().size());
    }
    const f32 mass = world.getBody(ball)->mass;
    report(std::format("\n== Rubber ball dropped 1.8 m: {} begins, {} ends, first impulse {:.2f} N*s (m v = {:.2f}), last event at {:.2f} s,"
                       " asleep {}, touching {} ==", begins, ends, firstImpulse, mass * std::sqrt(2.0f * 9.81f * 1.8f),
                       static_cast<f32>(lastEvent) * kDt, world.getBody(ball)->isSleeping, world.areTouching(ball, floor)));
    AGI_EXPECT(begins >= 3u);                 // it bounced
    AGI_EXPECT(begins == ends + 1u);          // and the last contact has not ended
    AGI_EXPECT(firstImpulse > mass * 5.0f);   // stopping 5.9 m/s and sending it back up
    AGI_EXPECT(world.getBody(ball)->isSleeping && eventsAtRest == 0u);
    AGI_EXPECT(world.areTouching(ball, floor) && world.areTouching(floor, ball)); // asleep is still touching
    AGI_EXPECT(!world.areTouching(quiet, floor));                                  // nobody asked about that one
    AGI_EXPECT(world.contactPairs(pairs) == 1u && world.lastStepStats().contactPairs == 1u);
    AGI_EXPECT(pairs[0].bodyA == floor && pairs[0].bodyB == ball);

    // Lifted away: an End.
    world.teleportBody(ball, {0.0f, 3.0f, 0.0f}, Quat::identity());
    world.stepFixed(kDt);
    AGI_EXPECT(world.contactEvents().size() == 1u && world.contactEvents()[0].type == ContactEventType::End);
    AGI_EXPECT(!world.areTouching(ball, floor) && world.contactPairs(pairs) == 0u);

    // Lands again; the floor is removed under it: an End that says so.
    for (int i = 0; i < 20 * 120 && !world.getBody(ball)->isSleeping; ++i) world.stepFixed(kDt);
    AGI_EXPECT(world.getBody(ball)->isSleeping && world.areTouching(ball, floor));
    world.removeBody(floor);
    world.stepFixed(kDt);
    bool told = false;
    for (const ContactEvent& e : world.contactEvents()) {
        told |= e.type == ContactEventType::End && e.bodyRemoved && (e.bodyA == floor || e.bodyB == floor);
    }
    AGI_EXPECT(told && world.contactPairs(pairs) == 0u);

    // Stops asking while touching: the pair is dropped, with its End.
    PhysicsWorld other{};
    const BodyHandle ground = addFloor(other);
    const BodyHandle box    = addBox(other, {0.2f, 0.2f, 0.2f}, {0.0f, 0.21f, 0.0f});
    other.getBodyMut(box)->reportContacts = true;
    other.getBodyMut(box)->canSleep       = false;
    for (int i = 0; i < 30; ++i) other.stepFixed(kDt);
    AGI_EXPECT(other.areTouching(box, ground));
    other.getBodyMut(box)->reportContacts = false;
    other.stepFixed(kDt);
    AGI_EXPECT(!other.areTouching(box, ground) && other.contactEvents().size() == 1u);
    for (int i = 0; i < 30; ++i) {
        other.stepFixed(kDt);
        AGI_EXPECT(other.contactEvents().empty());
    }
}

void testContactSteadyState() {
    PhysicsWorld world{};
    addFloor(world);
    std::vector<BodyHandle> balls;
    for (int i = 0; i < 6; ++i) {
        balls.push_back(world.createBody(BodyType::Dynamic, Collider::makeSphere(0.2f), PhysicsMaterial::rubber(),
                                         {static_cast<f32>(i) * 1.0f, 0.2f, 0.0f}));
        world.getBodyMut(balls.back())->reportContacts = true;
    }
    // One whole cycle first: they rest on the floor together, are thrown
    // together and land together, so every list (the solver's own included)
    // reaches the size of the busiest step before anything is counted.
    for (int i = 0; i < 600; ++i) {
        world.stepFixed(kDt);
        if (i == 239) {
            for (const BodyHandle h : balls) world.getBodyMut(h)->applyImpulse({0.0f, world.getBody(h)->mass * 4.0f, 0.0f});
        }
    }
    const CpuMemorySnapshot before = MemoryTracker::captureSnapshot();
    u32 events = 0;
    for (int i = 0; i < 2400; ++i) {
        world.stepFixed(kDt);
        events += static_cast<u32>(world.contactEvents().size());
        if ((i % 300) == 299) {
            for (const BodyHandle h : balls) world.getBodyMut(h)->applyImpulse({0.0f, world.getBody(h)->mass * 4.0f, 0.0f});
        }
    }
    const CpuMemoryDelta delta = MemoryTracker::diff(before, MemoryTracker::captureSnapshot());
    report(std::format("\n== Six reported balls thrown up every 2.5 s for 20 s: {} contact events, {} allocations{} ==", events,
                       delta.allocations, MemoryTracker::isEnabled() ? "" : " (counter compiled out)"));
    AGI_EXPECT(events >= 40u);
    if (MemoryTracker::isEnabled()) {
        AGI_EXPECT(delta.allocations == 0u);
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testEnterStayExit();
    testSleepingBodies();
    testTeleportsAndRemoval();
    testFiltersAndDisabling();
    testFastBodyAndSubsteps();
    testCharacterAndSeveralSensors();
    testNoEffectOnSimulation();
    testSensorSteadyState();
    testContactBeginAndEnd();
    testContactSteadyState();

    if (g_failures != 0) {
        std::cerr << g_failures << " sensor / contact event check(s) failed\n";
        return 1;
    }
    std::cout << "Sensor and contact event tests passed\n";
    return 0;
}
