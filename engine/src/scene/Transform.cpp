#include "agi/scene/Transform.hpp"

namespace agi {

math::Mat4 Transform::worldMatrix() const noexcept {
    const math::Mat4 t = math::Mat4::translate(position);
    const math::Mat4 r = rotation.toMat4();
    const math::Mat4 s = math::Mat4::scale(scale);
    return t * r * s;
}

math::Mat4 Transform::normalMatrix() const noexcept {
    return worldMatrix().inverse().transpose();
}

} // namespace agi
