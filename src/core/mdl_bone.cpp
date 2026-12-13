#include "model_toolchain/mdl_bone.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
#include <algorithm>
#include <numeric>
namespace model_toolchain {
std::vector<std::uint8_t> write_mdl49_bind_bones(const SmdDocument& source,
    const std::vector<BindBoneProperties>& properties,std::size_t budget) {
    const auto bind=prepare_bind_pose(source);
    if(properties.size()!=bind.size()) throw std::runtime_error("MDL bone properties count differs");
    std::size_t size=checked_multiply(bind.size(),216);
    for(std::size_t i=0;i<bind.size();++i) {
        const auto& surface=properties[i].surfaceProperty;
        if(surface.empty()||surface.size()>4096||surface.find('\0')!=std::string::npos)
            throw std::runtime_error("MDL bone surface property outside supported profile");
        size=checked_add(size,source.bones[i].name.size()+1);
        size=checked_add(size,surface.size()+1);
    }
    size=checked_add(size,(4-size%4)%4);
    if(size>budget||size>0x7fffffffu) throw std::runtime_error("MDL bone byte budget exceeded");
    BinaryWriter out(size);
    for(std::size_t i=0;i<bind.size();++i) {
        const auto& bone=bind[i]; const auto& pose=source.skeleton[0].poses[i];
        out.u32(0); out.u32(static_cast<std::uint32_t>(bone.parent));
        for(int c=0;c<6;++c) out.u32(0xffffffffu);
        for(double v:{pose.x,pose.y,pose.z}) out.f32(v);
        // Align to the identity qAlignment hemisphere; q and -q rotate equally.
        for(double v:bone.quaternion) out.f32(bone.quaternion[3]<0?-v:v);
        for(double v:{pose.rx,pose.ry,pose.rz}) out.f32(v);
        out.reserve(24); // bind-only, no compressed animation scales
        for(double v:bone.poseToBone) out.f32(v);
        out.f32(0); out.f32(0); out.f32(0); out.f32(1);
        out.u32(properties[i].flags); out.u32(0); out.u32(0); out.u32(0xffffffffu);
        out.u32(0); out.u32(properties[i].contents); out.reserve(32);
    }
    for(std::size_t i=0;i<bind.size();++i) {
        const auto owner=i*216;
        const auto name=out.bytes().size();
        for(unsigned char c:source.bones[i].name) out.u8(c);
        out.u8(0); out.patch_relative(owner,owner,name);
        const auto surface=out.bytes().size();
        for(unsigned char c:properties[i].surfaceProperty) out.u8(c);
        out.u8(0); out.patch_relative(owner+176,owner,surface);
    }
    out.align(4);
    if(out.bytes().size()!=size) throw std::runtime_error("MDL bone layout mismatch");
    return out.bytes();
}
std::vector<std::uint32_t> derive_lod0_bone_usage(const SmdDocument& source,
    const ModelVertexStream& stream) {
    const auto bind=prepare_bind_pose(source);
    validate_model_stream(stream,bind.size());
    std::vector<std::uint32_t> flags(bind.size(),0);
    for(const auto& vertex:stream.vertices)
        for(const auto& weight:vertex.weights) flags[weight.bone]|=0x400u;
    // Canonical parent-first ordering lets one reverse pass reach all ancestors.
    for(std::size_t i=bind.size();i-->0;)
        if(bind[i].parent>=0) flags[bind[i].parent]|=flags[i];
    return flags;
}
PreparedBindModel prepare_bind_model(const ModelDocument& document,SmdUvPolicy policy,
    const std::vector<BindBoneProperties>& properties,std::size_t chunkLimit,
    std::size_t vertexLimit,std::size_t budget) {
    if(document.models.empty()) throw std::runtime_error("bind model has no bodies");
    const auto& source=document.models[0].geometry;
    prepare_bind_pose(source);
    if(properties.size()!=source.bones.size()) throw std::runtime_error("MDL bone properties count differs");
    for(const auto& property:properties)
        if(property.flags!=0) throw std::runtime_error("bind model requires derived bone flags");
    PreparedBindModel result;
    result.boneNameTable=write_mdl49_bone_name_table(source,budget);
    result.stream=prepare_model_stream(document,policy,chunkLimit,vertexLimit);
    result.lod0Usage=derive_lod0_bone_usage(source,result.stream);
    auto derived=properties;
    for(std::size_t i=0;i<derived.size();++i) derived[i].flags=result.lod0Usage[i];
    result.boneBytes=write_mdl49_bind_bones(source,derived,budget-result.boneNameTable.size());
    return result;
}
void validate_prepared_bind_model(const SmdDocument& source,
    const PreparedBindModel& prepared,const std::vector<BindBoneProperties>& properties,
    std::size_t budget) {
    const auto total=checked_add(prepared.boneBytes.size(),prepared.boneNameTable.size());
    if(total>budget) throw std::runtime_error("prepared bind byte budget exceeded");
    if(properties.size()!=source.bones.size()) throw std::runtime_error("MDL bone properties count differs");
    for(const auto& property:properties)
        if(property.flags!=0) throw std::runtime_error("bind model requires derived bone flags");
    const auto usage=derive_lod0_bone_usage(source,prepared.stream);
    if(usage!=prepared.lod0Usage) throw std::runtime_error("prepared bind usage differs");
    const auto table=write_mdl49_bone_name_table(source,budget);
    if(table!=prepared.boneNameTable) throw std::runtime_error("prepared bind name table differs");
    auto derived=properties;
    for(std::size_t i=0;i<derived.size();++i) derived[i].flags=usage[i];
    if(write_mdl49_bind_bones(source,derived,budget-table.size())!=prepared.boneBytes)
        throw std::runtime_error("prepared bind bone bytes differ");
}
std::vector<std::uint8_t> write_mdl49_bone_name_table(const SmdDocument& source,
    std::size_t budget) {
    prepare_bind_pose(source);
    std::vector<std::string> keys;
    for(const auto& bone:source.bones) {
        std::string key;
        for(unsigned char c:bone.name) {
            if(c>=128) throw std::runtime_error("MDL bone lookup requires ASCII names");
            key.push_back(static_cast<char>(c>='A'&&c<='Z'?c+32:c));
        }
        keys.push_back(std::move(key));
    }
    std::vector<std::uint8_t> indices(keys.size());
    std::iota(indices.begin(),indices.end(),0);
    std::sort(indices.begin(),indices.end(),[&](auto a,auto b){return keys[a]<keys[b];});
    for(std::size_t i=1;i<indices.size();++i)
        if(keys[indices[i-1]]==keys[indices[i]])
            throw std::runtime_error("MDL bone lookup names collide ignoring case");
    const auto size=checked_add(indices.size(),(4-indices.size()%4)%4);
    if(size>budget) throw std::runtime_error("MDL bone lookup byte budget exceeded");
    BinaryWriter out(size);
    for(auto id:indices) out.u8(id);
    out.align(4);
    return out.bytes();
}
}
