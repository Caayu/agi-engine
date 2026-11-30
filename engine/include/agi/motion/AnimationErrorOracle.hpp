#pragma once

#include "agi/motion/ReferenceCompressedClip.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace agi::motion {

struct ErrorStats {
    usize count{};
    double maximum{},mean{},rms{},p50{},p95{},p99{};
    bool percentilesValid{}; // >=20 observations
};
struct ClipErrorReport {
    ErrorStats translation,rotationRadians,rotationDegrees,scaleAbsolute,
               scaleRelative,modelDisplacement,chainEndDisplacement;
    usize timeSamples{};
};

// Offline independent oracle. It samples both scalar implementations and
// measures complete quaternion orientation and composed model positions.
// Allocations/sorts here are deliberately outside the animation hot path.
class AnimationErrorOracle {
public:
    [[nodiscard]] static std::optional<ClipErrorReport> measure(const Skeleton& skeleton,
        const AnimationClip& original,const ReferenceCompressedClip& rebuilt,
        TimeMode mode) {
        if (original.skeletonId()!=skeleton.id() || rebuilt.skeletonId()!=skeleton.id())
            return std::nullopt;
        std::vector<f32> times{0,original.duration(),original.duration()*0.5f,
                               -original.duration()*0.5f};
        collect(original.m_vecKeys,times);
        collect(original.m_quatKeys,times);
        collect(original.m_scaleKeys,times);
        std::sort(times.begin(),times.end());
        times.erase(std::unique(times.begin(),times.end()),times.end());
        Pose a(skeleton),b(skeleton);
        std::array<std::vector<double>,7> values;
        const auto parents=skeleton.parents();
        for (f32 time:times) {
            if (original.sample(skeleton,a,time,mode)!=SampleError::None ||
                rebuilt.sample(skeleton,b,time,mode)!=SampleError::None ||
                !a.evaluate(skeleton) || !b.evaluate(skeleton)) return std::nullopt;
            for (usize joint=0;joint<skeleton.size();++joint) {
                const auto& x=a.locals()[joint]; const auto& y=b.locals()[joint];
                values[0].push_back(distance(x.translation,y.translation));
                const double radians=orientation(x.rotation,y.rotation);
                values[1].push_back(radians);
                values[2].push_back(radians*180.0/3.14159265358979323846);
                double absolute=0,relative=0;
                const f32 xs[3]{x.scale.x,x.scale.y,x.scale.z};
                const f32 ys[3]{y.scale.x,y.scale.y,y.scale.z};
                for (int k=0;k<3;++k) {
                    const double difference=std::fabs(static_cast<double>(xs[k])-ys[k]);
                    absolute=std::max(absolute,difference);
                    relative=std::max(relative,difference/std::fabs(static_cast<double>(xs[k])));
                }
                values[3].push_back(absolute); values[4].push_back(relative);
                const auto& am=a.models()[joint]; const auto& bm=b.models()[joint];
                const double dx=static_cast<double>(am.m[0][3])-bm.m[0][3];
                const double dy=static_cast<double>(am.m[1][3])-bm.m[1][3];
                const double dz=static_cast<double>(am.m[2][3])-bm.m[2][3];
                const double displacement=std::sqrt(dx*dx+dy*dy+dz*dz);
                values[5].push_back(displacement);
                bool leaf=true;
                for (usize child=joint+1;child<parents.size();++child)
                    if (parents[child]==joint) { leaf=false; break; }
                if (leaf) values[6].push_back(displacement);
            }
        }
        ClipErrorReport result;
        result.timeSamples=times.size();
        result.translation=summarize(values[0]);
        result.rotationRadians=summarize(values[1]);
        result.rotationDegrees=summarize(values[2]);
        result.scaleAbsolute=summarize(values[3]);
        result.scaleRelative=summarize(values[4]);
        result.modelDisplacement=summarize(values[5]);
        result.chainEndDisplacement=summarize(values[6]);
        return result;
    }
private:
    template<class Key> static void collect(const std::vector<Key>& keys,std::vector<f32>& times) {
        // Each channel array is sorted within tracks, not globally. Include
        // all keys and every adjacent interval inside each runtime track.
        for (const Key& key:keys) times.push_back(key.time);
        for (usize i=1;i<keys.size();++i)
            if (keys[i].time>keys[i-1].time)
                times.push_back(keys[i-1].time+(keys[i].time-keys[i-1].time)*0.5f);
    }
    [[nodiscard]] static double distance(math::Vec3 a,math::Vec3 b) noexcept {
        const double x=static_cast<double>(a.x)-b.x,y=static_cast<double>(a.y)-b.y,
                     z=static_cast<double>(a.z)-b.z;
        return std::sqrt(x*x+y*y+z*z);
    }
    [[nodiscard]] static double orientation(math::Quat a,math::Quat b) noexcept {
        const double x[4]{a.x,a.y,a.z,a.w},y[4]{b.x,b.y,b.z,b.w};
        double dot=0,exterior=0;
        for (int i=0;i<4;++i) dot+=x[i]*y[i];
        for (int i=0;i<4;++i) for (int j=i+1;j<4;++j) {
            const double minor=x[i]*y[j]-x[j]*y[i]; exterior+=minor*minor;
        }
        return 2*std::atan2(std::sqrt(exterior),std::fabs(dot));
    }
    [[nodiscard]] static ErrorStats summarize(std::vector<double>& values) {
        ErrorStats result; result.count=values.size();
        if (values.empty()) return result;
        double sum=0,squared=0;
        for (double v:values) { result.maximum=std::max(result.maximum,v); sum+=v; squared+=v*v; }
        result.mean=sum/values.size(); result.rms=std::sqrt(squared/values.size());
        if (values.size()>=20) {
            std::sort(values.begin(),values.end());
            const auto quantile=[&](double p) { return values[static_cast<usize>(
                std::ceil(p*values.size()))-1]; };
            result.p50=quantile(0.5); result.p95=quantile(0.95); result.p99=quantile(0.99);
            result.percentilesValid=true;
        }
        return result;
    }
};
} // namespace agi::motion
