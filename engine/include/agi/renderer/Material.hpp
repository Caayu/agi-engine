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
};

} // namespace agi
