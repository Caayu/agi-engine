#pragma once

#include "agi/math/Vec2.hpp"
#include "agi/math/Vec3.hpp"
#include "agi/math/Vec4.hpp"

namespace agi {

struct Vertex {
    math::Vec3 position{0.0f, 0.0f, 0.0f};
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    math::Vec2 uv{0.0f, 0.0f};
    math::Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

} // namespace agi
