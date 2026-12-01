#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec3.hpp"

namespace agi {

struct DirectionalLight {
    math::Vec3 direction{-0.45f, -0.80f, 0.40f}; // Ray direction (from sky toward scene)
    math::Vec3 color{1.0f, 0.96f, 0.88f};
    f32        intensity{1.25f};
    bool       castsShadows{true};
    f32        shadowOrthoSize{22.0f};
    f32        shadowDistance{30.0f};
};

struct PointLight {
    math::Vec3 position{2.5f, 2.2f, -1.5f};
    math::Vec3 color{0.35f, 0.72f, 1.0f};
    f32        intensity{2.0f};
    f32        range{14.0f};
    bool       enabled{true};
};

struct EnvironmentSettings {
    math::Vec3 skyColor{0.14f, 0.22f, 0.36f};
    math::Vec3 groundColor{0.08f, 0.07f, 0.06f};
    f32        ambientIntensity{0.35f};
    math::Vec3 fogColor{0.11f, 0.16f, 0.26f};
    f32        fogStart{18.0f};
    f32        fogEnd{55.0f};
    // Fog lying in low ground (0 density = none): exponential in height above
    // fogBaseHeight, integrated along the view ray; sunScatter warms it towards the sun.
    f32        fogDensity{0.0f};
    f32        fogHeightFalloff{0.05f};
    f32        fogBaseHeight{0.0f};
    f32        fogSunScatter{0.0f};
    // Wind for materials with windSway: simulation time drives it, so a
    // capture of the same frame is the same picture.
    f32        time{0.0f};
    f32        windStrength{1.0f};
    f32        windDirX{0.8f};
    f32        windDirZ{0.6f};
    // Volumes under a roof: the sky's ambient light is scaled by `factor` inside, fading
    // back over `soft` metres outside (an interior is not lit by the sky it does not see).
    struct AmbientZone {
        math::Vec3 min{};
        math::Vec3 max{};
        f32        factor{1.0f};
        f32        soft{0.5f};
    };
    static constexpr usize kMaxAmbientZones = 4;
    AmbientZone ambientZones[kMaxAmbientZones]{};
    u32         ambientZoneCount{0};
};

// The renderer draws the scene's own point light and, of these, the
// kMaxExtraPointLights nearest the camera.
inline constexpr usize kMaxExtraPointLights = 8;

} // namespace agi
