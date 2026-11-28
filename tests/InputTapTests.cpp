// Input that begins and ends between two frames.
//
// The window delivers key and button messages while Window::pollEvents()
// runs, once per frame. A tap whose "down" and "up" both arrive in the same
// pollEvents() used to leave no trace: the edges were computed from the level
// at the end of this frame against the level at the end of the previous one,
// and both were "up". At 30 FPS a frame lasts 33 ms, the length of a quick
// tap, so jumps and one-shot commands were lost exactly when the frame rate
// dropped. The same happened to a key released and pressed again inside one
// frame.
//
// These tests feed InputSystem the way the window does (in order, between
// beginFrame() and the update), and drive InputMap and a CharacterController
// through the frame loop of the playable executables (fixed 120 Hz tick,
// accumulator, at most 8 ticks per frame, jump taken with consumePress in
// the tick): what is counted is commands the game acted on, not flags.
//
// `--report` prints one line per frame rate with the taps sent and lost.
#include "agi/Engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <random>
#include <vector>

namespace {

using namespace agi;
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

// The frame loop of sandbox/src/playground/PlaygroundApp.cpp and
// sandbox/src/village/VillageApp.cpp (simulate()).
constexpr f32 kTick          = 1.0f / 120.0f;
constexpr u32 kMaxTicksFrame = 8;
constexpr f32 kMaxFrameDt    = 0.1f;
constexpr f32 kPressWindow   = 0.15f; // consumePress(Jump, 0.15f)

enum Action : u16 { Jump, Interact, ActionCount };

constexpr u16 kSpace = static_cast<u16>(Key::Space);
constexpr u16 kKeyE  = static_cast<u16>(Key::E);

// One message from the window, at a wall-clock time.
struct Event {
    enum class Kind : u8 { Key, Mouse, FocusLost, FocusGained };
    f64         time{0.0};
    Kind        kind{Kind::Key};
    u16         key{0};
    MouseButton button{MouseButton::Left};
    bool        down{false};
};

Event keyEvent(f64 time, u16 key, bool down) { return {time, Event::Kind::Key, key, MouseButton::Left, down}; }
Event mouseEvent(f64 time, MouseButton button, bool down) { return {time, Event::Kind::Mouse, 0, button, down}; }
Event focusEvent(f64 time, bool gained) {
    return {time, gained ? Event::Kind::FocusGained : Event::Kind::FocusLost, 0, MouseButton::Left, false};
}

// Devices, action map and a character on a floor, advanced frame by frame.
// Events are delivered in the frame whose pollEvents() follows them.
struct Rig {
    InputSystem         input;
    GamepadState        pad{};
    InputMap            map{ActionCount, 0};
    PhysicsWorld        world;
    CharacterController character{world};
    std::vector<Event>  events;
    usize               nextEvent{0};
    f64                 clock{0.0};
    f32                 accumulator{0.0f};

    u32 frames{0};
    u32 framesWithoutTicks{0};
    u32 framesWithSeveralTicks{0};
    u32 jumpPresses{0};     // frames in which the Jump action reported a press
    u32 jumpCommands{0};    // ticks that received jumpPressed
    u32 jumps{0};           // jumps the character performed
    u32 interactPresses{0}; // per-frame one-shot command (wasPressed)
    u32 interactReleases{0};
    u32 ticksRun{0};
    i64 landedTick{-1};     // first tick, counted from the first frame, in which the character landed

    Rig() {
        (void)map.bindAction(Jump, ButtonBinding::key(Key::Space));
        (void)map.bindAction(Interact, ButtonBinding::key(Key::E));
        (void)map.bindAction(Interact, ButtonBinding::mouse(MouseButton::Left));
        world.createBody(BodyType::Static, Collider::makeBox({20.0f, 0.5f, 20.0f}), PhysicsMaterial::stone(),
                         {0.0f, -0.5f, 0.0f});
        character.teleport({0.0f, 0.0f, 0.0f});
        for (int i = 0; i < 60; ++i) {
            character.update(CharacterInput{}, kTick);
            world.stepFixed(kTick);
        }
    }

    void send(std::initializer_list<Event> list) {
        events.insert(events.end(), list.begin(), list.end());
        std::stable_sort(events.begin() + static_cast<std::ptrdiff_t>(nextEvent), events.end(),
                         [](const Event& a, const Event& b) { return a.time < b.time; });
    }
    void tap(f64 time, f64 duration, u16 key = kSpace) { send({keyEvent(time, key, true), keyEvent(time + duration, key, false)}); }

    void deliver(const Event& e) {
        switch (e.kind) {
            case Event::Kind::Key: input.onKeyStateChanged(e.key, e.down); break;
            case Event::Kind::Mouse: input.onMouseButtonChanged(e.button, e.down); break;
            case Event::Kind::FocusLost: // WM_KILLFOCUS in WindowWin32.cpp
                input.resetAll();
                input.onFocusChanged(false);
                break;
            case Event::Kind::FocusGained: input.onFocusChanged(true); break;
        }
    }

    // One frame of Application::run(): beginFrame, pollEvents, update.
    void frame(f64 frameEnd, f32 frameDt) {
        input.beginFrame();
        while (nextEvent < events.size() && events[nextEvent].time <= frameEnd) {
            deliver(events[nextEvent++]);
        }
        map.update(input, pad, frameDt, input.hasFocus());
        jumpPresses      += map.wasPressed(Jump) ? 1u : 0u;
        interactPresses  += map.wasPressed(Interact) ? 1u : 0u;
        interactReleases += map.wasReleased(Interact) ? 1u : 0u;

        accumulator += std::min(frameDt, kMaxFrameDt);
        u32 ticks = 0;
        while (accumulator >= kTick && ticks < kMaxTicksFrame) {
            CharacterInput in{};
            in.jumpHeld    = map.isDown(Jump);
            in.jumpPressed = map.consumePress(Jump, kPressWindow);
            jumpCommands  += in.jumpPressed ? 1u : 0u;
            character.update(in, kTick);
            world.stepFixed(kTick);
            jumps += character.events().jumped ? 1u : 0u;
            if (character.events().landed && landedTick < 0) {
                landedTick = static_cast<i64>(ticksRun);
            }
            ++ticksRun;
            accumulator -= kTick;
            ++ticks;
        }
        if (accumulator > kTick) {
            accumulator = 0.0f;
        }
        framesWithoutTicks     += (ticks == 0u) ? 1u : 0u;
        framesWithSeveralTicks += (ticks >= 2u) ? 1u : 0u;
        ++frames;
        clock = frameEnd;
    }

    void run(f64 seconds, f64 fps) {
        const f64 start = clock;
        const int count = static_cast<int>(std::ceil(seconds * fps));
        for (int k = 1; k <= count; ++k) {
            frame(start + static_cast<f64>(k) / fps, static_cast<f32>(1.0 / fps));
        }
    }
};

// ---------------------------------------------------------------------------
// The device layer: edges are what happened since beginFrame(), not a
// comparison of two samples.
// ---------------------------------------------------------------------------
void testTapInsideOneFrameAtTheDevice() {
    InputSystem input;
    input.beginFrame();
    input.onKeyStateChanged(kSpace, true);
    input.onKeyStateChanged(kSpace, false);
    AGI_EXPECT(input.wasKeyPressed(Key::Space));
    AGI_EXPECT(input.wasKeyReleased(Key::Space));
    AGI_EXPECT(!input.isKeyDown(Key::Space));
    input.beginFrame(); // the next frame: it happened once
    AGI_EXPECT(!input.wasKeyPressed(Key::Space) && !input.wasKeyReleased(Key::Space) && !input.isKeyDown(Key::Space));

    input.onMouseButtonChanged(MouseButton::Left, true);
    input.onMouseButtonChanged(MouseButton::Left, false);
    AGI_EXPECT(input.wasMouseButtonPressed(MouseButton::Left) && input.wasMouseButtonReleased(MouseButton::Left));
    AGI_EXPECT(!input.isMouseButtonDown(MouseButton::Left));
    input.beginFrame();
    AGI_EXPECT(!input.wasMouseButtonPressed(MouseButton::Left) && !input.wasMouseButtonReleased(MouseButton::Left));

    // Held from an earlier frame, released and pressed again inside one.
    input.onKeyStateChanged(kSpace, true);
    input.beginFrame();
    AGI_EXPECT(input.isKeyDown(Key::Space) && !input.wasKeyPressed(Key::Space));
    input.onKeyStateChanged(kSpace, false);
    input.onKeyStateChanged(kSpace, true);
    AGI_EXPECT(input.isKeyDown(Key::Space) && input.wasKeyPressed(Key::Space) && input.wasKeyReleased(Key::Space));

    // Keyboard auto-repeat sends "down" again while the key is held: no press.
    input.beginFrame();
    for (int i = 0; i < 5; ++i) input.onKeyStateChanged(kSpace, true);
    AGI_EXPECT(input.isKeyDown(Key::Space) && !input.wasKeyPressed(Key::Space) && !input.wasKeyReleased(Key::Space));
    // A stray "up" for a key that is not down is not a release.
    input.onKeyStateChanged(kKeyE, false);
    AGI_EXPECT(!input.wasKeyReleased(Key::E));
}

// ---------------------------------------------------------------------------
// The action layer.
// ---------------------------------------------------------------------------
void testTapInsideOneFrameAsAnAction() {
    Rig rig;
    rig.tap(0.010, 0.012); // down and up inside the first 1/30 s frame
    rig.frame(1.0 / 30.0, 1.0f / 30.0f);
    AGI_EXPECT(rig.map.wasPressed(Jump));
    AGI_EXPECT(rig.map.wasReleased(Jump));
    AGI_EXPECT(!rig.map.isDown(Jump));
    AGI_EXPECT(rig.jumpCommands == 1u); // taken by the first of the four ticks of that frame, once
    rig.frame(2.0 / 30.0, 1.0f / 30.0f);
    AGI_EXPECT(!rig.map.wasPressed(Jump) && !rig.map.wasReleased(Jump) && !rig.map.isDown(Jump));
    AGI_EXPECT(!rig.map.consumePress(Jump, 10.0f)); // nothing left behind
    rig.run(1.0, 30.0);
    AGI_EXPECT(rig.jumpPresses == 1u && rig.jumpCommands == 1u && rig.jumps == 1u);

    // A mouse click inside one frame is one command of a per-frame consumer.
    rig.send({mouseEvent(rig.clock + 0.004, MouseButton::Left, true), mouseEvent(rig.clock + 0.011, MouseButton::Left, false)});
    rig.run(0.5, 30.0);
    AGI_EXPECT(rig.interactPresses == 1u && rig.interactReleases == 1u);
}

void testReleaseAndPressAgainInsideOneFrame() {
    Rig rig;
    rig.send({keyEvent(0.005, kKeyE, true)});
    rig.run(0.2, 20.0);
    AGI_EXPECT(rig.interactPresses == 1u && rig.map.isDown(Interact));
    // Up and down again between two frames: the action ends and starts again.
    rig.send({keyEvent(rig.clock + 0.010, kKeyE, false), keyEvent(rig.clock + 0.030, kKeyE, true)});
    rig.frame(rig.clock + 0.05, 0.05f);
    AGI_EXPECT(rig.map.wasReleased(Interact) && rig.map.wasPressed(Interact) && rig.map.isDown(Interact));
    rig.run(0.2, 20.0);
    AGI_EXPECT(rig.interactPresses == 2u && rig.interactReleases == 1u);
}

// An action held through one binding is not pressed again by a tap of
// another: the action never stopped. The answer must not depend on whether
// the tap fell inside one frame or across two.
void testAHeldBindingHidesATapOfAnother() {
    for (f64 fps : {20.0, 240.0}) {
        Rig rig;
        rig.send({keyEvent(0.005, kKeyE, true)});
        rig.run(0.3, fps);
        rig.send({mouseEvent(rig.clock + 0.004, MouseButton::Left, true), mouseEvent(rig.clock + 0.016, MouseButton::Left, false)});
        rig.run(0.3, fps);
        AGI_EXPECT(rig.interactPresses == 1u && rig.interactReleases == 0u && rig.map.isDown(Interact));
        rig.send({keyEvent(rig.clock + 0.004, kKeyE, false)});
        rig.run(0.2, fps);
        AGI_EXPECT(rig.interactPresses == 1u && rig.interactReleases == 1u && !rig.map.isDown(Interact));
    }
}

// One source lets go and another goes down inside one frame. The order
// decides, as it does when the two fall in different frames: let go first,
// the action ended and started again; second one down first, it never stopped.
void testOneSourceTakesOverFromAnother() {
    for (f64 fps : {20.0, 240.0}) { // 6 ms apart: one frame at 20 FPS, two at 240
        Rig gap;
        gap.send({keyEvent(0.005, kKeyE, true)});
        gap.run(0.3, fps);
        gap.send({keyEvent(gap.clock + 0.004, kKeyE, false), mouseEvent(gap.clock + 0.010, MouseButton::Left, true)});
        gap.run(0.3, fps);
        AGI_EXPECT(gap.interactPresses == 2u && gap.interactReleases == 1u && gap.map.isDown(Interact));

        Rig overlap;
        overlap.send({keyEvent(0.005, kKeyE, true)});
        overlap.run(0.3, fps);
        overlap.send({mouseEvent(overlap.clock + 0.004, MouseButton::Left, true), keyEvent(overlap.clock + 0.010, kKeyE, false)});
        overlap.run(0.3, fps);
        AGI_EXPECT(overlap.interactPresses == 1u && overlap.interactReleases == 0u && overlap.map.isDown(Interact));
    }
}

// Random keys and buttons against the definition, frame by frame: an action
// is on while any of its sources is down; it was pressed in a frame if it
// turned on during it, released if it turned off.
void testRandomEventsAgainstTheDefinition() {
    std::mt19937 rng{0xA61E0200u};
    std::vector<Event> stream;
    f64 time = 0.0;
    bool level[3] = {false, false, false}; // Space, E, left button
    for (int i = 0; i < 1500; ++i) {
        time += 0.001 * static_cast<f64>(1u + rng() % 60u); // 1 to 60 ms apart
        const u32 source = rng() % 3u;
        level[source]    = !level[source];
        stream.push_back(source == 0u   ? keyEvent(time, kSpace, level[0])
                         : source == 1u ? keyEvent(time, kKeyE, level[1])
                                        : mouseEvent(time, MouseButton::Left, level[2]));
    }

    for (f64 fps : {10.0, 15.0, 24.0, 30.0, 60.0, 120.0, 240.0, 1000.0}) {
        InputSystem  input;
        GamepadState pad{};
        InputMap     map{ActionCount, 0};
        (void)map.bindAction(Jump, ButtonBinding::key(Key::Space));
        (void)map.bindAction(Interact, ButtonBinding::key(Key::E));
        (void)map.bindAction(Interact, ButtonBinding::mouse(MouseButton::Left));

        bool  down[3] = {false, false, false};
        usize next    = 0;
        u32   mismatches = 0;
        u32   framesWithSeveralEvents = 0;
        const int frames = static_cast<int>(std::ceil((time + 0.5) * fps));
        for (int k = 1; k <= frames; ++k) {
            const f64 frameEnd = static_cast<f64>(k) / fps;
            bool on[ActionCount]       = {down[0], down[1] || down[2]};
            bool started[ActionCount]  = {false, false};
            bool ended[ActionCount]    = {false, false};
            u32  eventsInFrame         = 0;
            input.beginFrame();
            while (next < stream.size() && stream[next].time <= frameEnd) {
                const Event& e = stream[next++];
                if (e.kind == Event::Kind::Key) {
                    input.onKeyStateChanged(e.key, e.down);
                    down[e.key == kSpace ? 0 : 1] = e.down;
                } else {
                    input.onMouseButtonChanged(e.button, e.down);
                    down[2] = e.down;
                }
                const bool now[ActionCount] = {down[0], down[1] || down[2]};
                for (u16 a = 0; a < ActionCount; ++a) {
                    if (now[a] != on[a]) {
                        (now[a] ? started : ended)[a] = true;
                        on[a] = now[a];
                    }
                }
                ++eventsInFrame;
            }
            map.update(input, pad, static_cast<f32>(1.0 / fps), true);
            for (u16 a = 0; a < ActionCount; ++a) {
                mismatches += (map.isDown(a) != on[a]) ? 1u : 0u;
                mismatches += (map.wasPressed(a) != started[a]) ? 1u : 0u;
                mismatches += (map.wasReleased(a) != ended[a]) ? 1u : 0u;
            }
            framesWithSeveralEvents += (eventsInFrame >= 2u) ? 1u : 0u;
        }
        AGI_EXPECT(mismatches == 0u);
        AGI_EXPECT(next == stream.size());
        AGI_EXPECT(fps > 200.0 || framesWithSeveralEvents > 50u); // the low rates do pack several events into a frame
        if (g_report) {
            std::cout << "random events at " << fps << " FPS: " << framesWithSeveralEvents << " frames with 2+ events, "
                      << mismatches << " mismatches\n";
        }
    }
}

// More changes in one frame than the device keeps: the levels stay right,
// and the action layer ends the frame in the right state.
void testMoreEventsThanAreKept() {
    InputSystem  input;
    GamepadState pad{};
    InputMap     map{ActionCount, 0};
    (void)map.bindAction(Interact, ButtonBinding::key(Key::E));
    input.beginFrame();
    const int changes = static_cast<int>(InputSystem::kMaxFrameEvents) + 37; // odd: ends down
    for (int i = 0; i < changes; ++i) input.onKeyStateChanged(kKeyE, (i % 2) == 0);
    AGI_EXPECT(input.frameEvents().size() == InputSystem::kMaxFrameEvents);
    AGI_EXPECT(input.isKeyDown(Key::E) && input.wasKeyPressed(Key::E) && input.wasKeyReleased(Key::E));
    map.update(input, pad, 1.0f / 60.0f, true);
    AGI_EXPECT(map.isDown(Interact) && map.wasPressed(Interact));
    input.beginFrame();
    map.update(input, pad, 1.0f / 60.0f, true);
    AGI_EXPECT(input.frameEvents().empty() && map.isDown(Interact) && !map.wasPressed(Interact) && !map.wasReleased(Interact));
    for (int i = 0; i < changes; ++i) input.onKeyStateChanged(kKeyE, (i % 2) != 0); // ends up
    map.update(input, pad, 1.0f / 60.0f, true);
    AGI_EXPECT(!input.isKeyDown(Key::E) && !map.isDown(Interact) && map.wasReleased(Interact));
}

// ---------------------------------------------------------------------------
// One press is one command: holding, auto-repeat and several ticks in a
// frame never repeat it; frames without a tick never drop it.
// ---------------------------------------------------------------------------
void testHoldingIsOnePress() {
    for (f64 fps : {20.0, 60.0, 240.0}) {
        Rig rig;
        rig.send({keyEvent(0.010, kSpace, true), keyEvent(0.010, kKeyE, true)});
        for (int i = 0; i < 60; ++i) { // auto-repeat: 30 per second after half a second
            const f64 t = 0.5 + static_cast<f64>(i) / 30.0;
            rig.send({keyEvent(t, kSpace, true), keyEvent(t, kKeyE, true)});
        }
        rig.send({keyEvent(2.6, kSpace, false), keyEvent(2.6, kKeyE, false)});
        rig.run(3.0, fps);
        // Held for 2.6 s: the character lands several times and must not
        // jump again by itself.
        AGI_EXPECT(rig.jumpPresses == 1u && rig.jumpCommands == 1u && rig.jumps == 1u);
        AGI_EXPECT(rig.interactPresses == 1u && rig.interactReleases == 1u);
    }
}

void testFramesWithoutTicksAndWithSeveral() {
    // 240 FPS: every other frame has no tick. A press seen by such a frame
    // waits for the next tick and is used once.
    {
        Rig rig;
        rig.tap(0.0050, 0.0030); // inside the second frame
        rig.run(1.0, 240.0);
        AGI_EXPECT(rig.framesWithoutTicks > 100u);
        AGI_EXPECT(rig.jumpPresses == 1u && rig.jumpCommands == 1u && rig.jumps == 1u);
    }
    for (int startFrame = 2; startFrame <= 5; ++startFrame) { // four consecutive frames: with and without a tick
        Rig rig;
        rig.tap((static_cast<f64>(startFrame) + 0.2) / 240.0, 0.5 / 240.0);
        rig.run(1.0, 240.0);
        AGI_EXPECT(rig.jumpPresses == 1u && rig.jumpCommands == 1u && rig.jumps == 1u);
    }
    // 20 FPS: six ticks per frame. Only the first one receives the press.
    {
        Rig rig;
        rig.tap(0.060, 0.020);
        rig.run(1.0, 20.0);
        AGI_EXPECT(rig.framesWithSeveralTicks == rig.frames);
        AGI_EXPECT(rig.jumpPresses == 1u && rig.jumpCommands == 1u && rig.jumps == 1u);
    }
}

// ---------------------------------------------------------------------------
// Every tap is one jump, whatever the frame rate, the length of the tap and
// where in the frame it falls.
// ---------------------------------------------------------------------------
void testEveryTapIsOneJumpAtAnyFrameRate() {
    const f64 durations[] = {0.004, 0.012, 0.030, 0.080};
    constexpr int kPhases = 8;
    u32 totalSent = 0;
    u32 totalLost = 0;
    u32 totalRepeated = 0;
    for (f64 fps : {15.0, 20.0, 30.0, 60.0, 90.0, 120.0, 144.0, 240.0}) {
        u32 sent = 0;
        u32 lost = 0;
        u32 repeated = 0;
        for (f64 duration : durations) {
            for (int phase = 0; phase < kPhases; ++phase) {
                Rig rig;
                const f64 start = (3.0 + (static_cast<f64>(phase) + 0.5) / kPhases) / fps;
                rig.tap(start, duration);
                rig.run(1.2, fps);
                ++sent;
                lost     += (rig.jumps == 0u) ? 1u : 0u;
                repeated += (rig.jumps > 1u || rig.jumpCommands > 1u || rig.jumpPresses > 1u) ? 1u : 0u;
            }
        }
        if (g_report || lost != 0u || repeated != 0u) {
            std::cout << "taps at " << fps << " FPS: " << sent << " sent, " << lost << " lost, " << repeated << " repeated\n";
        }
        totalSent     += sent;
        totalLost     += lost;
        totalRepeated += repeated;
    }
    std::cout << "taps of 4 to 80 ms at 15 to 240 FPS: " << totalSent << " sent, " << totalLost << " lost, " << totalRepeated
              << " repeated\n";
    AGI_EXPECT(totalLost == 0u);
    AGI_EXPECT(totalRepeated == 0u);
}

// ---------------------------------------------------------------------------
// A press shortly before landing (the jump buffer of the controller,
// CharacterConfig::jumpBufferTime). A press is handed to the first tick of
// the frame that sees it, which simulates time the wall clock has already
// passed: measured against the wall clock, the early press that still jumps
// is the configured time less up to one frame. Nothing is lost, and nothing
// arrives later than that tick.
// ---------------------------------------------------------------------------
void testPressBeforeLanding() {
    const f32 bufferTime = CharacterConfig{}.jumpBufferTime;
    for (f64 fps : {20.0, 30.0, 60.0, 120.0, 240.0}) {
        f64 guaranteed = 1.0; // the earliest press that jumped in every case
        f64 best       = 0.0; // the earliest press that jumped in some case
        for (int drop = 0; drop < 8; ++drop) { // eight fall heights: the landing falls at eight places in a frame
            const Vec3 above{0.0f, 1.2f + 0.13f * static_cast<f32>(drop), 0.0f};
            Rig probe;
            probe.character.teleport(above);
            probe.run(1.5, 120.0);
            AGI_EXPECT(probe.landedTick > 0 && probe.jumps == 0u);
            const f64 landing = static_cast<f64>(probe.landedTick + 1) * kTick; // simulated time of the landing

            f64 earliest = 0.0;
            for (int ms = 2; ms <= 170; ms += 2) {
                Rig rig;
                rig.character.teleport(above);
                rig.tap(landing - 0.001 * ms, 0.020);
                rig.run(landing + 0.6, fps);
                AGI_EXPECT(rig.jumps <= 1u);
                if (rig.jumps == 1u) {
                    earliest = 0.001 * ms;
                } else if (earliest > 0.0) {
                    break; // past the window
                }
            }
            guaranteed = std::min(guaranteed, earliest);
            best       = std::max(best, earliest);
        }
        if (g_report) {
            std::cout << "press before landing at " << fps << " FPS: jumps when pressed up to " << guaranteed * 1000.0
                      << " ms early in every case, up to " << best * 1000.0 << " ms in some (configured "
                      << bufferTime * 1000.0f << " ms)\n";
        }
        AGI_EXPECT(guaranteed >= static_cast<f64>(bufferTime) - 1.0 / fps - 2.0 * kTick);
        AGI_EXPECT(best <= static_cast<f64>(bufferTime) + 2.0 * kTick);
    }
}

// ---------------------------------------------------------------------------
// Presses one after another.
// ---------------------------------------------------------------------------
void testConsecutiveTaps() {
    for (f64 fps : {15.0, 30.0, 60.0, 120.0, 240.0}) {
        // Three jumps, each after the character has landed from the last.
        {
            Rig rig;
            for (int i = 0; i < 3; ++i) rig.tap(0.20 + 1.3 * i, 0.025);
            rig.run(4.2, fps);
            AGI_EXPECT(rig.jumpPresses == 3u && rig.jumpCommands == 3u && rig.jumps == 3u);
        }
        // Eight quick taps of a per-frame command, 25 ms down and 125 ms apart:
        // each one arrives, none twice.
        {
            Rig rig;
            for (int i = 0; i < 8; ++i) rig.tap(0.103 + 0.150 * i, 0.025, kKeyE);
            rig.run(1.6, fps);
            AGI_EXPECT(rig.interactPresses == 8u && rig.interactReleases == 8u);
        }
        // A tap in each of six consecutive frames.
        {
            Rig rig;
            for (int i = 0; i < 6; ++i) rig.tap((2.0 + i + 0.25) / fps, 0.4 / fps, kKeyE);
            rig.run(12.0 / fps, fps);
            AGI_EXPECT(rig.interactPresses == 6u && rig.interactReleases == 6u);
        }
    }

    // Limit of the contract: the action layer reports at most one press of an
    // action per frame. Two complete taps inside one frame (possible only
    // below ~10 FPS) are one press, not zero and not two.
    Rig rig;
    rig.tap(0.010, 0.010, kKeyE);
    rig.tap(0.040, 0.010, kKeyE);
    rig.frame(0.1, 0.1f);
    AGI_EXPECT(rig.interactPresses == 1u && rig.map.wasReleased(Interact) && !rig.map.isDown(Interact));
}

// ---------------------------------------------------------------------------
// Focus lost and regained.
// ---------------------------------------------------------------------------
void testFocusLossAndReturn() {
    for (f64 fps : {20.0, 120.0}) {
        Rig rig;
        // Held when the window loses focus: one release, nothing stays down.
        rig.send({keyEvent(0.010, kKeyE, true)});
        rig.run(0.3, fps);
        rig.send({focusEvent(rig.clock + 0.004, false)});
        rig.run(0.3, fps);
        AGI_EXPECT(rig.interactPresses == 1u && rig.interactReleases == 1u);
        AGI_EXPECT(!rig.map.isDown(Interact) && !rig.input.isKeyDown(Key::E) && !rig.input.hasFocus());

        // A key that goes down in the very frame the focus is lost belongs to
        // whatever took the focus (Alt+Tab): no command.
        rig.send({focusEvent(rig.clock + 0.002, true)});
        rig.run(0.2, fps);
        const u32 pressesBefore = rig.interactPresses;
        const u32 jumpsBefore   = rig.jumps;
        const f64 t             = rig.clock;
        rig.send({keyEvent(t + 0.001, kKeyE, true), keyEvent(t + 0.001, kSpace, true), focusEvent(t + 0.002, false)});
        rig.run(0.5, fps);
        AGI_EXPECT(rig.interactPresses == pressesBefore && rig.jumps == jumpsBefore && !rig.map.isDown(Interact));

        // Back in focus: nothing fires by itself, and input works at once,
        // including a tap inside one frame.
        rig.send({focusEvent(rig.clock + 0.002, true)});
        rig.run(0.5, fps);
        AGI_EXPECT(rig.input.hasFocus());
        AGI_EXPECT(rig.interactPresses == pressesBefore && rig.jumps == jumpsBefore);
        AGI_EXPECT(!rig.map.consumePress(Jump, 10.0f)); // no press was kept from before
        rig.tap(rig.clock + 0.3 / fps, 0.4 / fps, kKeyE);
        rig.tap(rig.clock + 0.3 / fps, 0.4 / fps, kSpace);
        rig.run(1.2, fps);
        AGI_EXPECT(rig.interactPresses == pressesBefore + 1u && rig.jumps == jumpsBefore + 1u);
    }
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        g_report |= std::strcmp(argv[i], "--report") == 0;
    }
    testTapInsideOneFrameAtTheDevice();
    testTapInsideOneFrameAsAnAction();
    testReleaseAndPressAgainInsideOneFrame();
    testAHeldBindingHidesATapOfAnother();
    testOneSourceTakesOverFromAnother();
    testRandomEventsAgainstTheDefinition();
    testMoreEventsThanAreKept();
    testHoldingIsOnePress();
    testFramesWithoutTicksAndWithSeveral();
    testEveryTapIsOneJumpAtAnyFrameRate();
    testPressBeforeLanding();
    testConsecutiveTaps();
    testFocusLossAndReturn();

    if (g_failures == 0) {
        std::cout << "All input tap tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " input tap test(s) failed.\n";
    return 1;
}
