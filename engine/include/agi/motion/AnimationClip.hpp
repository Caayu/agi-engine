#pragma once

#include "agi/motion/Skeleton.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace agi::motion {

struct Vec3Key { f32 time{}; math::Vec3 value{}; };
struct QuatKey { f32 time{}; math::Quat value{}; };

// Track indices use Skeleton runtime order. Empty channel means bind value.
struct JointTrackInput {
    u32 joint{};
    std::span<const Vec3Key> translation{};
    std::span<const QuatKey> rotation{};
    std::span<const Vec3Key> scale{};
};

enum class ClipError {
    None, InvalidDuration, InvalidJoint, DuplicateJoint, InvalidTimestamp,
    InvalidValue, TooManyKeys
};
enum class TimeMode { Clamp, Loop };
enum class SampleError { None, IncompatibleRig, InvalidTime, InvalidResult };

// Immutable after build. All keys are packed by channel in contiguous arrays;
// per-joint ranges avoid per-track heap allocations and pointer chasing.
class AnimationClip {
    friend class ReferenceCompressedClip;
    friend class AnimationErrorOracle;
    friend class AdaptiveQuantizedClip;
public:
    AnimationClip(const AnimationClip&) = default;
    AnimationClip(AnimationClip&&) noexcept = default;
    AnimationClip& operator=(const AnimationClip&) = default;
    AnimationClip& operator=(AnimationClip&&) noexcept = default;

    [[nodiscard]] static std::optional<AnimationClip> build(
        const Skeleton& skeleton, f32 duration, std::span<const JointTrackInput> input,
        ClipError* error = nullptr) {
        auto fail = [error](ClipError reason) -> std::optional<AnimationClip> {
            if (error) *error = reason;
            return std::nullopt;
        };
        if (!std::isfinite(duration) || duration <= 0.0f) return fail(ClipError::InvalidDuration);
        AnimationClip clip;
        clip.m_skeletonId = skeleton.id();
        clip.m_duration = duration;
        clip.m_ranges.resize(skeleton.size());
        std::vector<bool> seen(skeleton.size());
        for (const JointTrackInput& track : input) {
            if (track.joint >= skeleton.size()) return fail(ClipError::InvalidJoint);
            if (seen[track.joint]) return fail(ClipError::DuplicateJoint);
            seen[track.joint] = true;
            Ranges& ranges = clip.m_ranges[track.joint];
            if (!append(track.translation, duration, false, clip.m_vecKeys, ranges.translation, error)) return std::nullopt;
            if (!appendRotation(track.rotation, duration, clip.m_quatKeys, ranges.rotation, error)) return std::nullopt;
            if (!append(track.scale, duration, true, clip.m_scaleKeys, ranges.scale, error)) return std::nullopt;
        }
        if (error) *error = ClipError::None;
        return clip;
    }

    [[nodiscard]] f32 duration() const noexcept { return m_duration; }
    [[nodiscard]] u64 skeletonId() const noexcept { return m_skeletonId; }
    [[nodiscard]] usize memoryBytes() const noexcept {
        return sizeof(*this) + m_ranges.capacity()*sizeof(Ranges) +
               m_vecKeys.capacity()*sizeof(Vec3Key) +
               m_quatKeys.capacity()*sizeof(QuatKey) +
               m_scaleKeys.capacity()*sizeof(Vec3Key);
    }

    // Scalar reference sampler. Does not allocate. On error, models remain invalid.
    // Clamp holds endpoint values; Loop maps into [0,duration), including exact duration -> 0.
    [[nodiscard]] SampleError sample(const Skeleton& skeleton, Pose& pose,
                                     f32 time, TimeMode mode) const noexcept {
        pose.invalidateModels();
        if (skeleton.id() != m_skeletonId || pose.skeletonId() != m_skeletonId)
            return SampleError::IncompatibleRig;
        if (!std::isfinite(time)) return SampleError::InvalidTime;
        const f32 t = mode == TimeMode::Clamp ? std::clamp(time, 0.0f, m_duration)
            : loopTime(time, m_duration);
        pose.m_localsValidated = false;
        pose.m_localsFailed = true;
        const auto bind = skeleton.bindLocals();
        for (usize i = 0; i < m_ranges.size(); ++i) {
            const Ranges& ranges = m_ranges[i];
            LocalTransform local = bind[i];
            if (ranges.translation.count)
                local.translation = sampleVec(m_vecKeys, ranges.translation, t);
            if (ranges.rotation.count)
                local.rotation = sampleQuat(m_quatKeys, ranges.rotation, t);
            if (ranges.scale.count)
                local.scale = sampleVec(m_scaleKeys, ranges.scale, t);
            // A valid pair of endpoint scales can interpolate through zero.
            // Reject that sample; never silently substitute a different scale.
            if (!Skeleton::valid(local)) return SampleError::InvalidResult;
            pose.m_local[i] = local;
        }
        pose.m_localsValidated = true;
        pose.m_localsFailed = false;
        return SampleError::None;
    }

private:
    AnimationClip() = default;
    struct Range { u32 first{0}; u32 count{0}; };
    struct Ranges { Range translation, rotation, scale; };
    u64 m_skeletonId{0};
    f32 m_duration{0};
    std::vector<Ranges> m_ranges;
    std::vector<Vec3Key> m_vecKeys;
    std::vector<QuatKey> m_quatKeys;
    std::vector<Vec3Key> m_scaleKeys;

    [[nodiscard]] static bool finite(const math::Vec3& v) noexcept {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    }
    [[nodiscard]] static bool validTimes(f32 time, f32 previous, f32 duration) noexcept {
        return std::isfinite(time) && time >= 0.0f && time <= duration && time > previous;
    }
    [[nodiscard]] static bool append(std::span<const Vec3Key> source, f32 duration, bool scale,
                                     std::vector<Vec3Key>& destination, Range& range,
                                     ClipError* error) {
        if (source.size() > static_cast<usize>(std::numeric_limits<u32>::max()) - destination.size()) {
            if (error) *error = ClipError::TooManyKeys;
            return false;
        }
        range = {static_cast<u32>(destination.size()), static_cast<u32>(source.size())};
        f32 previous = -1.0f;
        for (const Vec3Key& key : source) {
            if (!validTimes(key.time, previous, duration)) {
                if (error) *error = ClipError::InvalidTimestamp;
                return false;
            }
            if (!finite(key.value) || (scale &&
                (!std::isfinite(key.value.x * key.value.y * key.value.z) ||
                 std::fabs(key.value.x * key.value.y * key.value.z) <= 1.0e-8f))) {
                if (error) *error = ClipError::InvalidValue;
                return false;
            }
            previous = key.time;
            destination.push_back(key);
        }
        return true;
    }
    [[nodiscard]] static bool appendRotation(std::span<const QuatKey> source, f32 duration,
                                             std::vector<QuatKey>& destination, Range& range,
                                             ClipError* error) {
        if (source.size() > static_cast<usize>(std::numeric_limits<u32>::max()) - destination.size()) {
            if (error) *error = ClipError::TooManyKeys;
            return false;
        }
        range = {static_cast<u32>(destination.size()), static_cast<u32>(source.size())};
        f32 previous = -1.0f;
        for (const QuatKey& key : source) {
            if (!validTimes(key.time, previous, duration)) {
                if (error) *error = ClipError::InvalidTimestamp;
                return false;
            }
            const math::Quat& q = key.value;
            const f32 len2 = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
            if (!std::isfinite(len2) || len2 <= 1.0e-12f) {
                if (error) *error = ClipError::InvalidValue;
                return false;
            }
            previous = key.time;
            destination.push_back({key.time, q.normalized()});
        }
        return true;
    }
    [[nodiscard]] static f32 loopTime(f32 time, f32 duration) noexcept {
        f32 t = std::fmod(time, duration);
        if (t < 0.0f) t += duration;
        return t;
    }
    template<class Key>
    [[nodiscard]] static usize upper(std::span<const Key> keys, f32 time) noexcept {
        usize lo = 0, hi = keys.size();
        while (lo < hi) {
            const usize mid = lo + (hi - lo) / 2;
            if (keys[mid].time <= time) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }
    [[nodiscard]] static math::Vec3 sampleVec(const std::vector<Vec3Key>& all,
                                              Range range, f32 time) noexcept {
        const std::span<const Vec3Key> keys(all.data() + range.first, range.count);
        const usize next = upper(keys, time);
        if (next == 0) return keys.front().value;
        if (next == keys.size()) return keys.back().value;
        const Vec3Key& a = keys[next-1];
        const Vec3Key& b = keys[next];
        const f32 alpha = (time - a.time) / (b.time - a.time);
        return a.value * (1.0f - alpha) + b.value * alpha;
    }
    [[nodiscard]] static math::Quat sampleQuat(const std::vector<QuatKey>& all,
                                               Range range, f32 time) noexcept {
        const std::span<const QuatKey> keys(all.data() + range.first, range.count);
        const usize next = upper(keys, time);
        if (next == 0) return keys.front().value;
        if (next == keys.size()) return keys.back().value;
        const QuatKey& a = keys[next-1];
        const QuatKey& b = keys[next];
        const f32 alpha = (time - a.time) / (b.time - a.time);
        return math::Quat::slerp(a.value, b.value, alpha);
    }
};

} // namespace agi::motion
