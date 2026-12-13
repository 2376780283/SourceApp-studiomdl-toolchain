#include "model_toolchain/mdl_container.h"
#include "model_toolchain/mdl_layout.h"
#include "model_toolchain/mdl_material.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
namespace model_toolchain {
std::vector<std::uint8_t> write_mdl49_bind_container(const SmdDocument& source,
    const PreparedBindModel& prepared,const std::vector<BindBoneProperties>& properties,
    const BindContainerMetadata& meta,std::size_t budget) {
    if(meta.name.empty()||meta.name.size()>63||meta.name.find('\0')!=std::string::npos||
       meta.surfaceProperty.empty()||meta.surfaceProperty.size()>4096||
       meta.surfaceProperty.find('\0')!=std::string::npos)
        throw std::runtime_error("MDL container metadata outside profile");
    if(budget<408) throw std::runtime_error("MDL container byte budget exceeded");
    validate_prepared_bind_model(source,prepared,properties,budget);
    const auto body=write_mdl49_body_block(prepared.stream,source.bones.size(),budget,meta.modelProfile);
    const auto material=write_mdl49_material_block(prepared.stream,source.bones.size(),budget);
    // Explicit preflight keeps every file offset in positive signed32 range.
    std::size_t size=408;
    for(auto n:{prepared.boneBytes.size(),prepared.boneNameTable.size(),body.size(),material.bytes.size()})
        size=checked_add(size,n);
    // One synthetic bind animation: animdesc100 + empty chain4 + name8.
    // baseptr points back to full-file byte zero; all other offsets owner-relative.
    const auto animationOffset=size;
    size=checked_add(size,112);
    const auto sequenceOffset=size;
    const auto sequenceSize=checked_add(224,checked_multiply(source.bones.size(),4));
    size=checked_add(size,sequenceSize);
    const auto directory=write_mdl49_directory_block(meta.directories,size,budget);
    size=checked_add(size,directory.bytes.size());
    size=checked_add(size,meta.surfaceProperty.size()+1);
    size=checked_add(size,(4-size%4)%4);
    if(size>budget||size>0x7fffffffu) throw std::runtime_error("MDL container byte budget exceeded");
    BinaryWriter out(size); out.reserve(408);
    out.patch_u32(0,0x54534449); out.patch_u32(4,49); out.patch_u32(8,meta.checksum);
    for(std::size_t i=0;i<meta.name.size();++i) out.patch_u8(12+i,static_cast<std::uint8_t>(meta.name[i]));
    auto append=[&](const std::vector<std::uint8_t>& bytes) {
        const auto at=out.bytes().size();
        for(auto c:bytes) out.u8(c);
        return at;
    };
    out.patch_u32(156,static_cast<std::uint32_t>(source.bones.size()));
    out.patch_u32(160,static_cast<std::uint32_t>(append(prepared.boneBytes)));
    out.patch_u32(364,static_cast<std::uint32_t>(append(prepared.boneNameTable)));
    out.patch_u32(232,static_cast<std::uint32_t>(prepared.stream.bodies.size()));
    out.patch_u32(236,static_cast<std::uint32_t>(append(body)));
    const auto materials=append(material.bytes);
    out.patch_u32(204,material.textureCount);
    out.patch_u32(208,static_cast<std::uint32_t>(materials+material.textureOffset));
    out.patch_u32(220,material.skinReferenceCount); out.patch_u32(224,1);
    out.patch_u32(228,static_cast<std::uint32_t>(materials+material.skinOffset));
    const auto animation=out.reserve(100);
    if(animation!=animationOffset) throw std::runtime_error("MDL animation layout mismatch");
    out.patch_relative(animation,animation,0);
    out.patch_u32(animation+4,104); // synthetic name after empty bone chain
    out.patch_u32(animation+8,0x41f00000); // 30.0f, explicit IEEE754
    out.patch_u32(animation+16,1);
    out.patch_u32(animation+56,100); // local block0, nonzero animdesc-relative index
    out.u8(255); out.u8(0); out.u16(0);
    for(unsigned char c:std::string("__bind")) out.u8(c);
    out.u8(0); out.align(4);
    out.patch_u32(180,1); out.patch_u32(184,static_cast<std::uint32_t>(animation));
    const auto sequence=out.reserve(212);
    if(sequence!=sequenceOffset) throw std::runtime_error("MDL sequence layout mismatch");
    out.patch_relative(sequence,sequence,0);
    out.patch_u32(sequence+4,212); // label
    out.patch_u32(sequence+8,218); // empty activity string (label terminator)
    out.patch_u32(sequence+16,0xffffffffu); // ACT_INVALID
    out.patch_u32(sequence+56,1); // numblends
    out.patch_u32(sequence+60,220); // int16 animation ID table
    out.patch_u32(sequence+68,1); out.patch_u32(sequence+72,1);
    out.patch_u32(sequence+76,0xffffffffu); out.patch_u32(sequence+80,0xffffffffu);
    out.patch_u32(sequence+156,224); // all bones participate in bind sequence
    for(unsigned char c:std::string("__bind")) out.u8(c);
    out.u8(0); out.align(4);
    out.u16(0); out.align(4);
    for(std::size_t i=0;i<source.bones.size();++i) out.f32(1);
    out.patch_u32(188,1); out.patch_u32(192,static_cast<std::uint32_t>(sequence));
    out.patch_u32(212,directory.directoryCount);
    out.patch_u32(216,directory.directoryCount ? directory.tableFileOffset : 0);
    append(directory.bytes);
    out.patch_u32(308,static_cast<std::uint32_t>(out.bytes().size()));
    for(unsigned char c:meta.surfaceProperty) out.u8(c);
    out.u8(0); out.align(4);
    out.patch_u32(76,static_cast<std::uint32_t>(size));
    if(out.bytes().size()!=size) throw std::runtime_error("MDL container layout mismatch");
    return out.bytes();
}
}
