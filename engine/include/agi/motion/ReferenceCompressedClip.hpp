#pragma once

#include "agi/motion/AnimationClip.hpp"
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <optional>
#include <type_traits>
#include <vector>

namespace agi::motion {

enum class PackedClipError { None, UnsupportedPlatform, InvalidHeader, Truncated,
    IncompatibleRig, InvalidRange, InvalidKey, TooLarge };
enum class ChannelKind : u8 { Absent, Constant, Animated };

// Lossless native little-endian reference packet. In-process rig identity is
// deliberate: this is not a persistent or external interchange format.
class ReferenceCompressedClip {
public:
    ReferenceCompressedClip(const ReferenceCompressedClip&)=default;
    ReferenceCompressedClip(ReferenceCompressedClip&&) noexcept=default;
    ReferenceCompressedClip& operator=(const ReferenceCompressedClip&)=default;
    ReferenceCompressedClip& operator=(ReferenceCompressedClip&&) noexcept=default;
    struct Range { u32 first{},count{}; };
    struct Channels { Range translation,rotation,scale; };
    struct Header {
        u32 magic{},version{},joints{},vecCount{},quatCount{},scaleCount{};
        f32 duration{};
        u32 reserved{};
        u64 rig{};
    };
    static_assert(sizeof(Range)==8 && sizeof(Channels)==24 && sizeof(Header)==40);
    static_assert(sizeof(Vec3Key)==16 && sizeof(QuatKey)==20);

    [[nodiscard]] static std::optional<ReferenceCompressedClip> encode(
        const Skeleton& skeleton,const AnimationClip& original,
        PackedClipError* error=nullptr) {
        if constexpr (std::endian::native!=std::endian::little)
            return fail(error,PackedClipError::UnsupportedPlatform);
        if (original.m_skeletonId!=skeleton.id() || original.m_ranges.size()!=skeleton.size())
            return fail(error,PackedClipError::IncompatibleRig);
        if (skeleton.size()>std::numeric_limits<u32>::max()) return fail(error,PackedClipError::TooLarge);
        Header header{kMagic,1,static_cast<u32>(skeleton.size()),
            static_cast<u32>(original.m_vecKeys.size()),
            static_cast<u32>(original.m_quatKeys.size()),
            static_cast<u32>(original.m_scaleKeys.size()),original.m_duration,0,skeleton.id()};
        const auto bytes=packetBytes(header);
        if (!bytes) return fail(error,PackedClipError::TooLarge);
        std::vector<std::byte> packet(*bytes);
        put(packet,0,header);
        usize offset=sizeof(Header);
        for (const auto& ranges:original.m_ranges) {
            const Channels channels{{ranges.translation.first,ranges.translation.count},
                {ranges.rotation.first,ranges.rotation.count},{ranges.scale.first,ranges.scale.count}};
            put(packet,offset,channels); offset+=sizeof(Channels);
        }
        copyKeys(packet,offset,original.m_vecKeys); offset+=original.m_vecKeys.size()*sizeof(Vec3Key);
        copyKeys(packet,offset,original.m_quatKeys); offset+=original.m_quatKeys.size()*sizeof(QuatKey);
        copyKeys(packet,offset,original.m_scaleKeys);
        return read(skeleton,packet,error);
    }

    [[nodiscard]] static std::optional<ReferenceCompressedClip> read(
        const Skeleton& skeleton,std::span<const std::byte> packet,
        PackedClipError* error=nullptr) {
        if constexpr (std::endian::native!=std::endian::little)
            return fail(error,PackedClipError::UnsupportedPlatform);
        if (packet.size()<sizeof(Header)) return fail(error,PackedClipError::Truncated);
        const Header header=get<Header>(packet,0);
        if (header.magic!=kMagic || header.version!=1 || header.reserved!=0 ||
            !std::isfinite(header.duration) || header.duration<=0 || header.joints==0)
            return fail(error,PackedClipError::InvalidHeader);
        if (header.rig!=skeleton.id() || header.joints!=skeleton.size())
            return fail(error,PackedClipError::IncompatibleRig);
        const auto size=packetBytes(header);
        if (!size) return fail(error,PackedClipError::TooLarge);
        if (packet.size()!=*size) return fail(error,packet.size()<*size ?
            PackedClipError::Truncated : PackedClipError::InvalidHeader);
        const usize vecOffset=sizeof(Header)+static_cast<usize>(header.joints)*sizeof(Channels);
        const usize quatOffset=vecOffset+static_cast<usize>(header.vecCount)*sizeof(Vec3Key);
        const usize scaleOffset=quatOffset+static_cast<usize>(header.quatCount)*sizeof(QuatKey);
        std::array<std::vector<Range>,3> occupied;
        for (usize joint=0;joint<header.joints;++joint) {
            const Channels c=get<Channels>(packet,sizeof(Header)+joint*sizeof(Channels));
            if (!validRange(c.translation,header.vecCount) ||
                !validRange(c.rotation,header.quatCount) ||
                !validRange(c.scale,header.scaleCount)) return fail(error,PackedClipError::InvalidRange);
            if (!validKeys<Vec3Key>(packet,vecOffset,c.translation,header.duration,false) ||
                !validKeys<QuatKey>(packet,quatOffset,c.rotation,header.duration,false) ||
                !validKeys<Vec3Key>(packet,scaleOffset,c.scale,header.duration,true))
                return fail(error,PackedClipError::InvalidKey);
            if (c.translation.count) occupied[0].push_back(c.translation);
            if (c.rotation.count) occupied[1].push_back(c.rotation);
            if (c.scale.count) occupied[2].push_back(c.scale);
        }
        const u32 totals[3]{header.vecCount,header.quatCount,header.scaleCount};
        for (usize component=0;component<3;++component) {
            auto& ranges=occupied[component];
            std::sort(ranges.begin(),ranges.end(),[](Range a,Range b) { return a.first<b.first; });
            u32 next=0;
            for (Range range:ranges) {
                if (range.first!=next) return fail(error,PackedClipError::InvalidRange);
                next+=range.count;
            }
            if (next!=totals[component]) return fail(error,PackedClipError::InvalidRange);
        }
        ReferenceCompressedClip result;
        result.m_header=header;
        result.m_data.assign(packet.begin(),packet.end());
        if (error) *error=PackedClipError::None;
        return result;
    }

    [[nodiscard]] f32 duration() const noexcept { return m_header.duration; }
    [[nodiscard]] u64 skeletonId() const noexcept { return m_header.rig; }
    [[nodiscard]] usize encodedBytes() const noexcept { return m_data.size(); }
    [[nodiscard]] usize metadataBytes() const noexcept {
        return sizeof(Header)+static_cast<usize>(m_header.joints)*sizeof(Channels);
    }
    [[nodiscard]] usize allocatedBytes() const noexcept { return sizeof(*this)+m_data.capacity(); }
    [[nodiscard]] usize samplingTemporaryBytes() const noexcept { return 0; }
    [[nodiscard]] std::span<const std::byte> bytes() const noexcept { return m_data; }
    [[nodiscard]] ChannelKind channel(usize joint,usize component) const noexcept {
        if (!intact() || joint>=m_header.joints || component>=3) return ChannelKind::Absent;
        const Channels c=get<Channels>(m_data,sizeof(Header)+joint*sizeof(Channels));
        const u32 count=component==0?c.translation.count:component==1?c.rotation.count:c.scale.count;
        return count==0?ChannelKind::Absent:count==1?ChannelKind::Constant:ChannelKind::Animated;
    }

    [[nodiscard]] SampleError sample(const Skeleton& skeleton,Pose& pose,
                                     f32 time,TimeMode mode) const noexcept {
        pose.m_modelsValid=false; pose.m_localsValidated=false; pose.m_localsFailed=true;
        if (!intact()) return SampleError::InvalidResult;
        if (skeleton.id()!=m_header.rig || pose.m_skeletonId!=m_header.rig ||
            pose.m_local.size()!=m_header.joints) return SampleError::IncompatibleRig;
        if (!std::isfinite(time)) return SampleError::InvalidTime;
        const f32 t=mode==TimeMode::Clamp?std::clamp(time,0.0f,m_header.duration):
            loopTime(time,m_header.duration);
        const usize vecOffset=metadataBytes();
        const usize quatOffset=vecOffset+static_cast<usize>(m_header.vecCount)*sizeof(Vec3Key);
        const usize scaleOffset=quatOffset+static_cast<usize>(m_header.quatCount)*sizeof(QuatKey);
        for (usize i=0;i<m_header.joints;++i) {
            const Channels c=get<Channels>(m_data,sizeof(Header)+i*sizeof(Channels));
            LocalTransform local=skeleton.bindLocals()[i];
            if (c.translation.count) local.translation=sampleVec(m_data,vecOffset,c.translation,t);
            if (c.rotation.count) local.rotation=sampleQuat(m_data,quatOffset,c.rotation,t);
            if (c.scale.count) local.scale=sampleVec(m_data,scaleOffset,c.scale,t);
            if (!Skeleton::valid(local)) return SampleError::InvalidResult;
            pose.m_local[i]=local;
        }
        pose.m_localsValidated=true; pose.m_localsFailed=false;
        return SampleError::None;
    }

    // Transactional visual publication. A failed sample/evaluation only damages
    // the disposable candidate; the last evaluated visual remains untouched.
    [[nodiscard]] SampleError publish(const Skeleton& skeleton,Pose& candidate,
        Pose& visual,f32 time,TimeMode mode) const noexcept {
        if (&candidate==&visual || visual.m_skeletonId!=skeleton.id() ||
            candidate.m_skeletonId!=skeleton.id() || !visual.m_modelsValid ||
            visual.m_local.size()!=skeleton.size() || visual.m_model.size()!=skeleton.size())
            return SampleError::IncompatibleRig;
        const SampleError sampled=sample(skeleton,candidate,time,mode);
        if (sampled!=SampleError::None) return sampled;
        if (!candidate.evaluate(skeleton)) return SampleError::InvalidResult;
        std::copy(candidate.m_local.begin(),candidate.m_local.end(),visual.m_local.begin());
        std::copy(candidate.m_model.begin(),candidate.m_model.end(),visual.m_model.begin());
        visual.m_modelsValid=true; visual.m_localsValidated=true; visual.m_localsFailed=false;
        return SampleError::None;
    }

private:
    static constexpr u32 kMagic=0x31434d41; // AMC1
    ReferenceCompressedClip()=default;
    Header m_header{};
    std::vector<std::byte> m_data;
    [[nodiscard]] bool intact() const noexcept {
        const auto size=packetBytes(m_header);
        return m_header.magic==kMagic && size && m_data.size()==*size;
    }
    [[nodiscard]] static std::optional<ReferenceCompressedClip> fail(
        PackedClipError* error,PackedClipError reason) {
        if (error) *error=reason; return std::nullopt;
    }
    [[nodiscard]] static std::optional<usize> packetBytes(const Header& h) noexcept {
        usize size=sizeof(Header);
        const usize counts[4]{h.joints,h.vecCount,h.quatCount,h.scaleCount};
        const usize widths[4]{sizeof(Channels),sizeof(Vec3Key),sizeof(QuatKey),sizeof(Vec3Key)};
        for (usize i=0;i<4;++i) {
            if (counts[i]>(std::numeric_limits<usize>::max()-size)/widths[i])
                return std::nullopt;
            size+=counts[i]*widths[i];
        }
        return size;
    }
    template<class T> static void put(std::vector<std::byte>& dst,usize at,const T& value) noexcept {
        std::memcpy(dst.data()+at,&value,sizeof(T));
    }
    template<class T> [[nodiscard]] static T get(std::span<const std::byte> src,usize at) noexcept {
        T value; std::memcpy(&value,src.data()+at,sizeof(T)); return value;
    }
    template<class T> static void copyKeys(std::vector<std::byte>& dst,usize at,
                                           const std::vector<T>& keys) noexcept {
        if (!keys.empty()) std::memcpy(dst.data()+at,keys.data(),keys.size()*sizeof(T));
    }
    [[nodiscard]] static bool validRange(Range r,u32 size) noexcept {
        return r.first<=size && r.count<=size-r.first;
    }
    template<class Key> [[nodiscard]] static bool validKeys(std::span<const std::byte> packet,
        usize offset,Range range,f32 duration,bool scale) noexcept {
        f32 previous=-1;
        for (usize i=0;i<range.count;++i) {
            const Key key=get<Key>(packet,offset+(range.first+i)*sizeof(Key));
            if (!std::isfinite(key.time) || key.time<0 || key.time>duration || key.time<=previous)
                return false;
            previous=key.time;
            if constexpr (std::is_same_v<Key,Vec3Key>) {
                const auto& v=key.value;
                if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
                if (scale) {
                    const f32 det=v.x*v.y*v.z;
                    if (!std::isfinite(det) || std::fabs(det)<=1e-8f) return false;
                }
            } else {
                const auto& q=key.value;
                const f32 length=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
                if (!std::isfinite(length) || std::fabs(length-1.0f)>2e-4f) return false;
            }
        }
        return true;
    }
    [[nodiscard]] static f32 loopTime(f32 t,f32 duration) noexcept {
        t=std::fmod(t,duration); return t<0?t+duration:t;
    }
    template<class Key> [[nodiscard]] static usize upper(std::span<const std::byte> packet,
        usize offset,Range range,f32 time) noexcept {
        usize lo=0,hi=range.count;
        while (lo<hi) {
            const usize mid=lo+(hi-lo)/2;
            const Key key=get<Key>(packet,offset+(range.first+mid)*sizeof(Key));
            if (key.time<=time) lo=mid+1; else hi=mid;
        }
        return lo;
    }
    [[nodiscard]] static math::Vec3 sampleVec(std::span<const std::byte> p,usize offset,
                                              Range r,f32 t) noexcept {
        const usize next=upper<Vec3Key>(p,offset,r,t);
        if (next==0) return get<Vec3Key>(p,offset+r.first*sizeof(Vec3Key)).value;
        if (next==r.count) return get<Vec3Key>(p,offset+(r.first+r.count-1)*sizeof(Vec3Key)).value;
        const auto a=get<Vec3Key>(p,offset+(r.first+next-1)*sizeof(Vec3Key));
        const auto b=get<Vec3Key>(p,offset+(r.first+next)*sizeof(Vec3Key));
        const f32 alpha=(t-a.time)/(b.time-a.time);
        return a.value*(1-alpha)+b.value*alpha;
    }
    [[nodiscard]] static math::Quat sampleQuat(std::span<const std::byte> p,usize offset,
                                               Range r,f32 t) noexcept {
        const usize next=upper<QuatKey>(p,offset,r,t);
        if (next==0) return get<QuatKey>(p,offset+r.first*sizeof(QuatKey)).value;
        if (next==r.count) return get<QuatKey>(p,offset+(r.first+r.count-1)*sizeof(QuatKey)).value;
        const auto a=get<QuatKey>(p,offset+(r.first+next-1)*sizeof(QuatKey));
        const auto b=get<QuatKey>(p,offset+(r.first+next)*sizeof(QuatKey));
        return math::Quat::slerp(a.value,b.value,(t-a.time)/(b.time-a.time));
    }
};
} // namespace agi::motion
