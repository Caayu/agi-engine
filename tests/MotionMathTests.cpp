// AGI Motion M0: affine hierarchy, inverse, and shortest-path rotation interpolation.
#include "agi/math/Affine3x4.hpp"
#include "agi/math/Math.hpp"
#include <cmath>
#include <iostream>

namespace {
int failures = 0;
void check(bool ok, const char* expression, int line) {
    if (!ok) { std::cerr << "[FAIL] line " << line << ": " << expression << '\n'; ++failures; }
}
#define AGI_EXPECT(x) check((x), #x, __LINE__)

bool near(agi::f32 a, agi::f32 b, agi::f32 tolerance = 2.0e-4f) {
    return std::fabs(a - b) <= tolerance;
}
bool near(const agi::math::Vec3& a, const agi::math::Vec3& b) {
    return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
}
void expectMatrix(const agi::math::Mat4& a, const agi::math::Mat4& b) {
    for (agi::usize row = 0; row < 4; ++row)
        for (agi::usize col = 0; col < 4; ++col)
            AGI_EXPECT(near(a.m[row][col], b.m[row][col]));
}

void testAffine() {
    using namespace agi::math;
    const Vec3 point{0.7f, -1.2f, 2.4f};
    const Vec3 direction{-2.0f, 0.3f, 1.5f};
    const Affine3x4 identity;
    AGI_EXPECT(near(identity.transformPoint(point), point));

    // Mat4 product is the independent scalar oracle for parent * child.
    for (int i = 0; i < 64; ++i) {
        const float t = static_cast<float>(i) * 0.071f;
        const Vec3 p{t, -2.0f*t, 0.8f};
        const Vec3 c{-0.3f, t*0.5f, 1.3f};
        const Quat pr = Quat::fromEuler(t, -t*0.6f, 0.3f);
        const Quat cr = Quat::fromEuler(-t*0.3f, 0.7f, t);
        const Vec3 ps{i % 2 ? -1.5f : 1.5f, 0.7f, 2.0f};
        const Vec3 cs{0.6f, i % 3 ? 1.2f : -1.2f, 0.9f};
        const Affine3x4 parent = Affine3x4::fromTrs(p, pr, ps);
        const Affine3x4 child = Affine3x4::fromTrs(c, cr, cs);
        const Mat4 oracleParent = Mat4::translate(p) * pr.toMat4() * Mat4::scale(ps);
        const Mat4 oracleChild = Mat4::translate(c) * cr.toMat4() * Mat4::scale(cs);
        expectMatrix(parent.toMat4(), oracleParent);
        expectMatrix((parent * child).toMat4(), oracleParent * oracleChild);
        AGI_EXPECT(near((parent * child).transformPoint(point),
                        (oracleParent * oracleChild).transformPoint(point)));
        AGI_EXPECT(near((parent * child).transformDirection(direction),
                        (oracleParent * oracleChild).transformDirection(direction)));
        Affine3x4 inverse;
        AGI_EXPECT((parent * child).tryInverse(inverse));
        expectMatrix(((parent * child) * inverse).toMat4(), Mat4::identity());
        AGI_EXPECT(near(inverse.transformPoint((parent * child).transformPoint(point)), point));
    }
    Affine3x4 output = Affine3x4::fromTrs({2.0f, 3.0f, 4.0f}, Quat::identity(), Vec3::one());
    const Mat4 before = output.toMat4();
    AGI_EXPECT(!Affine3x4::fromTrs(Vec3::zero(), Quat::identity(), {1.0f, 0.0f, 1.0f}).tryInverse(output));
    expectMatrix(output.toMat4(), before);
}

void testInterpolation() {
    using namespace agi::math;
    const Quat a = Quat::identity();
    const Quat b = Quat::fromAxisAngle(Vec3::unitY(), radians(120.0f));
    const Quat minusB{-b.x, -b.y, -b.z, -b.w};
    for (int i = 0; i <= 10; ++i) {
        const float t = static_cast<float>(i) / 10.0f;
        const Quat q = Quat::nlerp(a, b, t);
        const Quat antipodal = Quat::nlerp(a, minusB, t);
        AGI_EXPECT(near(q.length(), 1.0f, 1.0e-5f));
        AGI_EXPECT(near(q.rotate(Vec3::unitX()), antipodal.rotate(Vec3::unitX())));
        if (i == 5) // Both paths have the same midpoint, though intermediate speeds differ.
            AGI_EXPECT(near(q.rotate(Vec3::unitX()), Quat::slerp(a, b, t).rotate(Vec3::unitX())));
    }
    AGI_EXPECT(near(Quat::nlerp(a, b, 0.0f).rotate(Vec3::unitX()), Vec3::unitX()));
    AGI_EXPECT(near(Quat::nlerp(a, b, 1.0f).rotate(Vec3::unitX()), b.rotate(Vec3::unitX())));
}
}

int main() {
    testAffine();
    testInterpolation();
    std::cout << "AGI Motion math: " << (failures ? "FAIL" : "PASS") << " (" << failures << " failures)\n";
    return failures ? 1 : 0;
}
