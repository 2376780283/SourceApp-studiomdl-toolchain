#include "model_toolchain/animation.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/bind_pose.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace model_toolchain {
EncodedAnimation encode_animation_with_scales(const SmdDocument& bind,const ModelDocument::Sequence& clip,
    const std::vector<std::array<double,6>>& shared,std::size_t budget) {
    prepare_bind_pose(bind);
    const auto bones=bind.bones.size(),frames=clip.frames.size();
    if(!frames||frames>5000||checked_multiply(frames,bones)>1000000||clip.bones.size()!=bones||
       !std::isfinite(clip.fps)||clip.fps<=0||clip.fps>1000) throw std::runtime_error("animation outside profile");
    for(std::size_t b=0;b<bones;++b)
        if(clip.bones[b].id!=int(b)||clip.bones[b].parent!=bind.bones[b].parent||clip.bones[b].name!=bind.bones[b].name)
            throw std::runtime_error("animation hierarchy differs");
    std::vector<std::array<double,6>> base(bones);
    for(std::size_t b=0;b<bones;++b) {
        const auto& p=bind.skeleton[0].poses[b]; base[b]={p.x,p.y,p.z,p.rx,p.ry,p.rz};
        for(auto& v:base[b]) v=clip.delta?0:static_cast<float>(v);
    }
    EncodedAnimation result; result.scales.resize(bones); result.frameCount=frames;result.delta=clip.delta;
    for(std::size_t f=0;f<frames;++f) {
        if(clip.frames[f].time!=int(f)||clip.frames[f].poses.size()!=bones) throw std::runtime_error("animation frames not dense");
        for(std::size_t b=0;b<bones;++b) {
            const auto& p=clip.frames[f].poses[b];
            if(p.bone!=int(b)) throw std::runtime_error("animation poses not canonical");
            const std::array<double,6> values{p.x,p.y,p.z,p.rx,p.ry,p.rz};
            for(std::size_t c=0;c<6;++c) {
                if(!std::isfinite(values[c])||std::abs(values[c])>std::numeric_limits<float>::max()) throw std::runtime_error("animation value invalid");
                result.scales[b][c]=std::max(result.scales[b][c],std::abs(values[c]-base[b][c]));
            }
        }
    }
    for(auto& scales:result.scales) for(auto& s:scales) {
        s=static_cast<float>(s/32767.0);
        if(!std::isfinite(s)) throw std::runtime_error("animation scale invalid");
        if(s==0) s=1.0f/32767;
    }
    if(!shared.empty()) {
        if(shared.size()!=bones) throw std::runtime_error("animation scales count differs");
        for(const auto& scales:shared) for(double s:scales)
            if(!std::isfinite(s)||s<=0||static_cast<double>(static_cast<float>(s))!=s)
                throw std::runtime_error("animation shared scale invalid");
        result.scales=shared;
    }
    BinaryWriter out(budget);
    for(std::size_t b=0;b<bones;++b) {
        const auto owner=out.reserve(16); out.patch_u8(owner,static_cast<std::uint8_t>(b)); out.patch_u8(owner+1,clip.delta?28:12);
        for(std::size_t c=0;c<6;++c) {
            const auto table=owner+4+(c<3?6:0); // runtime stores rotation table before position
            const auto relative=out.bytes().size()-table;
            if(relative>32767) throw std::runtime_error("animation channel offset exceeds int16");
            // Little-endian signed short, positive displacement.
            out.patch_u8(table+(c%3)*2,static_cast<std::uint8_t>(relative));
            out.patch_u8(table+(c%3)*2+1,static_cast<std::uint8_t>(relative>>8));
            for(std::size_t f=0;f<frames;) {
                const auto n=std::min<std::size_t>(255,frames-f); out.u8(static_cast<std::uint8_t>(n)); out.u8(static_cast<std::uint8_t>(n));
                for(std::size_t k=0;k<n;++k) {
                    const auto& p=clip.frames[f+k].poses[b];
                    const std::array<double,6> v{p.x,p.y,p.z,p.rx,p.ry,p.rz};
                    const auto sample=std::round((v[c]-base[b][c])/result.scales[b][c]);
                    if(!std::isfinite(sample)||sample< -32767||sample>32767)
                        throw std::runtime_error("animation sample exceeds shared scale");
                    out.u16(static_cast<std::uint16_t>(static_cast<std::int16_t>(sample)));
                }
                f+=n;
            }
        }
        if(b+1<bones) {
            const auto next=out.bytes().size()-owner;
            if(next>32767) throw std::runtime_error("animation bone span exceeds int16");
            out.patch_u8(owner+2,static_cast<std::uint8_t>(next)); out.patch_u8(owner+3,static_cast<std::uint8_t>(next>>8));
        }
    }
    result.chain=out.bytes(); return result;
}
EncodedAnimation encode_animation(const SmdDocument& bind,const ModelDocument::Sequence& clip,std::size_t budget) {
    return encode_animation_with_scales(bind,clip,{},budget);
}
}
