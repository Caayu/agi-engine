// Directed scalar component microprobe; per-call timing is diagnostic only.
#include "agi/motion/AdaptiveQuantizedClip.hpp"
#include "agi/math/Math.hpp"
#include <chrono>
#include <cstring>
#include <iostream>
#include <vector>

int main() {
    using namespace agi; using namespace agi::motion;
    using Clock=std::chrono::steady_clock;
    const auto skeleton=Skeleton::build(std::array<JointInput,1>{{{kNoParent,{}}}});
    if (!skeleton) return 1;
    std::vector<Vec3Key> translations,scales;
    std::vector<QuatKey> rotations;
    for (int i=0;i<30;++i) {
        const f32 t=static_cast<f32>(i)/29;
        translations.push_back({t,{0.01f*i,0.02f*i,0}});
        scales.push_back({t,{1+0.001f*i,1,1}});
        rotations.push_back({t,math::Quat::fromAxisAngle({0,1,0},0.01f*i)});
    }
    const std::array<JointTrackInput,1> tracks{{{0,translations,rotations,scales}}};
    const auto clip=AnimationClip::build(*skeleton,1,tracks);
    if (!clip) return 1;
    const auto quant=AdaptiveQuantizedClip::build(*skeleton,*clip);
    if (!quant || quant->fallbackUsed()) return 1;
    const auto packet=quant->bytes();
    AdaptiveQuantizedClip::Channels channels;
    std::memcpy(&channels,packet.data()+sizeof(AdaptiveQuantizedClip::Header),sizeof(channels));
    const usize meta=quant->metadataBytes();
    auto read16=[&](usize at) { u16 v; std::memcpy(&v,packet.data()+at,2); return v; };
    auto readFloat=[&](usize at) { f32 v; std::memcpy(&v,packet.data()+at,4); return v; };
    auto readVec=[&](usize at) { math::Vec3 v; std::memcpy(&v,packet.data()+at,12); return v; };
    constexpr int count=100000;
    double results[7]{}; double checksum=0;
    Pose pose(*skeleton);
    for (int stage=0;stage<7;++stage) {
        const auto start=Clock::now();
        for (int iteration=0;iteration<count;++iteration) {
            const f32 t=static_cast<f32>(iteration%997)/996;
            if (stage==0) {
                AdaptiveQuantizedClip::Channels c;
                std::memcpy(&c,packet.data()+sizeof(AdaptiveQuantizedClip::Header),sizeof(c));
                checksum+=c.rotation.count;
            } else if (stage==1) {
                usize lo=0,hi=channels.translation.count;
                const usize at=meta+channels.translation.offset+24;
                while (lo<hi) { const usize mid=lo+(hi-lo)/2;
                    if (readFloat(at+mid*10)<=t) lo=mid+1; else hi=mid; }
                checksum+=lo;
            } else if (stage==2 || stage==3) {
                const auto c=stage==2?channels.translation:channels.scale;
                const usize at=meta+c.offset;
                const auto min=readVec(at),max=readVec(at+12);
                const usize key=static_cast<usize>(iteration%30);
                const usize codes=at+24+key*10+4;
                checksum+=min.x+static_cast<double>(read16(codes))/65535*(max.x-min.x);
            } else if (stage==4) {
                const usize key=static_cast<usize>(iteration%30);
                const usize at=meta+channels.rotation.offset+key*11+4;
                const u8 omitted=static_cast<u8>(packet[at]);
                f32 v[4]{}; usize index=0; f32 squared=0;
                for (usize j=0;j<4;++j) if (j!=omitted) {
                    i16 code; std::memcpy(&code,packet.data()+at+1+index*2,2);
                    v[j]=static_cast<f32>(code)/(32767.0f*1.41421356f);
                    squared+=v[j]*v[j]; ++index;
                }
                v[omitted]=std::sqrt(std::max(0.0f,1-squared)); checksum+=v[omitted];
            } else if (stage==5) {
                const auto q=math::Quat::slerp(rotations[iteration%29].value,
                    rotations[(iteration%29)+1].value,t); checksum+=q.w;
            } else {
                auto local=pose.locals()[0]; local.translation={t,0,0};
                if (!Skeleton::valid(local) || !pose.setLocal(0,local)) return 1;
                checksum+=pose.locals()[0].translation.x;
            }
        }
        const auto end=Clock::now();
        results[stage]=std::chrono::duration<double,std::nano>(end-start).count()/count;
    }
    for (int stage=0;stage<7;++stage) std::cout << stage << ',' << results[stage] << '\n';
    std::cout << "checksum," << checksum << '\n';
}
