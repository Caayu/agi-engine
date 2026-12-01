#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Vec2.hpp"
#include "agi/math/Vec4.hpp"
#include "agi/renderer/Texture2D.hpp"
#include <memory>

namespace agi {

struct Material {
    math::Vec4                 baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    std::shared_ptr<Texture2D> albedoTexture{nullptr};
    math::Vec2                 uvScale{1.0f, 1.0f};
    f32                        specularStrength{0.35f};
    f32                        shininess{48.0f};
    // Cut-out (glTF alphaMode MASK, or a double-sided material): drawn from
    // both sides, texels with alpha below one half are not drawn and cast no
    // shadow. Hair, leaves, the edges of cloth.
    bool                       alphaCutout{false};
    // Northern Valley (small, isolated renderer additions):
    //   Lit    the default.
    //   Unlit  its own colour times `emissive`, through the fog (a flame, a glowing rune).
    //   Sky    the texture as it is, melting into the fog colour at the horizon; no fog, no light.
    //   Splat  terrain: the texture is a 2 x 2 atlas of tiling layers (each with a border of
    //          its own wrap), mixed by the vertex colour; `macroTiling` reads each layer again
    //          at that scale to break its repetition.
    //   Foliage  cut-out cards whose vertex normals stand for the volume of a plant: both
    //          sides are lit by them (a card's back is not lit as its front turned away).
    enum class Shading : u8 { Lit = 0, Unlit = 1, Sky = 2, Splat = 3, Foliage = 4 };
    Shading                    shading{Shading::Lit};
    f32                        emissive{1.0f};
    f32                        macroTiling{0.21f};
    // Vertices move with the wind by this much per metre of reach from their root: the
    // vertex colour alpha times 20 m (up the stem, out along a branch); 0 = still.
    f32                        windSway{0.0f};
};

} // namespace agi
