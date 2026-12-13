#pragma once
#include "model_toolchain/frontend.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <cstring>
#include <iomanip>
#include <locale>
#include <sstream>
#include <set>
#include <stdexcept>
namespace model_toolchain {
inline std::string attachment_fold(std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;}
inline void validate_attachment(const Attachment& a){
    for(const auto& s:{a.name,a.bone}){if(s.empty()||s.size()>4096)throw std::runtime_error("attachment name budget");for(unsigned char c:s)if(c<32||c==127||c=='"'||c=='\\')throw std::runtime_error("attachment name outside QC syntax");}
    if(a.flags&~0x10000u)throw std::runtime_error("unsupported attachment flags");
    for(auto v:a.local)if(!std::isfinite(v)||std::abs(v)>std::numeric_limits<float>::max())throw std::runtime_error("attachment outside binary32 range");
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j){double dot=0;for(unsigned r=0;r<3;++r)dot+=a.local[r*4+i]*a.local[r*4+j];if(std::abs(dot-(i==j?1:0))>1e-5)throw std::runtime_error("attachment rotation not orthonormal");}
    const auto& m=a.local;double det=m[0]*(m[5]*m[10]-m[6]*m[9])-m[1]*(m[4]*m[10]-m[6]*m[8])+m[2]*(m[4]*m[9]-m[5]*m[8]);if(std::abs(det-1)>1e-5)throw std::runtime_error("attachment reflection unsupported");
}
inline std::vector<Attachment> read_attachments(const std::vector<std::uint8_t>& mdl){
    auto u=[&](std::size_t at){return read_u32(mdl,at);};
    auto span=[&](std::size_t at,std::size_t n){if(at>mdl.size()||n>mdl.size()-at)throw std::runtime_error("attachment span outside input");};
    auto text=[&](std::size_t owner,std::size_t field){auto raw=u(field);auto at=std::int64_t(owner)+std::int32_t(raw);if(at<0||std::uint64_t(at)>=mdl.size())throw std::runtime_error("attachment string outside input");std::string s;for(unsigned i=0;i<=4096;++i){span(at,1);auto c=mdl[at++];if(!c)return s;s+=char(c);}throw std::runtime_error("attachment name budget");};
    auto count=u(240),base=u(244),bones=u(156),boneBase=u(160);if(count>128||bones>128)throw std::runtime_error("attachment table budget");span(boneBase,bones*216);if(count)span(base,count*92);
    std::vector<Attachment> result;std::set<std::string> names;
    for(unsigned i=0;i<count;++i){auto at=std::size_t(base)+i*92;auto b=u(at+8);if(b>=bones)throw std::runtime_error("attachment bone outside table");Attachment a;a.name=text(at,at);a.bone=text(boneBase+b*216,boneBase+b*216);a.flags=u(at+4);
        for(unsigned k=0;k<12;++k){auto bits=u(at+12+k*4);float v;std::memcpy(&v,&bits,4);a.local[k]=v;}
        for(unsigned k=0;k<8;++k)if(u(at+60+k*4))throw std::runtime_error("unsupported attachment extension");
        for(unsigned steps=0;b!=0xffffffffu;){if(b>=bones||++steps>bones)throw std::runtime_error("attachment ancestor outside hierarchy");auto owner=boneBase+b*216;if(!(u(owner+160)&0x200u))throw std::runtime_error("attachment usage flag missing");b=u(owner+4);}
        validate_attachment(a);if(!names.insert(attachment_fold(a.name)).second)throw std::runtime_error("duplicate attachment name");result.push_back(std::move(a));
    }return result;
}
template<class Append> void emit_attachment_qc(const std::vector<std::uint8_t>& mdl,Append append){
    for(const auto& a:read_attachments(mdl)){
        std::ostringstream line;line.imbue(std::locale::classic());line<<std::setprecision(17)<<"$attachment \""<<a.name<<"\" \""<<a.bone<<"\"";
        for(unsigned r=0;r<3;++r)line<<' '<<a.local[r*4+3];
        line<<" x_and_z_axes";for(auto c:{0u,2u})for(unsigned r=0;r<3;++r)line<<' '<<a.local[r*4+c];
        if(a.flags)line<<" world_align";line<<'\n';append(line.str());
    }
}
inline void write_attachments(std::vector<std::uint8_t>& mdl,const std::vector<Attachment>& attachments,std::size_t budget){
    if(attachments.empty())return;if(attachments.size()>128||mdl.size()>budget)throw std::runtime_error("attachment output budget");
    auto patch=[&](std::size_t at,std::uint32_t v){for(unsigned k=0;k<4;++k)mdl.at(at+k)=v>>(8*k);};
    const auto base=mdl.size();auto bones=read_u32(mdl,156),boneBase=read_u32(mdl,160);BinaryWriter out(budget-base);out.reserve(attachments.size()*92);std::set<std::string> names;
    for(std::size_t i=0;i<attachments.size();++i){const auto& a=attachments[i];if(a.absolute)throw std::runtime_error("unresolved absolute attachment");validate_attachment(a);if(!names.insert(attachment_fold(a.name)).second)throw std::runtime_error("duplicate attachment name");
        auto at=i*92;std::size_t bone=bones;
        for(unsigned b=0;b<bones;++b){auto owner=boneBase+b*216,pos=owner+read_u32(mdl,owner);std::string name;while(pos<mdl.size()&&mdl[pos])name+=char(mdl[pos++]);if(attachment_fold(name)==attachment_fold(a.bone)){if(bone!=bones)throw std::runtime_error("ambiguous attachment bone");bone=b;}}
        if(bone==bones)throw std::runtime_error("attachment bone not found");
        out.patch_u32(at+4,a.flags);out.patch_u32(at+8,bone);
        for(unsigned k=0;k<12;++k){BinaryWriter f(4);f.f32(a.local[k]);out.patch_u32(at+12+k*4,read_u32(f.bytes(),0));}
        auto str=out.bytes().size();for(unsigned char c:a.name)out.u8(c);out.u8(0);out.patch_relative(at,at,str);
        for(std::size_t b=bone,steps=0;b!=0xffffffffu;){if(b>=bones||++steps>bones)throw std::runtime_error("attachment ancestor outside hierarchy");auto owner=boneBase+b*216;patch(owner+160,read_u32(mdl,owner+160)|0x200u);b=read_u32(mdl,owner+4);}
    }
    out.align(4);mdl.insert(mdl.end(),out.bytes().begin(),out.bytes().end());patch(240,attachments.size());patch(244,base);patch(76,mdl.size());
}
}
