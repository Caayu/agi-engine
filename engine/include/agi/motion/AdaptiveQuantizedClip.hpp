#pragma once

#include "agi/motion/AnimationErrorOracle.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>
#include <vector>
#include <utility>

namespace agi::motion {

struct QuantizationBudget {
    double translation{0.001},rotationDegrees{0.1},scaleRelative{0.001};
    double model{0.005},probe{0.01};
    std::span<const math::Vec3> probes{};
    std::span<const u32> criticalJoints{};
    std::span<const f32> extraTimes{};
    u32 interiorSamples{8};
    double criticalModel{0.005},criticalProbe{0.01};
};
enum class QuantizedError { None, IncompatibleRig, InvalidPacket, Truncated,
    InvalidValue, UnsupportedPlatform, FallbackReference };
enum class QuantizedFallbackCause { None, TrackLimit, InvalidQuantizedValue, ErrorBudget };

// Versioned in-process packet. Channel descriptor: absent, raw constant, or
// animated 16-bit track-local bounds / Smallest Three. Float32 times unchanged.
class AdaptiveQuantizedClip {
public:
    struct Channel { u32 offset{}; u16 count{}; u8 mode{}; u8 reserved{}; };
    struct Channels { Channel translation,rotation,scale; };
    struct Header { u32 magic{},version{},joints{},payloadBytes{}; f32 duration{};
                    u32 reserved{}; u64 rig{}; };
    static_assert(sizeof(Channel)==8 && sizeof(Channels)==24 && sizeof(Header)==32);

    // Per playback instance. prepare() may allocate; sample() never does.
    class SamplingContext {
    public:
        struct Entry {
            f32 firstTime{},secondTime{};
            bool ready{};
            // XYZ for vectors, XYZW for quaternions; one storage shape per channel.
            math::Quat firstValue{},secondValue{};
        };
        [[nodiscard]] bool prepare(const AdaptiveQuantizedClip& clip) {
            if (!clip.intact() && !clip.m_reference) return false;
            m_channels.resize(clip.m_header.joints);
            m_entries.resize(static_cast<usize>(clip.m_header.joints)*3);
            return rebind(clip);
        }
        [[nodiscard]] usize allocatedBytes() const noexcept {
            return sizeof(*this)+m_channels.capacity()*sizeof(Channels)+
                m_entries.capacity()*sizeof(Entry);
        }
    private:
        friend class AdaptiveQuantizedClip;
        [[nodiscard]] bool rebind(const AdaptiveQuantizedClip& clip) noexcept {
            if (m_channels.size()!=clip.m_header.joints ||
                m_entries.size()!=static_cast<usize>(clip.m_header.joints)*3) return false;
            if (!clip.m_reference) for (usize i=0;i<m_channels.size();++i)
                m_channels[i]=get<Channels>(clip.m_packet,sizeof(Header)+i*sizeof(Channels));
            for (auto& entry:m_entries) entry.ready=false;
            m_asset=clip.m_assetId; m_rig=clip.m_header.rig;
            m_hasLastTime=false;
            return true;
        }
        u64 m_asset{},m_rig{};
        f32 m_lastTime{};
        bool m_hasLastTime{};
        std::vector<Channels> m_channels;
        std::vector<Entry> m_entries;
    };

    [[nodiscard]] static std::optional<AdaptiveQuantizedClip> build(const Skeleton& skeleton,
        const AnimationClip& source,const QuantizationBudget& budget={},
        QuantizedError* error=nullptr) {
        if constexpr (std::endian::native!=std::endian::little) {
            if (error) *error=QuantizedError::UnsupportedPlatform;
            return std::nullopt;
        }
        if (source.skeletonId()!=skeleton.id() || source.m_ranges.size()!=skeleton.size()) {
            if (error) *error=QuantizedError::IncompatibleRig;
            return std::nullopt;
        }
        if (skeleton.size()>std::numeric_limits<u32>::max() || !std::isfinite(budget.translation) ||
            !std::isfinite(budget.rotationDegrees) || !std::isfinite(budget.scaleRelative) ||
            !std::isfinite(budget.model) || !std::isfinite(budget.probe) ||
            !std::isfinite(budget.criticalModel) || !std::isfinite(budget.criticalProbe) ||
            budget.translation<0 || budget.rotationDegrees<0 || budget.scaleRelative<0 ||
            budget.model<0 || budget.probe<0 || budget.criticalModel<0 ||
            budget.criticalProbe<0 || budget.interiorSamples>64 ||
            (!budget.probes.empty() && budget.probes.size()!=skeleton.size())) {
            if (error) *error=QuantizedError::InvalidValue;
            return std::nullopt;
        }
        for (u32 joint:budget.criticalJoints)
            if (joint>=skeleton.size()) {
                if (error) *error=QuantizedError::InvalidValue; return std::nullopt;
            }
        for (f32 time:budget.extraTimes)
            if (!std::isfinite(time)) {
                if (error) *error=QuantizedError::InvalidValue; return std::nullopt;
            }
        for (const auto& point:budget.probes)
            if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
                !std::isfinite(point.z)) {
                if (error) *error=QuantizedError::InvalidValue; return std::nullopt;
            }
        AdaptiveQuantizedClip result;
        result.m_header={kMagic,1,static_cast<u32>(skeleton.size()),0,source.duration(),0,skeleton.id()};
        result.m_packet.resize(sizeof(Header)+skeleton.size()*sizeof(Channels));
        const usize payloadStart=result.m_packet.size();
        for (usize joint=0;joint<skeleton.size();++joint) {
            const auto& ranges=source.m_ranges[joint];
            Channels channels;
            if (!appendVec(result.m_packet,payloadStart,source.m_vecKeys,ranges.translation,channels.translation) ||
                !appendQuat(result.m_packet,payloadStart,source.m_quatKeys,ranges.rotation,channels.rotation) ||
                !appendVec(result.m_packet,payloadStart,source.m_scaleKeys,ranges.scale,channels.scale)) {
                return fallback(skeleton,source,result,error,QuantizedFallbackCause::TrackLimit);
            }
            put(result.m_packet,sizeof(Header)+joint*sizeof(Channels),channels);
        }
        const usize payload=result.m_packet.size()-result.metadataBytes();
        if (payload>std::numeric_limits<u32>::max())
            return fallback(skeleton,source,result,error,QuantizedFallbackCause::TrackLimit);
        result.m_header.payloadBytes=static_cast<u32>(payload);
        put(result.m_packet,0,result.m_header);
        if (!validate(skeleton,result.m_packet) || !result.validateValues(skeleton))
            return fallback(skeleton,source,result,error,QuantizedFallbackCause::InvalidQuantizedValue);
        for (const auto& ranges:source.m_ranges)
            result.m_animatedChannels+=(ranges.translation.count>1)+(ranges.rotation.count>1)+
                (ranges.scale.count>1);
        OracleOptions options; options.interiorSamplesPerInterval=budget.interiorSamples;
        options.extraTimes=budget.extraTimes; options.jointLocalProbes=budget.probes;
        const auto report=AnimationErrorOracle::measure(skeleton,source,result,TimeMode::Clamp,options);
        const auto loop=AnimationErrorOracle::measure(skeleton,source,result,TimeMode::Loop,options);
        const auto passes=[&](const std::optional<ClipErrorReport>& r) {
            if (!r || r->translation.maximum>budget.translation ||
                r->rotationDegrees.maximum>budget.rotationDegrees ||
                r->scaleRelative.maximum>budget.scaleRelative ||
                r->modelDisplacement.maximum>budget.model ||
                (!budget.probes.empty() && r->probeDisplacement.maximum>budget.probe))
                return false;
            for (u32 joint:budget.criticalJoints)
                if (r->maximumModelPerJoint[joint]>budget.criticalModel ||
                    (!budget.probes.empty() &&
                     r->maximumProbePerJoint[joint]>budget.criticalProbe)) return false;
            return true;
        };
        if (!passes(report) || !passes(loop))
            return fallback(skeleton,source,result,error,QuantizedFallbackCause::ErrorBudget);
        result.m_packet.shrink_to_fit(); // shared asset, outside sampling
        if (error) *error=QuantizedError::None;
        return result;
    }

    [[nodiscard]] static std::optional<AdaptiveQuantizedClip> read(const Skeleton& skeleton,
        std::span<const std::byte> bytes,QuantizedError* error=nullptr) {
        if constexpr (std::endian::native!=std::endian::little) {
            if (error) *error=QuantizedError::UnsupportedPlatform; return std::nullopt;
        }
        if (bytes.size()<sizeof(Header)) {
            if (error) *error=QuantizedError::Truncated; return std::nullopt;
        }
        const Header h=get<Header>(bytes,0);
        if (h.rig!=skeleton.id() || h.joints!=skeleton.size()) {
            if (error) *error=QuantizedError::IncompatibleRig; return std::nullopt;
        }
        if (!validate(skeleton,bytes)) {
            if (error) *error=QuantizedError::InvalidPacket; return std::nullopt;
        }
        AdaptiveQuantizedClip result; result.m_header=h;
        result.m_packet.assign(bytes.begin(),bytes.end());
        for (usize joint=0;joint<h.joints;++joint) {
            const Channels c=get<Channels>(result.m_packet,sizeof(Header)+joint*sizeof(Channels));
            result.m_animatedChannels+=(c.translation.mode==2)+(c.rotation.mode==2)+
                (c.scale.mode==2);
        }
        if (!result.validateValues(skeleton)) {
            if (error) *error=QuantizedError::InvalidValue; return std::nullopt;
        }
        if (error) *error=QuantizedError::None;
        return result;
    }

    [[nodiscard]] f32 duration() const noexcept { return m_header.duration; }
    [[nodiscard]] u64 skeletonId() const noexcept { return m_header.rig; }
    [[nodiscard]] bool fallbackUsed() const noexcept { return m_reference.has_value(); }
    [[nodiscard]] QuantizedFallbackCause fallbackCause() const noexcept { return m_fallbackCause; }
    [[nodiscard]] usize fallbackChannels() const noexcept { return m_fallbackChannels; }
    [[nodiscard]] usize animatedChannels() const noexcept { return m_animatedChannels; }
    [[nodiscard]] usize encodedBytes() const noexcept {
        return m_reference?m_reference->encodedBytes():m_packet.size();
    }
    [[nodiscard]] usize metadataBytes() const noexcept {
        return m_reference?m_reference->metadataBytes():sizeof(Header)+
            static_cast<usize>(m_header.joints)*sizeof(Channels);
    }
    [[nodiscard]] usize allocatedBytes() const noexcept {
        return sizeof(*this)+m_packet.capacity()+
            (m_reference?m_reference->allocatedBytes()-sizeof(ReferenceCompressedClip):0);
    }
    [[nodiscard]] usize samplingTemporaryBytes() const noexcept { return 0; }
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return m_packet; }
    // M4B.2 decoder retained for numerical and performance comparison.
    [[nodiscard]] SampleError sampleReference(const Skeleton& skeleton,Pose& pose,f32 time,
                                              TimeMode mode) const noexcept {
        if (m_reference) return m_reference->sample(skeleton,pose,time,mode);
        pose.m_modelsValid=false; pose.m_localsValidated=false; pose.m_localsFailed=true;
        if (!intact() || skeleton.id()!=m_header.rig || pose.m_skeletonId!=m_header.rig ||
            pose.m_local.size()!=skeleton.size()) return SampleError::IncompatibleRig;
        if (!std::isfinite(time)) return SampleError::InvalidTime;
        const f32 t=mode==TimeMode::Clamp?std::clamp(time,0.0f,m_header.duration):
            loopTime(time,m_header.duration);
        for (usize joint=0;joint<skeleton.size();++joint) {
            const Channels c=get<Channels>(m_packet,sizeof(Header)+joint*sizeof(Channels));
            LocalTransform local=skeleton.bindLocals()[joint];
            if (c.translation.count) local.translation=sampleVec(c.translation,t);
            if (c.rotation.count) local.rotation=sampleQuat(c.rotation,t);
            if (c.scale.count) local.scale=sampleVec(c.scale,t);
            if (!Skeleton::valid(local)) return SampleError::InvalidResult;
            pose.m_local[joint]=local;
        }
        pose.m_localsValidated=true; pose.m_localsFailed=false;
        return SampleError::None;
    }
    [[nodiscard]] SampleError sample(const Skeleton& skeleton,Pose& pose,f32 time,
                                     TimeMode mode) const noexcept {
        return sampleReference(skeleton,pose,time,mode);
    }
    [[nodiscard]] SampleError sample(const Skeleton& skeleton,Pose& pose,f32 time,
                                     TimeMode mode,SamplingContext& context) const noexcept {
        return sampleFast(skeleton,pose,time,mode,&context);
    }
    [[nodiscard]] SampleError publish(const Skeleton& skeleton,Pose& candidate,Pose& visual,
                                      f32 time,TimeMode mode) const noexcept {
        if (m_reference) return m_reference->publish(skeleton,candidate,visual,time,mode);
        if (&candidate==&visual || candidate.m_skeletonId!=skeleton.id() ||
            visual.m_skeletonId!=skeleton.id() || visual.m_local.size()!=skeleton.size() ||
            visual.m_model.size()!=skeleton.size() || !visual.m_modelsValid)
            return SampleError::IncompatibleRig;
        const SampleError status=sample(skeleton,candidate,time,mode);
        if (status!=SampleError::None) return status;
        if (!candidate.evaluate(skeleton)) return SampleError::InvalidResult;
        std::copy(candidate.m_local.begin(),candidate.m_local.end(),visual.m_local.begin());
        std::copy(candidate.m_model.begin(),candidate.m_model.end(),visual.m_model.begin());
        visual.m_modelsValid=true; visual.m_localsValidated=true; visual.m_localsFailed=false;
        return SampleError::None;
    }
private:
    static constexpr u32 kMagic=0x32514d41; // AMQ2
    AdaptiveQuantizedClip()=default;
    inline static std::atomic<u64> s_nextAssetId{1};
    u64 m_assetId{s_nextAssetId.fetch_add(1,std::memory_order_relaxed)};
    Header m_header{};
    std::vector<std::byte> m_packet;
    std::optional<ReferenceCompressedClip> m_reference;
    usize m_fallbackChannels{},m_animatedChannels{};
    QuantizedFallbackCause m_fallbackCause{QuantizedFallbackCause::None};
    [[nodiscard]] bool intact() const noexcept {
        return m_header.magic==kMagic && m_packet.size()==metadataBytes()+m_header.payloadBytes;
    }
    template<class T> static void put(std::vector<std::byte>& p,usize at,const T& v) noexcept {
        std::memcpy(p.data()+at,&v,sizeof(T));
    }
    template<class T> [[nodiscard]] static T get(std::span<const std::byte> p,usize at) noexcept {
        T v; std::memcpy(&v,p.data()+at,sizeof(T)); return v;
    }
    template<class T> static void append(std::vector<std::byte>& p,const T& v) {
        const usize old=p.size(); p.resize(old+sizeof(T)); std::memcpy(p.data()+old,&v,sizeof(T));
    }
    [[nodiscard]] static f32 loopTime(f32 t,f32 duration) noexcept {
        t=std::fmod(t,duration); return t<0?t+duration:t;
    }
    [[nodiscard]] static u16 quantize(f32 v,f32 min,f32 max) noexcept {
        if (min==max) return 0;
        const double scaled=(static_cast<double>(v)-min)/(static_cast<double>(max)-min)*65535.0;
        return static_cast<u16>(std::clamp(std::round(scaled),0.0,65535.0));
    }
    [[nodiscard]] static f32 unpack(u16 q,f32 min,f32 max) noexcept {
        return static_cast<f32>(static_cast<double>(min)+
            static_cast<double>(q)/65535.0*(static_cast<double>(max)-min));
    }
    template<class Key> [[nodiscard]] static bool appendVec(std::vector<std::byte>& packet,
        usize payloadStart,const std::vector<Key>& keys,AnimationClip::Range range,Channel& c) {
        if (range.count>65535 || packet.size()>std::numeric_limits<u32>::max()) return false;
        c.offset=static_cast<u32>(packet.size()-payloadStart); c.count=static_cast<u16>(range.count);
        if (!range.count) return true;
        if (range.count==1) { c.mode=1; append(packet,keys[range.first].value); return true; }
        c.mode=2;
        math::Vec3 minimum=keys[range.first].value,maximum=minimum;
        for (usize i=0;i<range.count;++i) {
            const auto v=keys[range.first+i].value;
            minimum.x=std::min(minimum.x,v.x); minimum.y=std::min(minimum.y,v.y);
            minimum.z=std::min(minimum.z,v.z);
            maximum.x=std::max(maximum.x,v.x); maximum.y=std::max(maximum.y,v.y);
            maximum.z=std::max(maximum.z,v.z);
        }
        if (!std::isfinite(static_cast<double>(maximum.x)-minimum.x) ||
            !std::isfinite(static_cast<double>(maximum.y)-minimum.y) ||
            !std::isfinite(static_cast<double>(maximum.z)-minimum.z)) return false;
        append(packet,minimum); append(packet,maximum);
        for (usize i=0;i<range.count;++i) {
            const auto key=keys[range.first+i]; append(packet,key.time);
            append(packet,quantize(key.value.x,minimum.x,maximum.x));
            append(packet,quantize(key.value.y,minimum.y,maximum.y));
            append(packet,quantize(key.value.z,minimum.z,maximum.z));
        }
        return true;
    }
    [[nodiscard]] static bool appendQuat(std::vector<std::byte>& packet,usize payloadStart,
        const std::vector<QuatKey>& keys,AnimationClip::Range range,Channel& c) {
        if (range.count>65535 || packet.size()>std::numeric_limits<u32>::max()) return false;
        c.offset=static_cast<u32>(packet.size()-payloadStart); c.count=static_cast<u16>(range.count);
        if (!range.count) return true;
        if (range.count==1) { c.mode=1; append(packet,keys[range.first].value); return true; }
        c.mode=2;
        for (usize i=0;i<range.count;++i) {
            const auto key=keys[range.first+i];
            f32 v[4]{key.value.x,key.value.y,key.value.z,key.value.w};
            u8 biggest=0;
            for (u8 j=1;j<4;++j) if (std::fabs(v[j])>std::fabs(v[biggest])) biggest=j;
            if (v[biggest]<0) for (f32& component:v) component=-component;
            append(packet,key.time); append(packet,biggest);
            for (u8 j=0;j<4;++j) if (j!=biggest) {
                constexpr double root2=1.4142135623730951;
                const double scaled=std::round(std::clamp(static_cast<double>(v[j])*root2,
                    -1.0,1.0)*32767.0);
                append(packet,static_cast<i16>(scaled));
            }
        }
        return true;
    }
    [[nodiscard]] math::Vec3 valueVec(Channel c,usize key) const noexcept {
        const usize at=metadataBytes()+c.offset;
        if (c.mode==1) return get<math::Vec3>(m_packet,at);
        const auto lo=get<math::Vec3>(m_packet,at),hi=get<math::Vec3>(m_packet,at+12);
        const usize k=at+24+key*10+4;
        return {unpack(get<u16>(m_packet,k),lo.x,hi.x),
                unpack(get<u16>(m_packet,k+2),lo.y,hi.y),
                unpack(get<u16>(m_packet,k+4),lo.z,hi.z)};
    }
    [[nodiscard]] math::Quat valueQuat(Channel c,usize key) const noexcept {
        const usize at=metadataBytes()+c.offset;
        if (c.mode==1) return get<math::Quat>(m_packet,at);
        const usize k=at+key*11+4;
        const u8 omitted=get<u8>(m_packet,k);
        f32 v[4]{}; usize index=0; double sum=0;
        for (usize j=0;j<4;++j) if (j!=omitted) {
            v[j]=static_cast<f32>(static_cast<double>(get<i16>(m_packet,k+1+index*2)) /
                (32767.0*1.4142135623730951));
            sum+=static_cast<double>(v[j])*v[j]; ++index;
        }
        v[omitted]=static_cast<f32>(std::sqrt(std::max(0.0,1.0-sum)));
        return {v[0],v[1],v[2],v[3]};
    }
    [[nodiscard]] math::Vec3 sampleVec(Channel c,f32 time) const noexcept {
        if (c.mode==1) return valueVec(c,0);
        const usize at=metadataBytes()+c.offset+24;
        usize lo=0,hi=c.count;
        while (lo<hi) { const usize mid=lo+(hi-lo)/2;
            if (get<f32>(m_packet,at+mid*10)<=time) lo=mid+1; else hi=mid; }
        if (!lo) return valueVec(c,0);
        if (lo==c.count) return valueVec(c,c.count-1);
        const f32 a=get<f32>(m_packet,at+(lo-1)*10),b=get<f32>(m_packet,at+lo*10);
        const f32 alpha=(time-a)/(b-a);
        return valueVec(c,lo-1)*(1-alpha)+valueVec(c,lo)*alpha;
    }
    [[nodiscard]] math::Quat sampleQuat(Channel c,f32 time) const noexcept {
        if (c.mode==1) return valueQuat(c,0);
        const usize at=metadataBytes()+c.offset;
        usize lo=0,hi=c.count;
        while (lo<hi) { const usize mid=lo+(hi-lo)/2;
            if (get<f32>(m_packet,at+mid*11)<=time) lo=mid+1; else hi=mid; }
        if (!lo) return valueQuat(c,0);
        if (lo==c.count) return valueQuat(c,c.count-1);
        const f32 a=get<f32>(m_packet,at+(lo-1)*11),b=get<f32>(m_packet,at+lo*11);
        return math::Quat::slerp(valueQuat(c,lo-1),valueQuat(c,lo),(time-a)/(b-a));
    }
    [[nodiscard]] usize upperKey(Channel c,f32 time,bool rotation) const noexcept {
        const usize at=metadataBytes()+c.offset+(rotation?0:24);
        const usize width=rotation?11:10;
        usize lo=0,hi=c.count;
        while (lo<hi) { const usize mid=lo+(hi-lo)/2;
            if (get<f32>(m_packet,at+mid*width)<=time) lo=mid+1; else hi=mid; }
        return lo;
    }
    [[nodiscard]] f32 keyTime(Channel c,usize key,bool rotation) const noexcept {
        return get<f32>(m_packet,metadataBytes()+c.offset+(rotation?0:24)+
                         key*(rotation?11:10));
    }
    [[nodiscard]] math::Vec3 sampleVecFast(Channel c,f32 time,
                                            SamplingContext::Entry* cache) const noexcept {
        const usize at=metadataBytes()+c.offset;
        if (c.mode==1) return get<math::Vec3>(m_packet,at);
        if (!cache || !cache->ready || time<cache->firstTime || time>=cache->secondTime) {
            const usize upper=upperKey(c,time,false);
            const usize first=upper?std::min(upper-1,static_cast<usize>(c.count-1)):0;
            const usize second=std::min(first+1,static_cast<usize>(c.count-1));
            const auto v0=valueVec(c,first);
            const auto v1=second==first?v0:valueVec(c,second);
            const f32 t0=keyTime(c,first,false);
            const f32 t1=second==first?std::numeric_limits<f32>::infinity():
                keyTime(c,second,false);
            if (cache) { cache->firstValue={v0.x,v0.y,v0.z,0};
                cache->secondValue={v1.x,v1.y,v1.z,0};
                cache->firstTime=t0; cache->secondTime=t1;
                cache->ready=true; }
            if (!upper) return v0;
            if (second==first) return v0;
            return v0*(1-(time-t0)/(t1-t0))+v1*((time-t0)/(t1-t0));
        }
        const f32 alpha=(time-cache->firstTime)/(cache->secondTime-cache->firstTime);
        return {cache->firstValue.x*(1-alpha)+cache->secondValue.x*alpha,
                cache->firstValue.y*(1-alpha)+cache->secondValue.y*alpha,
                cache->firstValue.z*(1-alpha)+cache->secondValue.z*alpha};
    }
    [[nodiscard]] math::Quat sampleQuatFast(Channel c,f32 time,
                                             SamplingContext::Entry* cache) const noexcept {
        if (c.mode==1) return get<math::Quat>(m_packet,metadataBytes()+c.offset);
        if (!cache || !cache->ready || time<cache->firstTime || time>=cache->secondTime) {
            const usize upper=upperKey(c,time,true);
            const usize first=upper?std::min(upper-1,static_cast<usize>(c.count-1)):0;
            const usize second=std::min(first+1,static_cast<usize>(c.count-1));
            const auto q0=valueQuat(c,first);
            const auto q1=second==first?q0:valueQuat(c,second);
            const f32 t0=keyTime(c,first,true);
            const f32 t1=second==first?std::numeric_limits<f32>::infinity():
                keyTime(c,second,true);
            if (cache) { cache->firstValue=q0; cache->secondValue=q1;
                cache->firstTime=t0; cache->secondTime=t1;
                cache->ready=true; }
            if (!upper || second==first) return q0;
            return math::Quat::slerp(q0,q1,(time-t0)/(t1-t0));
        }
        return math::Quat::slerp(cache->firstValue,cache->secondValue,
            (time-cache->firstTime)/(cache->secondTime-cache->firstTime));
    }
    [[nodiscard]] SampleError sampleFast(const Skeleton& skeleton,Pose& pose,f32 time,
                                         TimeMode mode,SamplingContext* context) const noexcept {
        if (m_reference) return m_reference->sample(skeleton,pose,time,mode);
        if (!context) return sampleReference(skeleton,pose,time,mode);
        pose.m_modelsValid=false; pose.m_localsValidated=false; pose.m_localsFailed=true;
        if (!intact() || skeleton.id()!=m_header.rig || pose.m_skeletonId!=m_header.rig ||
            pose.m_local.size()!=skeleton.size()) return SampleError::IncompatibleRig;
        if (!std::isfinite(time)) return SampleError::InvalidTime;
        if ((context->m_asset!=m_assetId || context->m_rig!=m_header.rig ||
             context->m_channels.size()!=skeleton.size() ||
             context->m_entries.size()!=skeleton.size()*3) &&
            !context->rebind(*this))
            return SampleError::IncompatibleRig;
        const f32 t=mode==TimeMode::Clamp?std::clamp(time,0.0f,m_header.duration):
            loopTime(time,m_header.duration);
        const bool seek=context->m_hasLastTime &&
            std::fabs(t-context->m_lastTime)>m_header.duration*0.125f;
        context->m_lastTime=t; context->m_hasLastTime=true;
        // Widely separated seeks cannot reuse adjacent keys. Use the same scalar
        // decoder as the context-free path for this evaluation.
        if (seek) return sampleReference(skeleton,pose,time,mode);
        for (usize joint=0;joint<skeleton.size();++joint) {
            const Channels c=context->m_channels[joint];
            auto* cache=context->m_entries.data()+joint*3;
            LocalTransform local=skeleton.bindLocals()[joint];
            if (c.translation.count) local.translation=sampleVecFast(c.translation,t,cache);
            if (c.rotation.count) local.rotation=sampleQuatFast(c.rotation,t,cache+1);
            if (c.scale.count) local.scale=sampleVecFast(c.scale,t,cache+2);
            if (!Skeleton::valid(local)) {
                context->m_hasLastTime=false;
                for (auto& entry:context->m_entries) entry.ready=false;
                return SampleError::InvalidResult;
            }
            pose.m_local[joint]=local;
        }
        pose.m_localsValidated=true; pose.m_localsFailed=false;
        return SampleError::None;
    }
    [[nodiscard]] bool validateValues(const Skeleton& skeleton) const {
        std::vector<f32> times{0,m_header.duration};
        for (usize joint=0;joint<m_header.joints;++joint) {
            const Channels channels=get<Channels>(m_packet,sizeof(Header)+joint*sizeof(Channels));
            const Channel parts[3]{channels.translation,channels.rotation,channels.scale};
            for (usize component=0;component<3;++component) {
                const Channel c=parts[component];
                if (c.mode!=2) continue;
                const usize at=metadataBytes()+c.offset+(component==1?0:24);
                const usize width=component==1?11:10;
                for (usize key=0;key<c.count;++key) {
                    const f32 time=get<f32>(m_packet,at+key*width);
                    times.push_back(time);
                    if (key) {
                        const f32 previous=get<f32>(m_packet,at+(key-1)*width);
                        times.push_back(previous+(time-previous)*0.5f);
                    }
                }
                if (component==2) for (usize key=1;key<c.count;++key) {
                    const auto a=valueVec(c,key-1),b=valueVec(c,key);
                    if (std::signbit(a.x)!=std::signbit(b.x) ||
                        std::signbit(a.y)!=std::signbit(b.y) ||
                        std::signbit(a.z)!=std::signbit(b.z)) return false;
                }
            }
        }
        std::sort(times.begin(),times.end());
        times.erase(std::unique(times.begin(),times.end()),times.end());
        Pose pose(skeleton);
        for (f32 time:times)
            if (sample(skeleton,pose,time,TimeMode::Clamp)!=SampleError::None ||
                !pose.evaluate(skeleton)) return false;
        return true;
    }
    [[nodiscard]] static bool validate(const Skeleton& skeleton,std::span<const std::byte> p) noexcept {
        if (p.size()<sizeof(Header)) return false;
        const Header h=get<Header>(p,0);
        if (h.magic!=kMagic || h.version!=1 || h.reserved || !std::isfinite(h.duration) ||
            h.duration<=0 || h.rig!=skeleton.id() || h.joints!=skeleton.size() ||
            p.size()!=sizeof(Header)+static_cast<usize>(h.joints)*sizeof(Channels)+h.payloadBytes)
            return false;
        usize next=0;
        for (usize joint=0;joint<h.joints;++joint) {
            const Channels channels=get<Channels>(p,sizeof(Header)+joint*sizeof(Channels));
            const Channel parts[3]{channels.translation,channels.rotation,channels.scale};
            for (usize component=0;component<3;++component) {
                const Channel c=parts[component];
                if (c.reserved || c.offset!=next || c.mode>2 ||
                    (c.count==0)!=(c.mode==0) || (c.count==1)!=(c.mode==1) ||
                    (c.count>=2)!=(c.mode==2)) return false;
                const bool rotation=component==1;
                const usize length=c.mode==0?0:c.mode==1?(rotation?16:12):
                    (rotation?static_cast<usize>(c.count)*11:24+static_cast<usize>(c.count)*10);
                if (length>h.payloadBytes-next) return false;
                const usize at=sizeof(Header)+static_cast<usize>(h.joints)*sizeof(Channels)+next;
                if (c.mode==1) {
                    if (rotation) {
                        const auto q=get<math::Quat>(p,at);
                        const f32 len=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
                        if (!std::isfinite(len) || std::fabs(len-1)>2e-4f) return false;
                    } else {
                        const auto v=get<math::Vec3>(p,at);
                        if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
                    }
                } else if (c.mode==2) {
                    if (!rotation) {
                        const auto lo=get<math::Vec3>(p,at),hi=get<math::Vec3>(p,at+12);
                        if (!std::isfinite(lo.x) || !std::isfinite(lo.y) || !std::isfinite(lo.z) ||
                            !std::isfinite(hi.x) || !std::isfinite(hi.y) || !std::isfinite(hi.z) ||
                            lo.x>hi.x || lo.y>hi.y || lo.z>hi.z) return false;
                    }
                    f32 previous=-1;
                    for (usize key=0;key<c.count;++key) {
                        const usize atKey=at+(rotation?key*11:24+key*10);
                        const f32 t=get<f32>(p,atKey);
                        if (!std::isfinite(t) || t<0 || t>h.duration || t<=previous) return false;
                        previous=t;
                        if (rotation) {
                            if (get<u8>(p,atKey+4)>3) return false;
                            double sum=0;
                            for (usize k=0;k<3;++k) {
                                const i16 code=get<i16>(p,atKey+5+k*2);
                                if (code==std::numeric_limits<i16>::min()) return false;
                                const double v=static_cast<double>(code)/
                                    (32767.0*1.4142135623730951);
                                sum+=v*v;
                            }
                            if (sum>1.0001) return false;
                        }
                    }
                }
                next+=length;
            }
        }
        return next==h.payloadBytes;
    }
    [[nodiscard]] static std::optional<AdaptiveQuantizedClip> fallback(const Skeleton& skeleton,
        const AnimationClip& source,AdaptiveQuantizedClip& draft,QuantizedError* error,
        QuantizedFallbackCause cause) {
        auto reference=ReferenceCompressedClip::encode(skeleton,source);
        if (!reference) { if (error) *error=QuantizedError::InvalidValue; return std::nullopt; }
        draft.m_packet.clear(); draft.m_packet.shrink_to_fit();
        draft.m_reference=std::move(reference);
        draft.m_header.rig=skeleton.id(); draft.m_header.duration=source.duration();
        draft.m_animatedChannels=0;
        for (const auto& ranges:source.m_ranges)
            draft.m_animatedChannels+=(ranges.translation.count>1)+(ranges.rotation.count>1)+
                (ranges.scale.count>1);
        draft.m_fallbackChannels=draft.m_animatedChannels;
        draft.m_fallbackCause=cause;
        if (error) *error=QuantizedError::FallbackReference;
        return std::move(draft);
    }
};
} // namespace agi::motion
