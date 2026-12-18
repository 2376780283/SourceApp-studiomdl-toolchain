#include "model_toolchain/strip_plan.h"
#include <algorithm>

namespace model_toolchain {
std::vector<BodyStripPlan> plan_strips(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& palettes,std::size_t boneCount,
    std::size_t limit,std::size_t budget) {
    validate_palette_plan(stream,palettes,boneCount,limit,budget);
    std::vector<BodyStripPlan> result;
    for(const auto& body:palettes) {
        BodyStripPlan outputBody;
        for(const auto& mesh:body.meshes) {
            MeshStripPlan outputMesh;
            std::array<int,128> hardwareState;hardwareState.fill(-1);
            for(const auto& batch:mesh.batches) {
                if(outputMesh.groups.empty()||
                   batch.vertices.size()>65536-outputMesh.groups.back().vertices.size()) {
                    outputMesh.groups.emplace_back();
                    hardwareState.fill(-1);
                }
                auto& group=outputMesh.groups.back();
                PlannedStrip strip{group.indices.size(),batch.indices.size(),
                                   group.vertices.size(),batch.vertices.size(),0,{}};
                for(const auto& vertex:batch.vertices)
                    strip.maxVertexBones=std::max(strip.maxVertexBones,vertex.numBones);
                // Reserve resident bones before assigning misses, so a new
                // bone cannot evict one needed later in this batch. Palette
                // order is local to the input: remap vertex slots explicitly.
                std::array<int,128> remap;remap.fill(-1);
                std::array<bool,128> reserved{};
                for(std::size_t local=0;local<batch.bones.size();++local)
                    for(std::size_t slot=0;slot<limit;++slot)
                        if(hardwareState[slot]==batch.bones[local]) {
                            remap[local]=static_cast<int>(slot);reserved[slot]=true;break;
                        }
                for(std::size_t local=0;local<batch.bones.size();++local) {
                    if(remap[local]>=0)continue;
                    std::size_t slot=0;while(reserved[slot])++slot;
                    remap[local]=static_cast<int>(slot);reserved[slot]=true;
                    hardwareState[slot]=batch.bones[local];
                    strip.boneAssignments.push_back({static_cast<std::uint8_t>(slot),batch.bones[local]});
                }
                for(auto vertex:batch.vertices) {
                    for(std::size_t w=0;w<vertex.numBones;++w)
                        vertex.paletteSlots[w]=static_cast<std::uint8_t>(remap[vertex.paletteSlots[w]]);
                    group.vertices.push_back(vertex);
                }
                for(auto index:batch.indices)
                    group.indices.push_back(static_cast<std::uint16_t>(strip.firstVertex+index));
                group.strips.push_back(std::move(strip));
            }
            outputBody.meshes.push_back(std::move(outputMesh));
        }
        result.push_back(std::move(outputBody));
    }
    return result;
}
}
