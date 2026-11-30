#pragma once

#include "agi/math/Affine3x4.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace agi::motion {

class AnimationClip;
class PoseBlender;
class AnimationTransition;
class AdditiveDelta;
class AdditiveBlender;
class ReferenceCompressedClip;
class AdaptiveQuantizedClip;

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
    Skeleton(const Skeleton&) = default;
    Skeleton(Skeleton&&) noexcept = default;
    Skeleton& operator=(const Skeleton&) = default;
    Skeleton& operator=(Skeleton&&) noexcept = default;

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
        result.m_id = s_nextId.fetch_add(1, std::memory_order_relaxed);
        if (error) *error = SkeletonError::None;
        return result;
    }

    [[nodiscard]] usize size() const noexcept { return m_parents.size(); }
    [[nodiscard]] u64 id() const noexcept { return m_id; }
    [[nodiscard]] usize memoryBytes() const noexcept {
        return sizeof(*this) + m_parents.capacity()*sizeof(u32) +
               m_sourceIndices.capacity()*sizeof(u32) +
               m_levelOffsets.capacity()*sizeof(u32) +
               m_bindLocal.capacity()*sizeof(LocalTransform) +
               m_inverseBind.capacity()*sizeof(math::Affine3x4);
    }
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
    Skeleton() = default;
    inline static std::atomic<u64> s_nextId{1};
    u64 m_id{0};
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
        : m_skeletonId(skeleton.id()),
          m_local(skeleton.bindLocals().begin(), skeleton.bindLocals().end()),
          m_model(skeleton.size()) {}

    [[nodiscard]] u64 skeletonId() const noexcept { return m_skeletonId; }
    [[nodiscard]] usize memoryBytes() const noexcept {
        return sizeof(*this) + m_local.capacity()*sizeof(LocalTransform) +
               m_model.capacity()*sizeof(math::Affine3x4);
    }
    [[nodiscard]] bool setLocal(usize index, const LocalTransform& local) noexcept {
        if (index >= m_local.size()) return false;
        m_modelsValid = false;
        m_localsValidated = false;
        m_localsFailed = false;
        m_local[index] = local;
        return true;
    }
    [[nodiscard]] std::span<const LocalTransform> locals() const noexcept { return m_local; }
    [[nodiscard]] bool modelsValid() const noexcept { return m_modelsValid; }
    void invalidateModels() noexcept { m_modelsValid = false; }
    [[nodiscard]] std::span<const math::Affine3x4> models() const noexcept {
        return m_modelsValid ? std::span<const math::Affine3x4>(m_model) : std::span<const math::Affine3x4>{};
    }

    [[nodiscard]] bool resetToBind(const Skeleton& skeleton) noexcept {
        if (skeleton.id() != m_skeletonId) return false;
        m_modelsValid = false;
        m_localsValidated = true; // bind locals were validated when built
        m_localsFailed = false;
        std::copy(skeleton.bindLocals().begin(), skeleton.bindLocals().end(), m_local.begin());
        return true;
    }

    // Scalar reference path. Local is joint->parent; model is joint->skeleton.
    // Rejects invalid locals before writing models. A non-finite composed model
    // returns false; model outputs are then unusable until a successful call.
    // Pose must match this skeleton's order.
    [[nodiscard]] bool evaluate(const Skeleton& skeleton) noexcept {
        m_modelsValid = false;
        const usize count = skeleton.size();
        if (skeleton.id() != m_skeletonId || m_local.size() != count || m_model.size() != count ||
            m_localsFailed) return false;
        if (!m_localsValidated) {
            for (const LocalTransform& local : m_local)
                if (!Skeleton::valid(local)) { m_localsFailed = true; return false; }
            m_localsValidated = true;
        }
        const auto parents = skeleton.parents();
        for (usize i = 0; i < count; ++i) {
            const LocalTransform& local = m_local[i];
            const math::Affine3x4 matrix = math::Affine3x4::fromTrs(
                local.translation, local.rotation, local.scale);
            m_model[i] = parents[i] == kNoParent ? matrix : m_model[parents[i]] * matrix;
            for (usize row = 0; row < 3; ++row)
                for (usize col = 0; col < 4; ++col)
                    if (!std::isfinite(m_model[i].m[row][col])) { m_localsFailed = true; return false; }
        }
        m_modelsValid = true;
        return true;
    }

private:
    friend class AnimationClip;
    friend class PoseBlender;
    friend class AnimationTransition;
    friend class AdditiveDelta;
    friend class AdditiveBlender;
    friend class ReferenceCompressedClip;
    friend class AdaptiveQuantizedClip;
    u64 m_skeletonId{0};
    bool m_modelsValid{false};
    bool m_localsValidated{true};
    bool m_localsFailed{false};
    std::vector<LocalTransform> m_local;
    std::vector<math::Affine3x4> m_model;
};

} // namespace agi::motion
