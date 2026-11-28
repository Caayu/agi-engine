#pragma once

#include "agi/core/Types.hpp"
#include "agi/math/Mat4.hpp"
#include "agi/math/Quat.hpp"
#include "agi/math/Vec3.hpp"
#include <cmath>
#include <cstring>
#include <emmintrin.h> // SSE2: baseline of every x64 target

namespace agi {

struct Transform {
    math::Vec3 position{0.0f, 0.0f, 0.0f};
    math::Quat rotation{math::Quat::identity()};
    math::Vec3 scale{1.0f, 1.0f, 1.0f};

    // World = T * R * S (column vectors, row-major storage, HLSL mul(M, v)).
    // Built directly from the components (ADR 0005); equal to the generic
    // product for finite inputs except for the sign of zero.
    [[nodiscard]] math::Mat4 worldMatrix() const noexcept;
    // inverse(world)^T, identity when |sx*sy*sz| < 1e-8 (same contract as
    // Mat4::inverse). Built directly as R * S^-1 plus its translation row.
    [[nodiscard]] math::Mat4 normalMatrix() const noexcept;
    // Both matrices sharing one quaternion-to-rotation evaluation. The outputs
    // are only written (rows in ascending address order), never read, so they
    // may live in write-combined upload memory.
    void worldAndNormalMatrices(math::Mat4& outWorld, math::Mat4& outNormal) const noexcept;
    // Same values written into plain row-major float[4][4] storage (the layout
    // of an HLSL row_major float4x4), for destinations that are not Mat4
    // objects such as a constant buffer being filled in place.
    void worldAndNormalMatrices(f32 (&outWorld)[4][4], f32 (&outNormal)[4][4]) const noexcept;

    // v0.2 generic formulation (4x4 products + cofactor inverse), kept as the
    // equivalence oracle for tests and benchmarks. Not for runtime use.
    [[nodiscard]] math::Mat4 referenceWorldMatrix() const noexcept;
    [[nodiscard]] math::Mat4 referenceNormalMatrix() const noexcept;

    [[nodiscard]] math::Vec3 forward() const noexcept { return rotation.rotate(math::Vec3::forward()); }
    [[nodiscard]] math::Vec3 right() const noexcept   { return rotation.rotate(math::Vec3::right()); }
    [[nodiscard]] math::Vec3 up() const noexcept      { return rotation.rotate(math::Vec3::up()); }

    void translate(const math::Vec3& delta) noexcept { position += delta; }

    void rotateAroundAxis(const math::Vec3& axis, f32 angleRad) noexcept {
        rotation = (math::Quat::fromAxisAngle(axis, angleRad) * rotation).normalized();
    }
};

namespace detail {

// ---------------------------------------------------------------------------
// Direct TRS construction (ADR 0005), SSE2 formulation (ADR 0006).
//
// Reference semantics (v0.2): world = T * R * S with generic 4x4 products and
// normal = inverse(world)^T via a 4x4 cofactor inverse. With column vectors and
// row-major storage the product expands to
//     world[r][c]  = R[r][c] * s[c]                (r, c < 3)
//     world[r][3]  = t[r],  world[3] = (0, 0, 0, 1)
//     normal[r][c] = R[r][c] / s[c]                (r, c < 3)
//     normal[3][c] = -(R[0][c]t.x + R[1][c]t.y + R[2][c]t.z) / s[c]
//     normal[r][3] = 0, normal[3][3] = 1.
//
// Every lane below evaluates the same IEEE-754 single-precision expression
// tree, in the same order, as the scalar v0.3.0 code (Quat::normalized(),
// Quat::toMat4(), then the per-column scale), so the results are bit-identical
// to it: mulps/addps/subps/divps/sqrtss round exactly like their scalar forms,
// x + x == 2 * x and a * b == b * a. No FMA and no reciprocal estimate.
// What changes is how the values travel: four-float rows are produced in
// registers and written with one 16-byte store each. The scalar code wrote
// 4-byte floats that were then copied with 16-byte loads, which defeats
// store-to-load forwarding on every matrix (measured; ADR 0006).
// ---------------------------------------------------------------------------

// rows r = (R[r][0], R[r][1], R[r][2], t[r]).
struct TrsRows {
    __m128 r0, r1, r2;
};

[[nodiscard]] inline __m128 trsLoadQuat(const math::Quat& q) noexcept {
    static_assert(sizeof(math::Quat) == sizeof(__m128), "Quat is four packed floats");
    __m128 v;
    std::memcpy(&v, &q, sizeof(v)); // object representation; one unaligned load
    return v;
}

[[nodiscard]] inline TrsRows trsRows(const math::Quat& rotation, const math::Vec3& t) noexcept {
    __m128 q = trsLoadQuat(rotation); // (x, y, z, w)

    // Quat::normalized(): len = sqrt(((xx + yy) + zz) + ww); identity when
    // len <= 1e-6. A NaN length compares false and propagates, as before.
    const __m128 sq = _mm_mul_ps(q, q);
    __m128 len2 = _mm_add_ss(sq, _mm_shuffle_ps(sq, sq, _MM_SHUFFLE(1, 1, 1, 1)));
    len2 = _mm_add_ss(len2, _mm_shuffle_ps(sq, sq, _MM_SHUFFLE(2, 2, 2, 2)));
    len2 = _mm_add_ss(len2, _mm_shuffle_ps(sq, sq, _MM_SHUFFLE(3, 3, 3, 3)));
    const __m128 len = _mm_sqrt_ss(len2);
    if (_mm_cvtss_f32(len) <= 1.0e-6f) {
        q = _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f);
    } else {
        const __m128 inv = _mm_div_ss(_mm_set_ss(1.0f), len);
        q = _mm_mul_ps(q, _mm_shuffle_ps(inv, inv, _MM_SHUFFLE(0, 0, 0, 0)));
    }

    // Quat::toMat4() products.
    const __m128 yzx = _mm_shuffle_ps(q, q, _MM_SHUFFLE(3, 0, 2, 1));
    const __m128 www = _mm_shuffle_ps(q, q, _MM_SHUFFLE(3, 3, 3, 3));
    const __m128 p1  = _mm_mul_ps(q, q);   // (xx, yy, zz, -)
    const __m128 p2  = _mm_mul_ps(q, yzx); // (xy, yz, zx, -)
    const __m128 p3  = _mm_mul_ps(www, q); // (wx, wy, wz, -)

    // Diagonal: 1 - 2 * (yy + zz), 1 - 2 * (xx + zz), 1 - 2 * (xx + yy).
    const __m128 da   = _mm_shuffle_ps(p1, p1, _MM_SHUFFLE(3, 0, 0, 1)); // (yy, xx, xx, -)
    const __m128 db   = _mm_shuffle_ps(p1, p1, _MM_SHUFFLE(3, 1, 2, 2)); // (zz, zz, yy, -)
    const __m128 dsum = _mm_add_ps(da, db);
    const __m128 diag = _mm_sub_ps(_mm_set1_ps(1.0f), _mm_add_ps(dsum, dsum)); // (R00, R11, R22, -)

    // Off-diagonal: 2 * (a + b) and 2 * (a - b).
    const __m128 p3s  = _mm_shuffle_ps(p3, p3, _MM_SHUFFLE(3, 1, 0, 2)); // (wz, wx, wy, -)
    const __m128 sum  = _mm_add_ps(p2, p3s);
    const __m128 dif  = _mm_sub_ps(p2, p3s);
    const __m128 sum2 = _mm_add_ps(sum, sum); // (R10, R21, R02, -)
    const __m128 dif2 = _mm_add_ps(dif, dif); // (R01, R12, R20, -)

    // Assemble rows. Lane 3 comes from the translation scalars only, so it
    // never carries a value derived from an unused lane.
    const __m128 tx = _mm_load_ss(&t.x);
    const __m128 ty = _mm_load_ss(&t.y);
    const __m128 tz = _mm_load_ss(&t.z);
    TrsRows rows;
    rows.r0 = _mm_shuffle_ps(_mm_unpacklo_ps(diag, dif2),                          // (R00, R01, ..)
                             _mm_shuffle_ps(sum2, tx, _MM_SHUFFLE(0, 0, 2, 2)),    // (R02, R02, tx, tx)
                             _MM_SHUFFLE(2, 0, 1, 0));
    rows.r1 = _mm_shuffle_ps(_mm_shuffle_ps(sum2, diag, _MM_SHUFFLE(1, 1, 0, 0)),  // (R10, R10, R11, R11)
                             _mm_shuffle_ps(dif2, ty, _MM_SHUFFLE(0, 0, 1, 1)),    // (R12, R12, ty, ty)
                             _MM_SHUFFLE(2, 0, 2, 0));
    rows.r2 = _mm_shuffle_ps(_mm_shuffle_ps(dif2, sum2, _MM_SHUFFLE(1, 1, 2, 2)),  // (R20, R20, R21, R21)
                             _mm_shuffle_ps(diag, tz, _MM_SHUFFLE(0, 0, 2, 2)),    // (R22, R22, tz, tz)
                             _MM_SHUFFLE(2, 0, 2, 0));
    return rows;
}

inline void trsStoreWorld(const TrsRows& rows, const math::Vec3& s, f32 (&w)[4][4]) noexcept {
    const __m128 sv = _mm_setr_ps(s.x, s.y, s.z, 1.0f); // lane 3: t * 1 is exact
    _mm_storeu_ps(w[0], _mm_mul_ps(rows.r0, sv));
    _mm_storeu_ps(w[1], _mm_mul_ps(rows.r1, sv));
    _mm_storeu_ps(w[2], _mm_mul_ps(rows.r2, sv));
    _mm_storeu_ps(w[3], _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f));
}

inline void trsStoreNormal(const TrsRows& rows, const math::Vec3& t, const math::Vec3& s, f32 (&n)[4][4]) noexcept {
    const __m128 unitW = _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f);
    const f32 det = s.x * s.y * s.z;
    if (std::fabs(det) < 1.0e-8f) { // same threshold and NaN behaviour as Mat4::inverse()
        _mm_storeu_ps(n[0], _mm_setr_ps(1.0f, 0.0f, 0.0f, 0.0f));
        _mm_storeu_ps(n[1], _mm_setr_ps(0.0f, 1.0f, 0.0f, 0.0f));
        _mm_storeu_ps(n[2], _mm_setr_ps(0.0f, 0.0f, 1.0f, 0.0f));
        _mm_storeu_ps(n[3], unitW);
        return;
    }
    const __m128 inv  = _mm_div_ps(_mm_set1_ps(1.0f), _mm_setr_ps(s.x, s.y, s.z, 1.0f));
    const __m128 xyz  = _mm_castsi128_ps(_mm_setr_epi32(-1, -1, -1, 0)); // keep lanes 0..2, lane 3 -> +0
    const __m128 dotT = _mm_add_ps(_mm_add_ps(_mm_mul_ps(rows.r0, _mm_set1_ps(t.x)),
                                              _mm_mul_ps(rows.r1, _mm_set1_ps(t.y))),
                                   _mm_mul_ps(rows.r2, _mm_set1_ps(t.z)));
    const __m128 row3 = _mm_mul_ps(_mm_xor_ps(dotT, _mm_set1_ps(-0.0f)), inv);
    _mm_storeu_ps(n[0], _mm_and_ps(_mm_mul_ps(rows.r0, inv), xyz));
    _mm_storeu_ps(n[1], _mm_and_ps(_mm_mul_ps(rows.r1, inv), xyz));
    _mm_storeu_ps(n[2], _mm_and_ps(_mm_mul_ps(rows.r2, inv), xyz));
    _mm_storeu_ps(n[3], _mm_or_ps(_mm_and_ps(row3, xyz), unitW));
}

} // namespace detail

inline math::Mat4 Transform::worldMatrix() const noexcept {
    math::Mat4 w;
    detail::trsStoreWorld(detail::trsRows(rotation, position), scale, w.m);
    return w;
}

inline math::Mat4 Transform::normalMatrix() const noexcept {
    math::Mat4 n;
    detail::trsStoreNormal(detail::trsRows(rotation, position), position, scale, n.m);
    return n;
}

inline void Transform::worldAndNormalMatrices(f32 (&outWorld)[4][4], f32 (&outNormal)[4][4]) const noexcept {
    const detail::TrsRows rows = detail::trsRows(rotation, position);
    detail::trsStoreWorld(rows, scale, outWorld);
    detail::trsStoreNormal(rows, position, scale, outNormal);
}

inline void Transform::worldAndNormalMatrices(math::Mat4& outWorld, math::Mat4& outNormal) const noexcept {
    worldAndNormalMatrices(outWorld.m, outNormal.m);
}

} // namespace agi
