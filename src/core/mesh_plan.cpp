#include "model_toolchain/mesh_plan.h"

namespace model_toolchain {
std::vector<BodyMeshPlan> plan_meshes(const ModelVertexStream& stream,std::size_t boneCount) {
    (void)validate_model_stream(stream,boneCount);
    std::vector<BodyMeshPlan> result;
    for(const auto& body:stream.bodies) {
        BodyMeshPlan plan;
        for(std::size_t b=0;b<body.blocks.size();++b) {
            const auto& block=body.blocks[b]; const auto material=body.materialIds[b];
            if(plan.meshes.empty()||plan.meshes.back().materialId!=material||
               block.vertexCount>65536-plan.meshes.back().vertexCount)
                plan.meshes.push_back({material,block.firstVertex,0,{}});
            auto& mesh=plan.meshes.back();
            mesh.blocks.push_back({static_cast<std::uint32_t>(b),mesh.vertexCount});
            mesh.vertexCount+=block.vertexCount;
        }
        result.push_back(std::move(plan));
    }
    return result;
}
}
