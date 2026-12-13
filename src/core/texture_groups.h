#pragma once
#include "model_toolchain/binary.h"
#include "model_toolchain/frontend.h"
#include <map>
#include <stdexcept>
namespace model_toolchain {
// Explicit-path identity only: no material filesystem or basename fallback.
inline std::string skin_material_identity(std::string name) {
    if(name.empty()||name.size()>4096||name.find('\0')!=std::string::npos)throw std::runtime_error("invalid texturegroup material");
    for(auto& c:name){if(c=='\\')c='/';if(c>='A'&&c<='Z')c+=32;}
    const auto slash=name.find_last_of('/'),dot=name.find_last_of('.');
    if(dot!=std::string::npos&&(slash==std::string::npos||dot>slash))name.resize(dot);
    if(name.empty())throw std::runtime_error("empty texturegroup material identity");
    return name;
}
inline void write_texture_groups(std::vector<std::uint8_t>& mdl,const std::vector<TextureGroup>& groups,std::size_t budget) {
    if(groups.empty())return;
    if(groups.size()!=1)throw std::runtime_error("only one texturegroup is supported");
    const auto& families=groups.front().families;
    if(families.empty()||families.size()>256||families.front().empty())throw std::runtime_error("texturegroup family budget exceeded");
    const auto width=families.front().size();
    if(checked_multiply(width,families.size())>65536)throw std::runtime_error("texturegroup entry budget exceeded");
    std::vector<std::string> names;std::map<std::string,std::size_t> ids;
    auto add=[&](const std::string& name){
        const auto identity=skin_material_identity(name);const auto found=ids.find(identity);
        if(found!=ids.end())return found->second;
        if(names.size()>=32768)throw std::runtime_error("texturegroup material budget exceeded");
        const auto id=names.size();ids.emplace(identity,id);auto stored=name;for(auto& c:stored)if(c=='\\')c='/';names.push_back(stored);return id;
    };
    const auto count=read_u32(mdl,204),table=read_u32(mdl,208);
    for(std::size_t i=0;i<count;++i){
        const auto at=table+i*64,start=at+read_u32(mdl,at);std::string name;
        for(std::size_t k=start;;++k){if(k>=mdl.size()||name.size()>4096)throw std::runtime_error("texturegroup source material truncated");if(!mdl[k])break;name+=char(mdl[k]);}
        if(add(name)!=i)throw std::runtime_error("texturegroup ambiguous source material identity");
    }
    std::vector<std::vector<std::size_t>> indices;
    for(const auto& family:families){
        if(family.size()!=width)throw std::runtime_error("texturegroup family widths differ");
        std::vector<std::size_t> row;for(const auto& name:family)row.push_back(add(name));indices.push_back(std::move(row));
    }
    std::map<std::size_t,bool> base;
    for(const auto id:indices.front())if(!base.emplace(id,true).second)throw std::runtime_error("texturegroup duplicate base material");
    const auto entries=checked_multiply(names.size(),families.size());
    if(entries>65536)throw std::runtime_error("texturegroup expanded skin budget exceeded");
    std::size_t size=checked_add(checked_multiply(names.size(),64),checked_multiply(entries,2));
    for(const auto& name:names)size=checked_add(size,name.size()+1);
    size=checked_add(size,6); // alignment for tables and final block
    if(mdl.size()>budget||size>budget-mdl.size())throw std::runtime_error("texturegroup output byte budget exceeded");
    BinaryWriter out(size);out.reserve(names.size()*64);
    for(std::size_t i=0;i<names.size();++i){const auto at=out.bytes().size();for(unsigned char c:names[i])out.u8(c);out.u8(0);out.patch_relative(i*64,i*64,at);}
    out.align(4);const auto skin=out.bytes().size();
    for(const auto& row:indices){
        std::vector<std::uint16_t> mapping(names.size());for(std::size_t i=0;i<mapping.size();++i)mapping[i]=i;
        for(std::size_t c=0;c<width;++c)mapping[indices.front()[c]]=row[c];
        for(const auto value:mapping)out.u16(value);
    }
    out.align(4);const auto offset=mdl.size();mdl.insert(mdl.end(),out.bytes().begin(),out.bytes().end());
    auto patch=[&](std::size_t at,std::uint32_t value){for(unsigned i=0;i<4;++i)mdl[at+i]=value>>(i*8);};
    patch(204,names.size());patch(208,offset);patch(220,names.size());patch(224,families.size());patch(228,offset+skin);patch(76,mdl.size());
}
}
