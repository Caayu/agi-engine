#pragma once

#include "../common/ShapeBatch.hpp"
#include "ArcanaGame.hpp"

#include <array>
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
//   fixtures     emitter lanes on the ground; over each target a marker in the
//                colour of what it is, a health bar and hit pips
//   vitals       (v0.6.1) health, mana and stamina bars in the lower left of
//                the view, drawn every frame; a bar blinks when an action was
//                refused for want of it, and the view is framed in red while
//                the player is defeated
//   bursts       hit, block, nullify, reflect, absorb, refuse, damage, defeat,
//                broken guard, dispel; (v0.6.2) flame, smoke, frost, splash, arc
//   elements     (v0.6.2) what matter is doing, readable without the panel:
//                flames over what burns, a wire that glows from dull red to
//                white over what is hot and cyan over what is cold, blue
//                drops on what is wet, dark grey over what is burnt out;
//                puddles as blue discs on the ground and ice as pale ones;
//                bolts by element (orange, cyan, a jagged yellow line, blue),
//                zones as a sphere with flames or crystals inside, a gust as
//                streaks along its column; arcs where charge jumped
class ArcanaVisuals {
public:
    void initialize(std::shared_ptr<Mesh> unitCube) noexcept { m_shapes.initialize(std::move(unitCube)); }
    // First Playable: how the sword looks. A model whose guard is at its origin and
    // whose blade runs along +Z at combat::BladeShape's default dimensions
    // (assets/village/art/sword.gltf); it is drawn at the fighter's pose, scaled to
    // the shape in use, so what is drawn is still what collides. Parts named steel_*
    // take the colour of the sword kind. Null: the boxes of v0.6.
    void setSwordModel(std::shared_ptr<const ModelAsset> model) noexcept { m_swordModel = std::move(model); m_swordParts.clear(); }
    // After Scene::clearEntities().
    void reset() noexcept;

    struct View {
        bool screenHud{false};
        // The bench look (--arcana-demo): wire boxes and a tether on what
        // telekinesis aims at and holds, every marker of every bench, every
        // burst as the benches drew it since v0.6. Otherwise the village's:
        // motes of light and sparks, and a bench's markers only near it.
        bool bench{false};
        math::Vec3 eye{};                     // camera position
        math::Vec3 swordOrigin{};             // the sword arm's shoulder, as drawn in this frame (the hand's effects; the sword itself is the fighter's)
        math::Vec3 forward{0.0f, 0.0f, 1.0f}; // where the player looks
        math::Vec3 up{0.0f, 1.0f, 0.0f};
        math::Vec3 feet{};                    // the character as drawn in this frame
        bool       firstPerson{true};
        // v0.6.7A: how far into the last tick this frame is (the sword is drawn
        // on the path that tick swept), and whether to draw what the solid
        // sword is doing: the pose asked for, the solid volumes, the first
        // contact and its normal, the path of the tip.
        f32        alpha{1.0f};
        bool       bladeDebug{false};
        // The rendered camera, for what is drawn on the view itself.
        math::Vec3 cameraForward{0.0f, 0.0f, 1.0f};
        f32        tanHalfFovY{0.65f};
        f32        aspect{16.0f / 9.0f};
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
    void drawBladeDebug(Scene& scene, const ArcanaGame& game, const combat::BladePose& drawn);
    void drawTelekinesis(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view);
    void drawFields(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world);
    void drawSlashes(Scene& scene, const ArcanaGame& game);
    void drawFixtures(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view);
    void drawPlayerEffects(Scene& scene, const ArcanaGame& game, const View& view);
    void drawElements(Scene& scene, const ArcanaGame& game, const PhysicsWorld& world, const View& view);
    void drawElementalManifestations(Scene& scene, const ArcanaGame& game);
    void drawVitals(Scene& scene, const ArcanaGame& game, const View& view);
    void drawBursts(Scene& scene, f32 frameDt, bool bench);
    // The village look: a speck of light, and the motes that circle a body.
    void mote(Scene& scene, const math::Vec3& at, f32 size, const math::Vec4& color, u32 index);
    void motesAround(Scene& scene, const math::Vec3& centre, f32 radius, u32 count, f32 speed, f32 size, const math::Vec4& color, u32 seed);

    ShapeBatch         m_shapes;
    std::shared_ptr<const ModelAsset> m_swordModel;
    std::vector<EntityHandle>         m_swordParts; // one per part of the model, made at the first draw after a reset
    std::vector<Burst> m_bursts;
    f32                m_time{0.0f};
    // The tip of the sword through the attack being looked at (F3): where it
    // was kept and where it was asked to be.
    struct TipSample {
        math::Vec3 kept{};
        math::Vec3 asked{};
    };
    std::array<TipSample, 128> m_tipTrail{};
    u32                        m_tipCount{0};
    u32                        m_tipSerial{0};
};

} // namespace agi::sandbox
