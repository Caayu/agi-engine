#pragma once

#include "agi/math/Affine3x4.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace agi::motion {

inline constexpr u32 kNoParent = std::numeric_limits<u32>::max();

// Joint-local TRS, 40 bytes. Its parent may be any articulated model node.
struct LocalTransform {
    math::Vec3 translation{};
    math::Quat rotation{};
    math::Vec3 scale{math::Vec3::one()};
};
static_assert(sizeof(LocalTransform) == 40);

struct JointInput {
    u32 parent{kNoParent}; // Input index, not runtime index.
    LocalTransform bindLocal{};
};

enum class SkeletonError {
    None, Empty, TooManyJoints, InvalidParent, Cycle, InvalidTransform,
    SingularBind
};

// Immutable after build. Runtime indices are breadth-first and parent-before-child.
// Multiple roots are allowed; each has model space equal to its local space.
class Skeleton {
public:
    [[nodiscard]] static std::optional<Skeleton> build(std::span<const JointInput> input,
                                                       SkeletonError* error = nullptr) {
        auto fail = [error](SkeletonError reason) -> std::optional<Skeleton> {
            if (error) *error = reason;
            return std::nullopt;
        };
        if (input.empty()) return fail(SkeletonError::Empty);
        if (input.size() >= static_cast<usize>(kNoParent)) return fail(SkeletonError::TooManyJoints);
        const u32 count = static_cast<u32>(input.size());
        std::vector<u32> firstChild(count, kNoParent);
        std::vector<u32> nextSibling(count, kNoParent);
        // Reverse insertion retains input order among siblings.
        for (u32 i = count; i-- > 0;) {
            const u32 parent = input[i].parent;
            if (parent == kNoParent) continue;
            if (parent >= count) return fail(SkeletonError::InvalidParent);
            nextSibling[i] = firstChild[parent];
            firstChild[parent] = i;
        }
        std::vector<u32> queue;
        queue.reserve(count);
        for (u32 i = 0; i < count; ++i)
            if (input[i].parent == kNoParent) queue.push_back(i);
        if (queue.empty()) return fail(SkeletonError::Cycle);
        Skeleton result;
        result.m_sourceIndices.reserve(count);
        result.m_levelOffsets.push_back(0);
        u32 head = 0;
        while (head < queue.size()) {
            const u32 levelEnd = static_cast<u32>(queue.size());
            while (head < levelEnd) {
                const u32 index = queue[head++];
                result.m_sourceIndices.push_back(index);
                for (u32 child = firstChild[index]; child != kNoParent; child = nextSibling[child])
                    queue.push_back(child);
            }
            result.m_levelOffsets.push_back(head);
        }
        if (queue.size() != input.size()) return fail(SkeletonError::Cycle);

        std::vector<u32> runtimeIndex(count);
        for (u32 i = 0; i < count; ++i) runtimeIndex[result.m_sourceIndices[i]] = i;
        result.m_parents.reserve(count);
        result.m_bindLocal.reserve(count);
        result.m_inverseBind.reserve(count);
        std::vector<math::Affine3x4> bindModel;
        bindModel.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            const JointInput& source = input[result.m_sourceIndices[i]];
            LocalTransform local = source.bindLocal;
            if (!valid(local)) return fail(SkeletonError::InvalidTransform);
            local.rotation = local.rotation.normalized();
            const u32 parent = source.parent == kNoParent ? kNoParent : runtimeIndex[source.parent];
            result.m_parents.push_back(parent);
            result.m_bindLocal.push_back(local);
            const math::Affine3x4 localMatrix = math::Affine3x4::fromTrs(
                local.translation, local.rotation, local.scale);
            const math::Affine3x4 model = parent == kNoParent ? localMatrix : bindModel[parent] * localMatrix;
            math::Affine3x4 inverse;
            if (!model.tryInverse(inverse)) return fail(SkeletonError::SingularBind);
            bindModel.push_back(model);
            result.m_inverseBind.push_back(inverse);
        }
        if (error) *error = SkeletonError::None;
        return result;
    }

    [[nodiscard]] usize size() const noexcept { return m_parents.size(); }
    [[nodiscard]] std::span<const u32> parents() const noexcept { return m_parents; }
    [[nodiscard]] std::span<const LocalTransform> bindLocals() const noexcept { return m_bindLocal; }
    [[nodiscard]] std::span<const math::Affine3x4> inverseBind() const noexcept { return m_inverseBind; }
    [[nodiscard]] std::span<const u32> sourceIndices() const noexcept { return m_sourceIndices; }
    [[nodiscard]] std::span<const u32> levelOffsets() const noexcept { return m_levelOffsets; }

    [[nodiscard]] static bool valid(const LocalTransform& local) noexcept {
        const auto finite3 = [](const math::Vec3& v) {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        };
        const math::Quat& q = local.rotation;
        const f32 lengthSquared = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
        const f32 determinant = local.scale.x * local.scale.y * local.scale.z;
        return finite3(local.translation) && finite3(local.scale) &&
               std::isfinite(lengthSquared) && lengthSquared > 1.0e-12f &&
               std::isfinite(determinant) && std::fabs(determinant) > 1.0e-8f;
    }

private:
    std::vector<u32> m_parents;
    std::vector<u32> m_sourceIndices;
    std::vector<u32> m_levelOffsets;
    std::vector<LocalTransform> m_bindLocal;
    std::vector<math::Affine3x4> m_inverseBind;
};

// Per-instance mutable buffers. Construction allocates; evaluation never does.
class Pose {
public:
    explicit Pose(const Skeleton& skeleton)
        : m_local(skeleton.bindLocals().begin(), skeleton.bindLocals().end()),
          m_model(skeleton.size()) {}

    [[nodiscard]] std::span<LocalTransform> locals() noexcept { return m_local; }
    [[nodiscard]] std::span<const LocalTransform> locals() const noexcept { return m_local; }
    [[nodiscard]] std::span<const math::Affine3x4> models() const noexcept { return m_model; }

    void resetToBind(const Skeleton& skeleton) {
        if (skeleton.size() == m_local.size())
            std::copy(skeleton.bindLocals().begin(), skeleton.bindLocals().end(), m_local.begin());
    }

    // Scalar reference path. Local is joint->parent; model is joint->skeleton.
    // Rejects invalid locals before writing models. A non-finite composed model
    // returns false; model outputs are then unusable until a successful call.
    // Pose must match this skeleton's order.
    [[nodiscard]] bool evaluate(const Skeleton& skeleton) noexcept {
        const usize count = skeleton.size();
        if (m_local.size() != count || m_model.size() != count) return false;
        for (const LocalTransform& local : m_local)
            if (!Skeleton::valid(local)) return false;
        const auto parents = skeleton.parents();
        for (usize i = 0; i < count; ++i) {
            const LocalTransform& local = m_local[i];
            const math::Affine3x4 matrix = math::Affine3x4::fromTrs(
                local.translation, local.rotation, local.scale);
            m_model[i] = parents[i] == kNoParent ? matrix : m_model[parents[i]] * matrix;
            for (usize row = 0; row < 3; ++row)
                for (usize col = 0; col < 4; ++col)
                    if (!std::isfinite(m_model[i].m[row][col])) return false;
        }
        return true;
    }

private:
    std::vector<LocalTransform> m_local;
    std::vector<math::Affine3x4> m_model;
};

} // namespace agi::motion
