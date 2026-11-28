#pragma once

#include "../common/ShapeBatch.hpp"
#include "ArcanaGame.hpp"

#include <memory>
#include <vector>

namespace agi::sandbox {

// Temporary, functional feedback for Arcana and sword combat (v0.6): what is
// selected, held, cast, hit, nullified, reflected and absorbed, drawn as
// lines and boxes over the scene. It only reads the game state (and consumes
// its feedback list); nothing in the gameplay depends on it, and the same
// state drives the headless tests without it.
//
//   sword        blade, guard and grip in the hand, by kind (steel grey, nullifier
//                violet, reflector mirror blue, absorber dark red that lights up
//                with its charge, with five charge pips)
//   telekinesis  the held body boxed in cyan (amber at the force limit), a tether
//                and the hold point; the body that would be picked, in white
//   fields       the sphere, its core (what an artifact must touch) and arrows
//                for what gravity does inside; fades as it runs out
//   slashes      a crescent and its trail: cyan the player's, magenta an
//                emitter's, orange a sealed one, white once reflected
//   fixtures     emitter lanes on the ground, hit markers over the targets
//   bursts       hit, block, nullify, reflect, absorb, refuse
class ArcanaVisuals {
public:
    void initialize(std::shared_ptr<Mesh> unitCube) noexcept { m_shapes.initialize(std::move(unitCube)); }
    // After Scene::clearEntities().
    void reset() noexcept;

    struct View {
        math::Vec3 eye{};                     // camera position
        math::Vec3 swordOrigin{};             // the sword arm's shoulder, as drawn in this frame
        math::Vec3 forward{0.0f, 0.0f, 1.0f}; // where the player looks
        math::Vec3 up{0.0f, 1.0f, 0.0f};
        math::Vec3 feet{};                    // the character as drawn in this frame
        bool       firstPerson{true};
    };

    // Once per frame, after the ticks of the frame. Takes the game's feedback.
    void update(Scene& scene, ArcanaGame& game, const PhysicsWorld& world, const View& view, f32 frameDt);

    [[nodiscard]] u32 shapesDrawn() const noexcept { return m_shapes.used(); }

private:
    struct Burst {
        Feedback feedback{};
        f32      age{0.0f};
    };

    void drawSword(Scene& scene, const ArcanaGame& game, const View& view);
    void drawTelekinesis(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view);
    void drawFields(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world);
    void drawSlashes(Scene& scene, const ArcanaGame& game);
    void drawFixtures(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world);
    void drawPlayerEffects(Scene& scene, const ArcanaGame& game, const View& view);
    void drawBursts(Scene& scene, f32 frameDt);

    ShapeBatch         m_shapes;
    std::vector<Burst> m_bursts;
    f32                m_time{0.0f};
};

} // namespace agi::sandbox
