#pragma once
#include "agi/Engine.hpp"

// Opaque translation unit, compiled without whole-program optimization.
// All outputs are consumed after timing. Runtime-seeded inputs prevent folding.
namespace agi::bench {
void multiply(const math::Mat4* a, const math::Mat4* b, math::Mat4* out, usize n);
void inverse(const math::Mat4* in, math::Mat4* out, usize n);
void quaternion(const math::Quat* q, const math::Vec3* v, math::Vec3* rotated, math::Mat3* matrix, usize n);
void transform(const Transform* in, math::Mat4* world, math::Mat4* normal, usize n);
void transformWorld(const Transform* in, math::Mat4* world, usize n);
void transformCombined(const Transform* in, math::Mat4* world, math::Mat4* normal, usize n);
u64 consume(const void* data, usize bytes);
}
