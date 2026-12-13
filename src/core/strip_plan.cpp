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
            for(const auto& batch:mesh.batches) {
                if(outputMesh.groups.empty()||
                   batch.vertices.size()>65536-outputMesh.groups.back().vertices.size())
                    outputMesh.groups.emplace_back();
                auto& group=outputMesh.groups.back();
                PlannedStrip strip{group.indices.size(),batch.indices.size(),
                                   group.vertices.size(),batch.vertices.size(),0,{}};
                for(const auto& vertex:batch.vertices)
                    strip.maxVertexBones=std::max(strip.maxVertexBones,vertex.numBones);
                for(std::size_t slot=0;slot<batch.bones.size();++slot)
                    strip.boneAssignments.push_back({static_cast<std::uint8_t>(slot),batch.bones[slot]});
                group.vertices.insert(group.vertices.end(),batch.vertices.begin(),batch.vertices.end());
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
