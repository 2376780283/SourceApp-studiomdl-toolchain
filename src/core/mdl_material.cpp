#include "model_toolchain/mdl_material.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
namespace model_toolchain {
MdlMaterialBlock write_mdl49_material_block(const ModelVertexStream& stream,
    std::size_t boneCount,std::size_t budget) {
    validate_model_stream(stream,boneCount);
    std::size_t size=checked_multiply(stream.materials.size(),64);
    for(const auto& name:stream.materials) {
        if(name.empty()||name.size()>4096||name.find('\0')!=std::string::npos)
            throw std::runtime_error("MDL material name outside supported profile");
        size=checked_add(size,name.size()+1);
    }
    size=checked_add(size,(4-size%4)%4);
    const auto skinOffset=size;
    size=checked_add(size,checked_multiply(stream.defaultSkin.size(),2));
    size=checked_add(size,(4-size%4)%4);
    if(size>budget||size>0x7fffffffu) throw std::runtime_error("MDL material byte budget exceeded");
    BinaryWriter out(size);
    out.reserve(stream.materials.size()*64);
    for(std::size_t i=0;i<stream.materials.size();++i) {
        const auto name=out.bytes().size();
        for(unsigned char c:stream.materials[i]) out.u8(c);
        out.u8(0);
        out.patch_relative(i*64,i*64,name);
    }
    out.align(4);
    for(const auto ref:stream.defaultSkin) out.u16(ref);
    out.align(4);
    if(out.bytes().size()!=size) throw std::runtime_error("MDL material layout mismatch");
    return {out.bytes(),0,static_cast<std::uint32_t>(stream.materials.size()),
        static_cast<std::uint32_t>(skinOffset),static_cast<std::uint32_t>(stream.defaultSkin.size())};
}
MdlDirectoryBlock write_mdl49_directory_block(const std::vector<std::string>& directories,
    std::size_t fileOffset,std::size_t budget) {
    if(directories.size()>128||fileOffset%4!=0||fileOffset>0x7fffffffu)
        throw std::runtime_error("MDL directory layout outside supported profile");
    std::size_t size=checked_multiply(directories.size(),4);
    for(const auto& directory:directories) {
        if(directory.size()>4096||directory.find('\0')!=std::string::npos)
            throw std::runtime_error("MDL directory name outside supported profile");
        size=checked_add(size,directory.size()+1);
    }
    size=checked_add(size,(4-size%4)%4);
    if(size>budget||checked_add(fileOffset,size)>0x7fffffffu)
        throw std::runtime_error("MDL directory byte budget exceeded");
    BinaryWriter out(size);
    out.reserve(directories.size()*4);
    for(std::size_t i=0;i<directories.size();++i) {
        const auto name=out.bytes().size();
        for(unsigned char c:directories[i]) out.u8(c);
        out.u8(0);
        out.patch_u32(i*4,static_cast<std::uint32_t>(fileOffset+name));
    }
    out.align(4);
    if(out.bytes().size()!=size) throw std::runtime_error("MDL directory layout mismatch");
    return {out.bytes(),static_cast<std::uint32_t>(fileOffset),static_cast<std::uint32_t>(directories.size())};
}
}
