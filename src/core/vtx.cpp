#include "model_toolchain/vtx.h"
#include "model_toolchain/binary.h"
#include <stdexcept>

namespace model_toolchain {
std::vector<std::uint8_t> write_vtx7(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& palettes,std::size_t boneCount,
    std::size_t limit,std::uint32_t checksum,std::size_t budget) {
    const auto blocks=write_vtx49_groups(stream,palettes,boneCount,limit,budget);
    std::size_t size=checked_add(44,checked_multiply(stream.bodies.size(),28));
    for(const auto& body:palettes) size=checked_add(size,checked_multiply(body.meshes.size(),9));
    for(const auto& block:blocks) size=checked_add(size,block.bytes.size());
    if(size>budget||size>0x7fffffffu) throw std::runtime_error("VTX file byte budget exceeded");
    BinaryWriter out(size);
    out.u32(7); out.u32(32); // format version and conservative cache-size hint
    out.u16(static_cast<std::uint16_t>(limit));
    // Any triangle uses at most min(9,palette limit) distinct bones.
    out.u16(static_cast<std::uint16_t>(limit<9?limit:9));
    out.u32(3); out.u32(checksum); out.u32(1); out.u32(36);
    out.u32(static_cast<std::uint32_t>(stream.bodies.size())); out.u32(44);
    out.u32(0); out.u32(0); // one empty material-replacement list
    const auto bodyBase=out.reserve(stream.bodies.size()*8);
    std::size_t nextBlock=0;
    for(std::size_t b=0;b<palettes.size();++b) {
        const auto bodyOwner=bodyBase+b*8;
        const auto model=out.reserve(8);
        out.patch_u32(bodyOwner,1); out.patch_relative(bodyOwner+4,bodyOwner,model);
        const auto lod=out.reserve(12);
        out.patch_u32(model,1); out.patch_relative(model+4,model,lod);
        const auto meshBase=out.reserve(palettes[b].meshes.size()*9);
        out.patch_u32(lod,static_cast<std::uint32_t>(palettes[b].meshes.size()));
        out.patch_relative(lod+4,lod,meshBase); // switchPoint remains zero
        for(std::size_t m=0;m<palettes[b].meshes.size();++m) {
            const auto first=nextBlock;
            while(nextBlock<blocks.size()&&blocks[nextBlock].body==b&&blocks[nextBlock].mesh==m) ++nextBlock;
            const auto count=nextBlock-first;
            const auto owner=meshBase+m*9;
            const auto groupBase=out.reserve(count*33);
            out.patch_u32(owner,static_cast<std::uint32_t>(count)); out.patch_relative(owner+4,owner,groupBase);
            out.patch_u8(owner+8,0x80); // selects 33-byte group headers
            for(std::size_t i=first;i<nextBlock;++i) {
                const auto& bytes=blocks[i].bytes;
                const auto header=groupBase+(i-first)*33;
                const auto payload=out.bytes().size();
                for(std::size_t p=33;p<bytes.size();++p) out.u8(bytes[p]);
                for(auto field:{0u,8u,16u}) out.patch_u32(header+field,read_u32(bytes,field));
                for(auto field:{4u,12u,20u})
                    out.patch_relative(header+field,header,payload+read_u32(bytes,field)-33);
                out.patch_u8(header+24,0x82); // HW skinned, v49 layout
            }
        }
    }
    if(nextBlock!=blocks.size()||out.bytes().size()!=size) throw std::runtime_error("VTX file layout mismatch");
    return out.bytes();
}
}
