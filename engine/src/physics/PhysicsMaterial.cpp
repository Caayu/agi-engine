#include "agi/physics/PhysicsMaterial.hpp"
#include "agi/math/Math.hpp"
#include <algorithm>

namespace agi {

namespace {

[[nodiscard]] f32 combineValues(f32 a, f32 b, CombineMode mode) noexcept {
    switch (mode) {
        case CombineMode::Average:  return 0.5f * (a + b);
        case CombineMode::Minimum:  return std::min(a, b);
        case CombineMode::Multiply: return a * b;
        case CombineMode::Maximum:  return std::max(a, b);
    }
    return 0.5f * (a + b);
}

} // namespace

PhysicsMaterial PhysicsMaterial::rubber() {
    PhysicsMaterial mat{};
    mat.name               = "Borracha";
    mat.density            = 1100.0f;
    mat.staticFriction     = 1.05f;
    mat.dynamicFriction    = 0.85f;
    mat.restitution        = 0.85f;
    mat.linearDamping      = 0.03f;
    mat.angularDamping     = 0.08f;
    mat.frictionCombine    = CombineMode::Average;
    mat.restitutionCombine = CombineMode::Maximum;
    mat.substance          = Substance::Rubber;
    return mat;
}

PhysicsMaterial PhysicsMaterial::metal() {
    PhysicsMaterial mat{};
    mat.name               = "Metal";
    mat.density            = 7850.0f;
    mat.staticFriction     = 0.26f;
    mat.dynamicFriction    = 0.18f;
    mat.restitution        = 0.24f;
    mat.linearDamping      = 0.02f;
    mat.angularDamping     = 0.05f;
    mat.frictionCombine    = CombineMode::Average;
    mat.restitutionCombine = CombineMode::Average;
    mat.substance          = Substance::Metal;
    return mat;
}

PhysicsMaterial PhysicsMaterial::wood() {
    PhysicsMaterial mat{};
    mat.name               = "Madeira";
    mat.density            = 650.0f;
    mat.staticFriction     = 0.52f;
    mat.dynamicFriction    = 0.38f;
    mat.restitution        = 0.52f;
    mat.linearDamping      = 0.04f;
    mat.angularDamping     = 0.08f;
    mat.frictionCombine    = CombineMode::Average;
    mat.restitutionCombine = CombineMode::Average;
    mat.substance          = Substance::Wood;
    return mat;
}

PhysicsMaterial PhysicsMaterial::ice() {
    PhysicsMaterial mat{};
    mat.name               = "Gelo";
    mat.density            = 917.0f;
    mat.staticFriction     = 0.03f;
    mat.dynamicFriction    = 0.015f;
    mat.restitution        = 0.08f;
    mat.linearDamping      = 0.005f;
    mat.angularDamping     = 0.02f;
    mat.frictionCombine    = CombineMode::Minimum;
    mat.restitutionCombine = CombineMode::Minimum;
    mat.substance          = Substance::Ice;
    return mat;
}

PhysicsMaterial PhysicsMaterial::stone() {
    PhysicsMaterial mat{};
    mat.name               = "Concreto";
    mat.density            = 2400.0f;
    mat.staticFriction     = 0.68f;
    mat.dynamicFriction    = 0.52f;
    mat.restitution        = 0.20f;
    mat.linearDamping      = 0.04f;
    mat.angularDamping     = 0.09f;
    mat.frictionCombine    = CombineMode::Average;
    mat.restitutionCombine = CombineMode::Average;
    mat.substance          = Substance::Stone;
    return mat;
}

PhysicsMaterial PhysicsMaterial::flesh() {
    PhysicsMaterial mat{};
    mat.name               = "Carne";
    mat.density            = 1000.0f;
    mat.staticFriction     = 0.60f;
    mat.dynamicFriction    = 0.45f;
    mat.restitution        = 0.10f;
    mat.linearDamping      = 0.05f;
    mat.angularDamping     = 0.10f;
    mat.frictionCombine    = CombineMode::Average;
    mat.restitutionCombine = CombineMode::Average;
    mat.substance          = Substance::Flesh;
    return mat;
}

PhysicsMaterial PhysicsMaterial::fromPreset(PhysicsMaterialPreset preset) {
    switch (preset) {
        case PhysicsMaterialPreset::Rubber: return rubber();
        case PhysicsMaterialPreset::Metal:  return metal();
        case PhysicsMaterialPreset::Wood:   return wood();
        case PhysicsMaterialPreset::Ice:    return ice();
        case PhysicsMaterialPreset::Stone:  return stone();
    }
    return wood();
}

CombinedMaterialProps combineMaterials(const PhysicsMaterial& a, const PhysicsMaterial& b) noexcept {
    const CombineMode fricMode = (static_cast<u8>(a.frictionCombine) >= static_cast<u8>(b.frictionCombine))
        ? a.frictionCombine
        : b.frictionCombine;

    const CombineMode restMode = (static_cast<u8>(a.restitutionCombine) >= static_cast<u8>(b.restitutionCombine))
        ? a.restitutionCombine
        : b.restitutionCombine;

    CombinedMaterialProps out{};
    out.staticFriction  = std::max(0.0f, combineValues(a.staticFriction, b.staticFriction, fricMode));
    out.dynamicFriction = std::max(0.0f, combineValues(a.dynamicFriction, b.dynamicFriction, fricMode));
    out.dynamicFriction = std::min(out.dynamicFriction, out.staticFriction);
    out.restitution     = math::clamp(combineValues(a.restitution, b.restitution, restMode), 0.0f, 1.0f);
    return out;
}

} // namespace agi
