#pragma once
#include "model_toolchain/frontend.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <cstring>
#include <sstream>
#include <iomanip>
#include <locale>
#include <limits>
#include <stdexcept>
namespace model_toolchain {
inline std::vector<HitboxSet> read_hitboxes(const std::vector<std::uint8_t>& mdl) {
    auto span=[&](std::size_t at,std::size_t n){if(at>mdl.size()||n>mdl.size()-at)throw std::runtime_error("hitbox span outside input");};
    auto u=[&](std::size_t at){return read_u32(mdl,at);};
    auto rel=[&](std::size_t at,std::size_t field){auto raw=u(field);auto p=std::int64_t(at)+(raw>=0x80000000u?std::int64_t(raw)-0x100000000ll:raw);if(p<0||std::uint64_t(p)>=mdl.size())throw std::runtime_error("hitbox relative outside input");return std::size_t(p);};
    auto text=[&](std::size_t at){std::string s;for(unsigned i=0;i<=4096;++i){span(at,1);auto c=mdl[at++];if(!c)return s;if(c<32||c==127||c=='"'||c=='\\')throw std::runtime_error("hitbox name outside QC syntax");s+=char(c);}throw std::runtime_error("hitbox name budget exceeded");};
    const auto count=u(172),base=u(176),bones=u(156),boneBase=u(160);
    if(count>32||bones>128)throw std::runtime_error("hitbox table budget exceeded");
    span(base,count*12);span(boneBase,bones*216);
    std::vector<HitboxSet> sets;
    for(unsigned s=0;s<count;++s){auto at=base+s*12;HitboxSet set{text(rel(at,at)),{}};auto n=u(at+4);
        if(n>128)throw std::runtime_error("hitbox count budget exceeded");
        if(n){auto boxes=rel(at,at+8);span(boxes,n*68);
        for(unsigned i=0;i<n;++i){auto box=boxes+i*68;auto b=u(box);if(b>=bones)throw std::runtime_error("hitbox bone outside table");
            for(std::size_t ancestor=b,steps=0;ancestor!=0xffffffffu;){
                if(ancestor>=bones||++steps>bones)throw std::runtime_error("hitbox ancestor outside hierarchy");
                auto owner=boneBase+ancestor*216;
                if(!(u(owner+160)&0x100u))throw std::runtime_error("hitbox bone usage flag missing");
                ancestor=u(owner+4);
            }
            Hitbox value;value.group=static_cast<std::int32_t>(u(box+4));value.bone=text(rel(boneBase+b*216,boneBase+b*216));
            for(unsigned k=0;k<6;++k){auto bits=u(box+8+k*4);float v;std::memcpy(&v,&bits,4);if(!std::isfinite(v))throw std::runtime_error("hitbox nonfinite bounds");value.bounds[k]=v;}
            for(unsigned k=0;k<3;++k)if(value.bounds[k]>value.bounds[k+3])throw std::runtime_error("inverted hitbox bounds");
            if(u(box+32))value.name=text(rel(box,box+32));
            for(unsigned k=0;k<8;++k)if(u(box+36+k*4))throw std::runtime_error("unsupported hitbox extension");
            set.boxes.push_back(std::move(value));}}
        if(set.name.empty())throw std::runtime_error("empty hitbox set name");
        sets.push_back(std::move(set));}
    return sets;
}
template<class Append> void emit_hitbox_qc(const std::vector<std::uint8_t>& mdl,Append append) {
    for(const auto& set:read_hitboxes(mdl)){
        append("$hboxset \""+set.name+"\"\n");
        for(const auto& box:set.boxes){
            std::ostringstream out;out.imbue(std::locale::classic());out<<std::setprecision(17);
            out<<"$hbox "<<box.group<<" \""<<box.bone<<"\"";
            for(auto v:box.bounds)out<<' '<<v;
            if(!box.name.empty())out<<" \""<<box.name<<'"';out<<'\n';append(out.str());
        }
    }
}
inline void write_hitboxes(std::vector<std::uint8_t>& mdl,const std::vector<HitboxSet>& sets,std::size_t budget) {
    if(sets.empty())return;
    if(sets.size()>32)throw std::runtime_error("hitbox set budget exceeded");
    auto patch=[&](std::size_t at,std::uint32_t v){for(unsigned k=0;k<4;++k)mdl.at(at+k)=v>>(k*8);};
    const auto offset=mdl.size();const auto boneBase=read_u32(mdl,160),bones=read_u32(mdl,156);
    if(offset>budget)throw std::runtime_error("hitbox output budget exceeded");
    BinaryWriter out(budget-offset);out.reserve(sets.size()*12);
    auto text=[&](std::size_t owner,std::size_t field,const std::string& s){if(s.size()>4096)throw std::runtime_error("hitbox name budget exceeded");for(unsigned char c:s)if(c<32||c==127||c=='"'||c=='\\')throw std::runtime_error("hitbox name outside QC syntax");auto at=out.bytes().size();for(unsigned char c:s)out.u8(c);out.u8(0);out.patch_relative(field,owner,at);};
    auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
    for(std::size_t s=0;s<sets.size();++s){auto at=s*12;const auto& set=sets[s];if(set.name.empty()||set.boxes.size()>128)throw std::runtime_error("invalid hitbox set");
        text(at,at,set.name);out.align(4);out.patch_u32(at+4,set.boxes.size());
        if(set.boxes.empty())continue;
        auto boxes=out.reserve(set.boxes.size()*68);out.patch_relative(at+8,at,boxes);
        for(std::size_t i=0;i<set.boxes.size();++i){const auto& value=set.boxes[i];std::size_t bone=bones;
            for(std::size_t b=0;b<bones;++b){auto owner=boneBase+b*216,pos=owner+read_u32(mdl,owner);std::string name;while(pos<mdl.size()&&mdl[pos])name+=char(mdl[pos++]);if(fold(name)==fold(value.bone)){bone=b;break;}}
            if(bone==bones)throw std::runtime_error("hitbox bone not found");
            auto box=boxes+i*68;out.patch_u32(box,bone);out.patch_u32(box+4,static_cast<std::uint32_t>(value.group));
            for(unsigned k=0;k<6;++k){auto v=value.bounds[k];if(!std::isfinite(v)||std::abs(v)>std::numeric_limits<float>::max())throw std::runtime_error("hitbox outside binary32 range");BinaryWriter f(4);f.f32(v);out.patch_u32(box+8+k*4,read_u32(f.bytes(),0));}
            for(unsigned k=0;k<3;++k)if(value.bounds[k]>value.bounds[k+3])throw std::runtime_error("inverted hitbox bounds");
            if(!value.name.empty())text(box,box+32,value.name);
            for(std::size_t b=bone,steps=0;b<bones;){if(++steps>bones)throw std::runtime_error("hitbox bone cycle");auto owner=boneBase+b*216;patch(owner+160,read_u32(mdl,owner+160)|0x100u);b=read_u32(mdl,owner+4);}
        }}
    out.align(4);mdl.insert(mdl.end(),out.bytes().begin(),out.bytes().end());patch(172,sets.size());patch(176,offset);patch(76,mdl.size());
}
}
