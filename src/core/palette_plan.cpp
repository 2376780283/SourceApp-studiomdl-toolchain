#include "model_toolchain/palette_plan.h"
#include <algorithm>
#include <map>
#include <stdexcept>

namespace model_toolchain {
std::vector<BodyPalettePlan> plan_palettes(const ModelVertexStream& stream,std::size_t boneCount,
                                         std::size_t limit,std::size_t budget) {
    if(!limit||limit>128||!budget||budget>1000000) throw std::runtime_error("palette limits invalid");
    const auto meshes=plan_meshes(stream,boneCount);
    std::vector<BodyPalettePlan> result;
    std::size_t retained=0;
    for(std::size_t b=0;b<meshes.size();++b) {
        BodyPalettePlan body;
        for(const auto& mesh:meshes[b].meshes) {
            MeshPalettePlan plan;
            std::map<std::uint16_t,std::uint16_t> local;
            for(const auto& range:mesh.blocks) {
                const auto& block=stream.bodies[b].blocks[range.blockIndex];
                for(std::size_t t=0;t<block.indices.size();t+=3) {
                    std::vector<std::uint8_t> triangleBones;
                    for(std::size_t c=0;c<3;++c) {
                        const auto global=stream.bodies[b].firstVertex+block.firstVertex+block.indices[t+c];
                        for(const auto& weight:stream.vertices[global].weights) {
                            const auto bone=static_cast<std::uint8_t>(weight.bone);
                            if(std::find(triangleBones.begin(),triangleBones.end(),bone)==triangleBones.end()) triangleBones.push_back(bone);
                        }
                    }
                    if(triangleBones.size()>limit) throw std::runtime_error("triangle exceeds palette bone limit");
                    std::size_t extra=triangleBones.size();
                    if(!plan.batches.empty()) for(auto bone:triangleBones)
                        if(std::find(plan.batches.back().bones.begin(),plan.batches.back().bones.end(),bone)!=plan.batches.back().bones.end()) --extra;
                    if(plan.batches.empty()||plan.batches.back().bones.size()+extra>limit) {
                        plan.batches.emplace_back(); local.clear();
                    }
                    auto& batch=plan.batches.back();
                    for(auto bone:triangleBones)
                        if(std::find(batch.bones.begin(),batch.bones.end(),bone)==batch.bones.end()) batch.bones.push_back(bone);
                    for(std::size_t c=0;c<3;++c) {
                        const auto meshVertex=static_cast<std::uint16_t>(range.meshVertexOffset+block.indices[t+c]);
                        auto found=local.find(meshVertex);
                        if(found==local.end()) {
                            if(retained>=budget) throw std::runtime_error("palette retained vertex budget exceeded");
                            ++retained;
                            const auto id=static_cast<std::uint16_t>(batch.vertices.size());
                            PaletteVertex vertex{}; vertex.meshVertex=meshVertex;
                            const auto& weights=stream.vertices[stream.bodies[b].firstVertex+mesh.firstVertex+meshVertex].weights;
                            vertex.numBones=static_cast<std::uint8_t>(weights.size());
                            for(std::size_t w=0;w<weights.size();++w) {
                                vertex.weightIndices[w]=static_cast<std::uint8_t>(w);
                                vertex.paletteSlots[w]=static_cast<std::uint8_t>(std::find(batch.bones.begin(),batch.bones.end(),weights[w].bone)-batch.bones.begin());
                            }
                            batch.vertices.push_back(vertex); found=local.emplace(meshVertex,id).first;
                        }
                        batch.indices.push_back(found->second);
                    }
                }
            }
            body.meshes.push_back(std::move(plan));
        }
        result.push_back(std::move(body));
    }
    return result;
}
}
