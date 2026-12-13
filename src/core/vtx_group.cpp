#include "model_toolchain/vtx_group.h"
#include "model_toolchain/binary.h"
#include <stdexcept>

namespace model_toolchain {
std::vector<VtxGroupBlock> write_vtx49_groups(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& palettes,std::size_t boneCount,
    std::size_t limit,std::size_t budget) {
    const auto plans=plan_strips(stream,palettes,boneCount,limit);
    std::vector<VtxGroupBlock> result;
    std::size_t total=0;
    for(std::size_t b=0;b<plans.size();++b) for(std::size_t m=0;m<plans[b].meshes.size();++m)
        for(std::size_t g=0;g<plans[b].meshes[m].groups.size();++g) {
            const auto& group=plans[b].meshes[m].groups[g];
            std::size_t size=checked_add(33,checked_multiply(group.vertices.size(),9));
            size=checked_add(size,checked_multiply(group.indices.size(),2));
            size=checked_add(size,checked_multiply(group.strips.size(),35));
            for(const auto& strip:group.strips)
                size=checked_add(size,checked_multiply(strip.boneAssignments.size(),8));
            if(size>0x7fffffffu||size>budget-total) throw std::runtime_error("VTX group output budget exceeded");
            BinaryWriter writer(size);
            const auto vertexStart=std::size_t(33);
            const auto indexStart=vertexStart+group.vertices.size()*9;
            const auto stripStart=indexStart+group.indices.size()*2;
            auto boneStart=stripStart+group.strips.size()*35;
            // Packed fields are emitted explicitly; never serialize host structs.
            writer.u32(static_cast<std::uint32_t>(group.vertices.size())); writer.u32(vertexStart);
            writer.u32(static_cast<std::uint32_t>(group.indices.size())); writer.u32(static_cast<std::uint32_t>(indexStart));
            writer.u32(static_cast<std::uint32_t>(group.strips.size())); writer.u32(static_cast<std::uint32_t>(stripStart));
            writer.u8(0x82); writer.u32(0); writer.u32(0);
            for(const auto& v:group.vertices) {
                for(auto w:v.weightIndices) writer.u8(w);
                writer.u8(v.numBones); writer.u16(v.meshVertex);
                for(std::size_t w=0;w<3;++w) writer.u8(w<v.numBones?v.paletteSlots[w]:255);
            }
            for(auto index:group.indices) writer.u16(index);
            for(std::size_t s=0;s<group.strips.size();++s) {
                const auto& strip=group.strips[s];
                const auto owner=stripStart+s*35;
                writer.u32(static_cast<std::uint32_t>(strip.indexCount)); writer.u32(static_cast<std::uint32_t>(strip.firstIndex));
                writer.u32(static_cast<std::uint32_t>(strip.vertexCount)); writer.u32(static_cast<std::uint32_t>(strip.firstVertex));
                writer.u16(strip.maxVertexBones); writer.u8(1);
                writer.u32(static_cast<std::uint32_t>(strip.boneAssignments.size()));
                writer.u32(static_cast<std::uint32_t>(boneStart-owner)); writer.u32(0); writer.u32(0);
                boneStart+=strip.boneAssignments.size()*8;
            }
            for(const auto& strip:group.strips) for(const auto& assignment:strip.boneAssignments) {
                writer.u32(assignment.hardwareSlot); writer.u32(assignment.globalBone);
            }
            if(writer.bytes().size()!=size) throw std::runtime_error("VTX group layout mismatch");
            result.push_back({b,m,g,writer.bytes()}); total+=size;
        }
    return result;
}
}
