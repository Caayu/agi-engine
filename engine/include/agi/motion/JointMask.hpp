#pragma once

#include "agi/motion/Skeleton.hpp"
#include <cmath>
#include <optional>
#include <span>
#include <vector>

namespace agi::motion {

enum class JointMaskError { None, WrongSize, InvalidWeight };

// Immutable, shareable weights in Skeleton runtime order. No ancestor or
// descendant expansion: an authored fractional boundary forms a soft region.
class JointMask {
public:
    [[nodiscard]] static std::optional<JointMask> build(const Skeleton& skeleton,
                                                        std::span<const f32> weights,
                                                        JointMaskError* error = nullptr) {
        if (weights.size() != skeleton.size()) {
            if (error) *error = JointMaskError::WrongSize;
            return std::nullopt;
        }
        for (f32 weight : weights)
            if (!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) {
                if (error) *error = JointMaskError::InvalidWeight;
                return std::nullopt;
            }
        JointMask result;
        result.m_skeletonId = skeleton.id();
        result.m_weights.assign(weights.begin(), weights.end());
        if (error) *error = JointMaskError::None;
        return result;
    }

    [[nodiscard]] static std::optional<JointMask> uniform(const Skeleton& skeleton,
                                                          f32 weight,
                                                          JointMaskError* error = nullptr) {
        if (!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) {
            if (error) *error = JointMaskError::InvalidWeight;
            return std::nullopt;
        }
        JointMask result;
        result.m_skeletonId = skeleton.id();
        result.m_weights.assign(skeleton.size(),weight);
        if (error) *error = JointMaskError::None;
        return result;
    }

    [[nodiscard]] u64 skeletonId() const noexcept { return m_skeletonId; }
    [[nodiscard]] usize size() const noexcept { return m_weights.size(); }
    [[nodiscard]] usize memoryBytes() const noexcept {
        return sizeof(*this) + m_weights.capacity()*sizeof(f32);
    }
    [[nodiscard]] std::span<const f32> weights() const noexcept { return m_weights; }

private:
    JointMask() = default;
    u64 m_skeletonId{};
    std::vector<f32> m_weights;
};

} // namespace agi::motion
