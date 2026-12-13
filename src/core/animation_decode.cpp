#include "model_toolchain/animation_decode.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <algorithm>
#include <stdexcept>
namespace model_toolchain {
ModelDocument::Sequence decode_animation(const SmdDocument& bind,const EncodedAnimation& encoded,
    const std::string& name,double fps,bool loop) {
    prepare_bind_pose(bind);
    const auto count=bind.bones.size(),frames=encoded.frameCount;
    if(!frames||frames>5000||checked_multiply(count,frames)>1000000||encoded.scales.size()!=count||
       !std::isfinite(fps)||fps<=0||fps>1000||name.empty()||name.size()>4096||name.find('\0')!=std::string::npos)
        throw std::runtime_error("decoded animation outside profile");
    for(const auto& scales:encoded.scales) for(double s:scales)
        if(!std::isfinite(s)||s<=0||static_cast<double>(static_cast<float>(s))!=s)
            throw std::runtime_error("decoded animation scale invalid");
    ModelDocument::Sequence result; result.name=name; result.fps=fps; result.loop=loop; result.bones=bind.bones;result.delta=encoded.delta;
    result.frames.reserve(frames);
    for(std::size_t f=0;f<frames;++f) {
        auto frame=bind.skeleton[0]; frame.time=static_cast<int>(f);
        for(auto& p:frame.poses) for(double* v:{&p.x,&p.y,&p.z,&p.rx,&p.ry,&p.rz}) *v=encoded.delta?0:static_cast<float>(*v);
        result.frames.push_back(std::move(frame));
    }
    const auto& bytes=encoded.chain;
    auto byte=[&](std::size_t at){if(at>=bytes.size())throw std::runtime_error("decoded animation truncated");return bytes[at];};
    auto shortValue=[&](std::size_t at){return unsigned(byte(at))|(unsigned(byte(checked_add(at,1)))<<8);};
    std::size_t owner=0;
    for(std::size_t b=0;b<count;++b) {
        if(byte(owner)!=b||byte(owner+1)!=(encoded.delta?28:12)) throw std::runtime_error("decoded animation chain differs");
        std::size_t cursor=checked_add(owner,16);
        for(std::size_t c=0;c<6;++c) {
            const auto table=owner+4+(c<3?6:0);
            const auto offset=shortValue(table+(c%3)*2);
            if(!offset||offset>32767||checked_add(table,offset)!=cursor)
                throw std::runtime_error("decoded animation channel layout differs");
            std::size_t f=0;
            while(f<frames) {
                const auto valid=byte(cursor),total=byte(cursor+1);
                if(!valid||valid>total||!total||total>frames-f||(valid==1&&total==1&&frames-f!=1)) throw std::runtime_error("decoded animation RLE invalid");
                const auto end=checked_add(cursor,checked_add(2,checked_multiply(valid,2)));
                if(end>bytes.size()) throw std::runtime_error("decoded animation RLE truncated");
                for(std::size_t k=0;k<total;++k) {
                    const auto raw=shortValue(cursor+2+2*std::min<std::size_t>(k,valid-1));
                    const int sample=raw>=32768?int(raw)-65536:int(raw);
                    auto& p=result.frames[f+k].poses[b];
                    const std::array<double*,6> dest{&p.x,&p.y,&p.z,&p.rx,&p.ry,&p.rz};
                    // Match runtime binary32 multiply then add, avoiding contraction.
                    volatile float delta=static_cast<float>(sample)*static_cast<float>(encoded.scales[b][c]);
                    const float value=static_cast<float>(*dest[c])+delta;
                    if(!std::isfinite(value)) throw std::runtime_error("decoded animation value invalid");
                    *dest[c]=value;
                }
                f+=total;cursor=end;
            }
        }
        const auto next=shortValue(owner+2);
        if((b+1<count&&(next>32767||!next||checked_add(owner,next)!=cursor))||
           (b+1==count&&next)) throw std::runtime_error("decoded animation next differs");
        owner=cursor;
    }
    if(owner!=bytes.size()) throw std::runtime_error("decoded animation trailing data");
    return result;
}
}
