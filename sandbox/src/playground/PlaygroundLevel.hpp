#pragma once

#include "agi/Engine.hpp"
#include <vector>

namespace agi::playground {

// One box or sphere of the playground: its collision body and how to draw it.
struct LevelPiece {
    BodyHandle   body{};      // null: decoration without collision
    EntityHandle entity{};    // filled by the application that draws it
    Collider     collider{};
    math::Vec3   position{};  // pose at creation
    math::Quat   rotation{math::Quat::identity()};
    math::Vec4   color{1.0f, 1.0f, 1.0f, 1.0f};
    bool         castsShadow{true};
    bool         spawned{false}; // created at run time: removed by reset and by the spawn cap
};

// The AGI Playground (v0.5): a permanent test ground for the character, the
// cameras and, later, magic and combat. Simulation only: it fills a
// PhysicsWorld and describes each piece; an application adds the drawing.
//
// Zones (spawn at the origin, facing +Z):
//   ahead           hurdles of increasing height
//   east            ramps of 15, 25, 35, 45 and 55 degrees
//   west            stairs with risers of 15, 25 and 42 cm
//   north           corridors of 1.2, 0.9 and 0.74 m, a crouch tunnel, low beams
//   north-east      moving platforms: shuttle, elevator, turntable, crusher
//   north-west      physics yard: pyramid, wall, tower, balls, light and heavy crates
//   south-east      jump course: gaps of 1.5 to 5 m and a ladder of heights
//   south-west      corners: inside, acute, pillars, a curved wall
//   around spawn    rubble and boulders
class PlaygroundLevel {
public:
    static constexpr usize kMaxSpawned = 320;

    // Empties the world and builds the level. Outstanding handles die.
    void build(PhysicsWorld& world);
    // Sets the velocity of every kinematic platform for the coming fixed
    // step, aiming at its exact position at time + dt (no drift).
    void update(PhysicsWorld& world, f32 time, f32 dt);

    // Test bodies. Beyond kMaxSpawned the oldest spawned piece is removed.
    BodyHandle spawnBox(PhysicsWorld& world, const math::Vec3& position, f32 halfSize, const math::Vec3& velocity = {});
    BodyHandle spawnBall(PhysicsWorld& world, const math::Vec3& position, f32 radius, const math::Vec3& velocity = {});
    void spawnStack(PhysicsWorld& world, const math::Vec3& base, u32 count, f32 halfSize);

    [[nodiscard]] std::vector<LevelPiece>& pieces() noexcept { return m_pieces; }
    [[nodiscard]] const std::vector<LevelPiece>& pieces() const noexcept { return m_pieces; }
    // Entities of pieces the level removed; the application destroys them.
    [[nodiscard]] std::vector<EntityHandle>& releasedEntities() noexcept { return m_released; }
    [[nodiscard]] math::Vec3 spawnPoint() const noexcept { return {0.0f, 0.0f, 0.0f}; }
    [[nodiscard]] usize spawnedCount() const noexcept { return m_spawnedCount; }
    // Below this height the character has left the level.
    [[nodiscard]] f32 killHeight() const noexcept { return -25.0f; }

private:
    enum class Motion : u8 { Shuttle, Travel, Spin };
    struct Platform {
        BodyHandle body{};
        Motion     motion{Motion::Shuttle};
        math::Vec3 origin{};
        math::Vec3 travel{};  // Shuttle: amplitude vector; Travel: full stroke
        f32        period{8.0f};
        f32        spin{0.0f}; // rad/s about +Y
    };

    BodyHandle addBox(PhysicsWorld& world, BodyType type, const math::Vec3& half, const math::Vec3& position, const math::Vec4& color,
                      const math::Quat& rotation = math::Quat::identity(), bool spawned = false);
    BodyHandle addSphere(PhysicsWorld& world, BodyType type, f32 radius, const math::Vec3& position, const math::Vec4& color,
                         bool spawned = false, bool rubber = false);
    void addDecor(const math::Vec3& half, const math::Vec3& position, const math::Vec4& color);
    void addRamp(PhysicsWorld& world, f32 x, f32 zStart, f32 angleDeg, f32 run, f32 halfWidth, const math::Vec4& color);
    void addStairs(PhysicsWorld& world, f32 x, f32 zStart, f32 rise, f32 run, u32 count, f32 halfWidth, f32 direction,
                   const math::Vec4& color, f32 landing);
    void enforceSpawnCap(PhysicsWorld& world);
    [[nodiscard]] f32 nextUnit() noexcept;

    std::vector<LevelPiece>   m_pieces;
    std::vector<Platform>     m_platforms;
    std::vector<EntityHandle> m_released;
    usize                     m_spawnedCount{0};
    u64                       m_rng{0x9E3779B97F4A7C15ULL};
};

} // namespace agi::playground
