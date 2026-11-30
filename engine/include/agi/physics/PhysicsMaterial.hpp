#pragma once

#include "agi/core/Types.hpp"
#include <string_view>

namespace agi {

// Priority order matches NVIDIA PhysX / Unity:
// Average (0) < Minimum (1) < Multiply (2) < Maximum (3)
enum class CombineMode : u8 {
    Average  = 0,
    Minimum  = 1,
    Multiply = 2,
    Maximum  = 3
};

// What a body is made of (v0.6.2), for the systems that reason about matter:
// agi::elements looks thermal, electrical and combustion properties up by it.
// It says nothing about friction or bounce, which stay the numbers below, and
// nothing about how the body is drawn. Generic is inert mineral matter.
enum class Substance : u8 {
    Generic = 0,
    Wood    = 1,
    Stone   = 2,
    Metal   = 3,
    Rubber  = 4,
    Ice     = 5,
    Flesh   = 6
};
inline constexpr usize kSubstanceCount = 7;

enum class PhysicsMaterialPreset : u8 {
    Rubber = 0,
    Metal  = 1,
    Wood   = 2,
    Ice    = 3,
    Stone  = 4
};

struct PhysicsMaterial {
    // A label for people (panels, logs). It does not own its characters: give
    // it a string literal or something that outlives the material. It was a
    // std::string until the closing of v0.6.6, which made copying a RigidBody
    // allocate in Debug builds (the standard library's iterator-debugging
    // proxy) and would have in any build for a name over 15 characters: the
    // swept collision copies two bodies per touch and compound colliders one
    // per pair of children, inside the step, in functions that are noexcept.
    std::string_view name{"Default"};
    f32              density{1000.0f};        // kg / m^3
    f32         staticFriction{0.60f};   // [0, +inf)
    f32         dynamicFriction{0.45f};  // [0, staticFriction]
    f32         restitution{0.25f};      // [0, 1] elasticity / bounciness
    f32         linearDamping{0.04f};    // Air/rolling drag
    f32         angularDamping{0.08f};   // Rotational drag
    CombineMode frictionCombine{CombineMode::Average};
    CombineMode restitutionCombine{CombineMode::Average};
    Substance   substance{Substance::Generic}; // v0.6.2 (kept in what was padding)

    // Physically calibrated material presets
    [[nodiscard]] static PhysicsMaterial rubber();
    [[nodiscard]] static PhysicsMaterial metal();
    [[nodiscard]] static PhysicsMaterial wood();
    [[nodiscard]] static PhysicsMaterial ice();
    [[nodiscard]] static PhysicsMaterial stone();
    // A living body (v0.6.2): what a creature or a training dummy standing for one is made of.
    [[nodiscard]] static PhysicsMaterial flesh();
    [[nodiscard]] static PhysicsMaterial fromPreset(PhysicsMaterialPreset preset);
};

struct CombinedMaterialProps {
    f32 staticFriction{0.5f};
    f32 dynamicFriction{0.4f};
    f32 restitution{0.2f};
};

[[nodiscard]] CombinedMaterialProps combineMaterials(
    const PhysicsMaterial& a,
    const PhysicsMaterial& b) noexcept;

} // namespace agi
