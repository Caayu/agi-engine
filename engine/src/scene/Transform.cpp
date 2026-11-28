#include "agi/scene/Transform.hpp"
#include <cmath>

namespace agi {

// The direct TRS construction lives inline in Transform.hpp.

math::Mat4 Transform::referenceWorldMatrix() const noexcept {
    return math::Mat4::translate(position) * rotation.toMat4() * math::Mat4::scale(scale);
}

math::Mat4 Transform::referenceNormalMatrix() const noexcept {
    return referenceWorldMatrix().inverse().transpose();
}

} // namespace agi
