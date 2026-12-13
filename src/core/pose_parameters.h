#pragma once
#include "sequence_metadata.h"
#include <set>
namespace model_toolchain {
inline void validate_pose_parameters(const std::vector<PoseParameter>& poses){
    if(poses.size()>24)throw std::runtime_error("pose parameter count budget");
    std::set<std::string> names;
    for(const auto& pose:poses){sequence_text(pose.name,4096,false);auto name=pose.name;for(auto& c:name)if(c>='A'&&c<='Z')c+=32;
        if(!names.insert(name).second||!std::isfinite(pose.start)||!std::isfinite(pose.end)||!std::isfinite(pose.loop)||pose.start>pose.end||(pose.looping?pose.loop<=0:pose.loop!=0))throw std::runtime_error("invalid pose parameter");
    }
}
inline std::vector<PoseParameter> read_pose_parameters(const std::vector<std::uint8_t>& bytes){
    const auto count=read_u32(bytes,300),base=read_u32(bytes,304);if(count>24||(!count&&base))throw std::runtime_error("pose parameter count or empty offset");
    if(count&&(base>bytes.size()||count>(bytes.size()-base)/20))throw std::runtime_error("pose parameter span");
    auto scalar=[&](std::size_t at){const auto bits=read_u32(bytes,at);float value;std::memcpy(&value,&bits,4);return double(value);};
    std::vector<PoseParameter> poses;
    for(std::size_t i=0;i<count;++i){const auto at=base+i*20;const auto target=std::int64_t(at)+std::int32_t(read_u32(bytes,at));if(target<0||std::uint64_t(target)>=bytes.size())throw std::runtime_error("pose parameter name offset");std::string name;bool terminated=false;
        for(std::size_t j=target;j<bytes.size()&&name.size()<=4096;++j){if(!bytes[j]){terminated=true;break;}name+=char(bytes[j]);}if(!terminated)throw std::runtime_error("pose parameter name span");
        const auto flags=read_u32(bytes,at+4);if(flags>1)throw std::runtime_error("pose parameter flags");poses.push_back({name,scalar(at+8),scalar(at+12),scalar(at+16),bool(flags)});
    }validate_pose_parameters(poses);return poses;
}
inline void write_pose_parameters(std::vector<std::uint8_t>& bytes,const std::vector<PoseParameter>& poses,std::size_t budget){
    validate_pose_parameters(poses);if(poses.empty())return;if(bytes.size()>budget)throw std::runtime_error("pose parameter byte budget");
    const auto base=bytes.size();BinaryWriter out(budget-base);out.reserve(poses.size()*20);
    for(std::size_t i=0;i<poses.size();++i){const auto at=i*20;const auto& pose=poses[i];const auto text=out.bytes().size();for(unsigned char c:pose.name)out.u8(c);out.u8(0);out.patch_relative(at,at,text);out.patch_u32(at+4,pose.looping);
        for(auto field:{std::pair<std::size_t,double>{8,pose.start},{12,pose.end},{16,pose.loop}}){BinaryWriter scalar(4);scalar.f32(field.second);out.patch_u32(at+field.first,read_u32(scalar.bytes(),0));}
    }out.align(4);bytes.insert(bytes.end(),out.bytes().begin(),out.bytes().end());auto patch=[&](std::size_t at,std::uint32_t value){for(unsigned i=0;i<4;++i)bytes.at(at+i)=std::uint8_t(value>>(8*i));};patch(300,poses.size());patch(304,base);patch(76,bytes.size());
}
}
