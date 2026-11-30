#pragma once

#include "agi/motion/ReferenceCompressedClip.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>
#include <span>
#include <limits>

namespace agi::motion {

struct ErrorStats {
    usize count{};
    double maximum{},mean{},rms{},p50{},p95{},p99{};
    bool percentilesValid{}; // >=20 observations
};
struct ClipErrorReport {
    ErrorStats translation,rotationRadians,rotationDegrees,scaleAbsolute,
               scaleRelative,modelDisplacement,chainEndDisplacement,probeDisplacement;
    usize timeSamples{};
    std::vector<double> maximumModelPerJoint,maximumProbePerJoint;
};

// Offline independent oracle. It samples both scalar implementations and
// measures complete quaternion orientation and composed model positions.
// Allocations/sorts here are deliberately outside the animation hot path.
struct OracleOptions {
    u32 interiorSamplesPerInterval{1};
    std::span<const f32> extraTimes{}; // reconstructed timestamps or stress times
    std::span<const math::Vec3> jointLocalProbes{}; // empty or one per joint
};

class AnimationErrorOracle {
public:
    template<class Codec> [[nodiscard]] static std::optional<ClipErrorReport> measure(
        const Skeleton& skeleton,const AnimationClip& original,const Codec& rebuilt,
        TimeMode mode,OracleOptions options={}) {
        if (original.skeletonId()!=skeleton.id() || rebuilt.skeletonId()!=skeleton.id())
            return std::nullopt;
        if (options.interiorSamplesPerInterval>64) return std::nullopt;
        std::vector<f32> times{0,original.duration(),original.duration()*0.5f,
                               -original.duration()*0.5f,
                               std::nextafter(original.duration(),0.0f),
                               std::nextafter(0.0f,-1.0f)};
        if (!options.jointLocalProbes.empty() && options.jointLocalProbes.size()!=skeleton.size())
            return std::nullopt;
        for (f32 t:options.extraTimes) {
            if (!std::isfinite(t)) return std::nullopt;
            times.push_back(t);
        }
        for (const auto& ranges:original.m_ranges) {
            collect(original.m_vecKeys,ranges.translation.first,ranges.translation.count,
                    options.interiorSamplesPerInterval,times);
            collect(original.m_quatKeys,ranges.rotation.first,ranges.rotation.count,
                    options.interiorSamplesPerInterval,times);
            collect(original.m_scaleKeys,ranges.scale.first,ranges.scale.count,
                    options.interiorSamplesPerInterval,times);
        }
        std::sort(times.begin(),times.end());
        times.erase(std::unique(times.begin(),times.end()),times.end());
        Pose a(skeleton),b(skeleton);
        std::array<std::vector<double>,8> values;
        ClipErrorReport result;
        result.maximumModelPerJoint.assign(skeleton.size(),0);
        if (!options.jointLocalProbes.empty()) result.maximumProbePerJoint.assign(skeleton.size(),0);
        const auto parents=skeleton.parents();
        for (f32 time:times) {
            if (original.sample(skeleton,a,time,mode)!=SampleError::None ||
                rebuilt.sample(skeleton,b,time,mode)!=SampleError::None ||
                !a.evaluate(skeleton) || !b.evaluate(skeleton)) return std::nullopt;
            for (usize joint=0;joint<skeleton.size();++joint) {
                const auto& x=a.locals()[joint]; const auto& y=b.locals()[joint];
                const double translationError=distance(x.translation,y.translation);
                const double radians=orientation(x.rotation,y.rotation);
                double absolute=0,relative=0;
                const f32 xs[3]{x.scale.x,x.scale.y,x.scale.z};
                const f32 ys[3]{y.scale.x,y.scale.y,y.scale.z};
                for (int k=0;k<3;++k) {
                    const double difference=std::fabs(static_cast<double>(xs[k])-ys[k]);
                    absolute=std::max(absolute,difference);
                    relative=std::max(relative,difference/std::fabs(static_cast<double>(xs[k])));
                }
                const auto& am=a.models()[joint]; const auto& bm=b.models()[joint];
                const double dx=static_cast<double>(am.m[0][3])-bm.m[0][3];
                const double dy=static_cast<double>(am.m[1][3])-bm.m[1][3];
                const double dz=static_cast<double>(am.m[2][3])-bm.m[2][3];
                const double displacement=std::sqrt(dx*dx+dy*dy+dz*dz);
                if (!std::isfinite(translationError) || !std::isfinite(radians) ||
                    !std::isfinite(absolute) || !std::isfinite(relative) ||
                    !std::isfinite(displacement)) return std::nullopt;
                values[0].push_back(translationError);
                values[1].push_back(radians);
                values[2].push_back(radians*180.0/3.14159265358979323846);
                values[3].push_back(absolute); values[4].push_back(relative);
                values[5].push_back(displacement);
                result.maximumModelPerJoint[joint]=
                    std::max(result.maximumModelPerJoint[joint],displacement);
                if (!options.jointLocalProbes.empty()) {
                    const double probe=distance(am.transformPoint(options.jointLocalProbes[joint]),
                        bm.transformPoint(options.jointLocalProbes[joint]));
                    if (!std::isfinite(probe)) return std::nullopt;
                    values[7].push_back(probe);
                    result.maximumProbePerJoint[joint]=
                        std::max(result.maximumProbePerJoint[joint],probe);
                }
                bool leaf=true;
                for (usize child=joint+1;child<parents.size();++child)
                    if (parents[child]==joint) { leaf=false; break; }
                if (leaf) values[6].push_back(displacement);
            }
        }
        result.timeSamples=times.size();
        result.translation=summarize(values[0]);
        result.rotationRadians=summarize(values[1]);
        result.rotationDegrees=summarize(values[2]);
        result.scaleAbsolute=summarize(values[3]);
        result.scaleRelative=summarize(values[4]);
        result.modelDisplacement=summarize(values[5]);
        result.chainEndDisplacement=summarize(values[6]);
        result.probeDisplacement=summarize(values[7]);
        return result;
    }
private:
    template<class Key> static void collect(const std::vector<Key>& keys,usize first,usize count,
                                            u32 interior,std::vector<f32>& times) {
        for (usize i=0;i<count;++i) times.push_back(keys[first+i].time);
        for (usize i=1;i<count;++i) {
            const f32 a=keys[first+i-1].time,b=keys[first+i].time;
            for (u32 step=1;step<=interior;++step)
                times.push_back(static_cast<f32>(static_cast<double>(a)+
                    (static_cast<double>(b)-a)*step/(static_cast<double>(interior)+1)));
        }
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
