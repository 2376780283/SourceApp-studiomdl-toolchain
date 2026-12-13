#include "model_toolchain/mdl_layout.h"
#include "model_toolchain/binary.h"
#include <stdexcept>

namespace model_toolchain {
std::vector<std::uint8_t> write_mdl49_body_block(const ModelVertexStream& stream,
    std::size_t boneCount,std::size_t budget,MdlModelProfile profile) {
    if(profile!=MdlModelProfile::Local156&&profile!=MdlModelProfile::Legacy148)
        throw std::runtime_error("MDL model profile invalid");
    const std::size_t modelStride=profile==MdlModelProfile::Local156?156:148;
    const auto plans=plan_meshes(stream,boneCount);
    std::size_t size=checked_multiply(plans.size(),16);
    for(std::size_t b=0;b<plans.size();++b) {
        const auto& body=stream.bodies[b];
        if(body.vertexCount>=65536||body.name.size()>63||body.name.find('\0')!=std::string::npos)
            throw std::runtime_error("MDL body model count/name outside supported profile");
        size=checked_add(size,modelStride);
        size=checked_add(size,checked_multiply(plans[b].meshes.size(),116));
        size=checked_add(size,body.name.size()+1);
        size=checked_add(size,(4-size%4)%4);
    }
    if(size>budget||size>0x7fffffffu) throw std::runtime_error("MDL body byte budget exceeded");
    BinaryWriter out(size);
    out.reserve(plans.size()*16);
    std::uint32_t meshId=0;
    for(std::size_t b=0;b<plans.size();++b) {
        const auto& body=stream.bodies[b];
        const auto owner=b*16;
        const auto model=out.reserve(modelStride);
        out.patch_u32(owner+4,1); out.patch_u32(owner+8,1);
        out.patch_relative(owner+12,owner,model);
        for(std::size_t c=0;c<body.name.size();++c) out.patch_u8(model+c,static_cast<std::uint8_t>(body.name[c]));
        out.patch_u32(model+72,static_cast<std::uint32_t>(plans[b].meshes.size()));
        const auto meshes=out.reserve(plans[b].meshes.size()*116);
        out.patch_relative(model+76,model,meshes);
        out.patch_u32(model+80,body.vertexCount);
        out.patch_u32(model+84,body.vertexByteOffset);
        out.patch_u32(model+88,body.tangentByteOffset);
        for(std::size_t m=0;m<plans[b].meshes.size();++m) {
            const auto& mesh=plans[b].meshes[m];
            const auto at=meshes+m*116;
            out.patch_u32(at,mesh.materialId); out.patch_relative(at+4,at,model);
            out.patch_u32(at+8,mesh.vertexCount); out.patch_u32(at+12,mesh.firstVertex);
            out.patch_u32(at+32,meshId++);
            for(std::size_t lod=0;lod<8;++lod) out.patch_u32(at+52+lod*4,mesh.vertexCount);
        }
        const auto name=out.bytes().size();
        for(unsigned char c:body.name) out.u8(c);
        out.u8(0); out.patch_relative(owner,owner,name); out.align(4);
    }
    if(out.bytes().size()!=size) throw std::runtime_error("MDL body layout mismatch");
    return out.bytes();
}
}
