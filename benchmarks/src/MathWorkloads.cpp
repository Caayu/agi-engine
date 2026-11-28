#include "MathWorkloads.hpp"

namespace agi::bench {
void multiply(const math::Mat4* a, const math::Mat4* b, math::Mat4* out, usize n) {
    for (usize i = 0; i < n; ++i) out[i] = a[i] * b[i];
}
void inverse(const math::Mat4* in, math::Mat4* out, usize n) {
    for (usize i = 0; i < n; ++i) out[i] = in[i].inverse();
}
void quaternion(const math::Quat* q, const math::Vec3* v, math::Vec3* rotated, math::Mat3* matrix, usize n) {
    for (usize i = 0; i < n; ++i) { rotated[i] = q[i].rotate(v[i]); matrix[i] = math::Mat3::fromQuat(q[i]); }
}
void transform(const Transform* in, math::Mat4* world, math::Mat4* normal, usize n) {
    for (usize i = 0; i < n; ++i) { world[i] = in[i].worldMatrix(); normal[i] = in[i].normalMatrix(); }
}
void transformWorld(const Transform* in, math::Mat4* world, usize n) {
    for (usize i = 0; i < n; ++i) world[i] = in[i].worldMatrix();
}
void transformCombined(const Transform* in, math::Mat4* world, math::Mat4* normal, usize n) {
    for (usize i = 0; i < n; ++i) in[i].worldAndNormalMatrices(world[i], normal[i]);
}
u64 consume(const void* data, usize bytes) {
    const auto* p = static_cast<const u8*>(data);
    u64 hash = 14695981039346656037ULL;
    for (usize i = 0; i < bytes; ++i) hash = (hash ^ p[i]) * 1099511628211ULL;
    return hash;
}
}
