#include "model_toolchain/animation_block.h"
#include "model_toolchain/binary.h"
#include "sequence_metadata.h"
#include <algorithm>
#include <stdexcept>
#include <unordered_set>
namespace model_toolchain {
AnimationBlock write_animation_block(const SmdDocument& bind,const std::vector<ModelDocument::Sequence>& clips,
    std::size_t fileOffset,std::size_t budget) {
    if(clips.empty()||clips.size()>256||fileOffset%4||fileOffset>0x7fffffffu)
        throw std::runtime_error("animation block outside profile");
    auto folded=[](std::string value){for(auto& c:value)if(c>='A'&&c<='Z')c+=32;return value;};
    auto layerIndex=[&](const std::string& name){std::size_t found=clips.size();for(std::size_t i=0;i<clips.size();++i)if(folded(clips[i].name)==folded(name)){if(found!=clips.size())throw std::runtime_error("ambiguous layer sequence");found=i;}if(found==clips.size())throw std::runtime_error("unknown layer sequence");return found;};
    // Reject cycles without traversing runtime animation data.
    std::vector<unsigned> state(clips.size());
    auto visit=[&](auto&& self,std::size_t i)->void{if(state[i]==1)throw std::runtime_error("cyclic sequence layers");if(state[i]==2)return;state[i]=1;for(const auto& name:clips[i].metadata.addLayers)self(self,layerIndex(name.name));state[i]=2;};
    for(std::size_t i=0;i<clips.size();++i)visit(visit,i);
    std::size_t retained=0;
    std::unordered_set<std::string> names;
    for(const auto& clip:clips) {
        if(clip.name.empty()||clip.name.size()>4096||clip.name.find('\0')!=std::string::npos||!names.insert(clip.name).second)
            throw std::runtime_error("animation name outside profile");
        if(!clip.weights.empty()&&clip.weights.size()!=bind.bones.size())throw std::runtime_error("sequence weight count differs");
        for(double weight:clip.weights)if(!std::isfinite(weight)||weight<0||weight>1)throw std::runtime_error("sequence weight outside [0,1]");
        retained=checked_add(retained,checked_multiply(clip.frames.size(),bind.bones.size()));
    }
    if(retained>1000000) throw std::runtime_error("animation block retained budget exceeded");
    AnimationBlock result; result.count=static_cast<std::uint32_t>(clips.size());
    for(const auto& clip:clips) {
        const auto encoded=encode_animation(bind,clip,budget);
        if(result.scales.empty()) result.scales=encoded.scales;
        else for(std::size_t b=0;b<result.scales.size();++b) for(std::size_t c=0;c<6;++c)
            result.scales[b][c]=std::max(result.scales[b][c],encoded.scales[b][c]);
    }
    BinaryWriter out(budget);
    out.reserve(checked_multiply(clips.size(),100));
    result.sequenceOffset=static_cast<std::uint32_t>(out.reserve(checked_multiply(clips.size(),212)));
    auto base=[&](std::size_t owner){
        const auto absolute=checked_add(fileOffset,owner);
        if(absolute>0x7fffffffu) throw std::runtime_error("animation block file offset overflow");
        out.patch_u32(owner,0u-static_cast<std::uint32_t>(absolute));
    };
    auto text=[&](std::size_t field,std::size_t owner,const std::string& value){
        const auto at=out.bytes().size();
        for(unsigned char c:value) out.u8(c);
        out.u8(0); out.patch_relative(field,owner,at);
    };
    for(std::size_t i=0;i<clips.size();++i) {
        const auto& clip=clips[i]; const auto a=i*100,s=result.sequenceOffset+i*212;
        validate_sequence_metadata(clip.metadata,clip.frames.size());
        base(a); base(s);
        text(a+4,a,clip.name); text(s+4,s,clip.name); text(s+8,s,clip.metadata.activity); out.align(4);
        // f32 cannot patch: materialize its explicit bytes through a tiny writer.
        BinaryWriter fps(4); fps.f32(clip.fps); out.patch_u32(a+8,read_u32(fps.bytes(),0));
        out.patch_u32(a+12,(clip.loop?1u:0u)|(clip.delta?4u:0u)|(clip.metadata.flags&32u)); out.patch_u32(a+16,static_cast<std::uint32_t>(clip.frames.size()));
        if(!clip.movements.empty()){
            if(clip.delta||clip.movements.size()>64)throw std::runtime_error("movement outside profile");
            out.patch_u32(a+20,clip.movements.size());const auto movementOffset=out.bytes().size();int previous=0;
            for(const auto& key:clip.movements){
                if(key.endFrame<=previous||std::size_t(key.endFrame)>=clip.frames.size()||!(key.flags&2496u)||(key.flags&~6592u)||!std::isfinite(key.angle)||key.v0<0||key.v1<0)throw std::runtime_error("invalid movement key");previous=key.endFrame;
                out.u32(key.endFrame);out.u32(key.flags);out.f32(key.v0);out.f32(key.v1);out.f32(key.angle);
                for(auto v:key.direction)out.f32(v);for(auto v:key.position)out.f32(v);
            }
            out.patch_relative(a+24,a,movementOffset);
        }
        const auto chain=out.bytes().size();
        const auto encoded=encode_animation_with_scales(bind,clip,result.scales,budget-out.bytes().size());
        for(auto c:encoded.chain) out.u8(c);
        out.patch_relative(a+56,a,chain); out.align(4);
        out.patch_u32(s+12,(clip.loop?1u:0u)|(clip.delta?4u:0u)|clip.metadata.flags); out.patch_u32(s+16,0xffffffffu);
        out.patch_u32(s+20,static_cast<std::uint32_t>(clip.metadata.activityWeight));
        if(!clip.metadata.events.empty()){
            out.patch_u32(s+24,clip.metadata.events.size());const auto events=out.reserve(clip.metadata.events.size()*80);out.patch_relative(s+28,s,events);
            for(std::size_t j=0;j<clip.metadata.events.size();++j){const auto& e=clip.metadata.events[j];const auto owner=events+j*80;
                BinaryWriter cycle(4);cycle.f32(clip.frames.size()==1?0:double(e.frame)/(clip.frames.size()-1));out.patch_u32(owner,read_u32(cycle.bytes(),0));
                if(e.name[0]>='0'&&e.name[0]<='9')out.patch_u32(owner+4,std::stoul(e.name));
                else{out.patch_u32(owner+8,0x400);text(owner+76,owner,e.name);}
                for(std::size_t k=0;k<e.options.size();++k)out.patch_u8(owner+12+k,e.options[k]);
            }out.align(4);
        }
        if(!clip.metadata.addLayers.empty()){
            out.patch_u32(s+148,clip.metadata.addLayers.size());const auto layers=out.bytes().size();out.reserve(clip.metadata.addLayers.size()*24);out.patch_relative(s+152,s,layers);
            for(std::size_t j=0;j<clip.metadata.addLayers.size();++j){
                const auto& layer=clip.metadata.addLayers[j];const auto row=layers+j*24;
                out.patch_u32(row,layerIndex(layer.name));out.patch_u32(row+4,layer.flags);
                for(std::size_t k=0;k<4;++k){BinaryWriter value(4);value.f32(!layer.pose.empty()?layer.range[k]:layer.conditional?layer.range[k]/double(clip.frames.size()-1):0);out.patch_u32(row+8+k*4,read_u32(value.bytes(),0));}
            }
        }
        out.patch_u32(s+120,clip.metadata.reverseTransition?1u:0u);
        out.patch_u32(s+56,1); const auto blend=out.bytes().size();
        out.u16(static_cast<std::uint16_t>(i)); out.patch_relative(s+60,s,blend); out.align(4);
        out.patch_u32(s+68,1); out.patch_u32(s+72,1);
        out.patch_u32(s+76,0xffffffffu); out.patch_u32(s+80,0xffffffffu);
        BinaryWriter last(4); last.f32(static_cast<double>(clip.frames.size()-1));
        out.patch_u32(s+132,read_u32(last.bytes(),0));
        // Reference default crossfade 0.2 seconds; not a frame count.
        BinaryWriter fadeIn(4),fadeOut(4);fadeIn.f32(clip.metadata.fadeIn);fadeOut.f32(clip.metadata.fadeOut);
        out.patch_u32(s+104,read_u32(fadeIn.bytes(),0)); out.patch_u32(s+108,read_u32(fadeOut.bytes(),0));
        const auto weights=out.bytes().size();
        for(std::size_t b=0;b<bind.bones.size();++b) out.f32((clip.metadata.flags&32u)?0:clip.weights.empty()?1:clip.weights[b]);
        out.patch_relative(s+156,s,weights);
    }
    if(checked_add(fileOffset,out.bytes().size())>0x7fffffffu) throw std::runtime_error("animation block file offset overflow");
    result.bytes=out.bytes(); return result;
}
}
