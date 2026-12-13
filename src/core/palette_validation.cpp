#include "model_toolchain/palette_plan.h"
#include <set>
#include <stdexcept>
#include <algorithm>

namespace model_toolchain {
namespace {
void check(bool v,const char* message) { if(!v) throw std::runtime_error(message); }
}
void validate_palette_plan(const ModelVertexStream& stream,const std::vector<BodyPalettePlan>& plan,
                           std::size_t boneCount,std::size_t limit,std::size_t budget) {
    check(limit&&limit<=128&&budget&&budget<=1000000,"palette validation limits invalid");
    const auto meshes=plan_meshes(stream,boneCount);
    check(plan.size()==meshes.size(),"palette body count differs");
    std::size_t retained=0;
    for(std::size_t b=0;b<meshes.size();++b) {
        check(plan[b].meshes.size()==meshes[b].meshes.size(),"palette mesh count differs");
        for(std::size_t m=0;m<meshes[b].meshes.size();++m) {
            const auto& mesh=meshes[b].meshes[m];
            std::vector<std::uint16_t> expected;
            for(const auto& range:mesh.blocks) for(auto index:stream.bodies[b].blocks[range.blockIndex].indices)
                expected.push_back(static_cast<std::uint16_t>(range.meshVertexOffset+index));
            const auto& batches=plan[b].meshes[m].batches;
            check(!batches.empty()&&batches.size()<=expected.size()/3,"palette batch count invalid");
            std::size_t at=0;
            for(const auto& batch:batches) {
                check(!batch.bones.empty()&&batch.bones.size()<=limit,"palette bone count invalid");
                std::set<std::uint8_t> bones;
                for(auto bone:batch.bones) check(bone<boneCount&&bones.insert(bone).second,"palette bone invalid or duplicate");
                check(!batch.vertices.empty()&&batch.vertices.size()<=65536&&batch.vertices.size()<=budget-retained,"palette vertex budget invalid");
                retained+=batch.vertices.size();
                check(!batch.indices.empty()&&batch.indices.size()%3==0&&batch.indices.size()<=expected.size()-at,"palette index coverage invalid");
                std::vector<bool> used(batch.vertices.size(),false),usedBones(batch.bones.size(),false);
                std::set<std::uint16_t> vertexIds;
                for(const auto& vertex:batch.vertices) {
                    check(vertex.meshVertex<mesh.vertexCount&&vertexIds.insert(vertex.meshVertex).second,"palette mesh vertex invalid or duplicate");
                    const auto& weights=stream.vertices[stream.bodies[b].firstVertex+mesh.firstVertex+vertex.meshVertex].weights;
                    check(vertex.numBones==weights.size(),"palette weight count differs");
                    for(std::size_t w=0;w<3;++w) {
                        if(w<weights.size()) {
                            check(vertex.weightIndices[w]==w&&vertex.paletteSlots[w]<batch.bones.size(),"palette weight/slot invalid");
                            check(batch.bones[vertex.paletteSlots[w]]==weights[w].bone,"palette bone mapping differs");
                            usedBones[vertex.paletteSlots[w]]=true;
                        } else check(vertex.weightIndices[w]==0&&vertex.paletteSlots[w]==0,"palette unused weight slots must be zero");
                    }
                }
                for(auto index:batch.indices) {
                    check(index<batch.vertices.size(),"palette local index invalid");
                    used[index]=true;
                    check(batch.vertices[index].meshVertex==expected[at++],"palette triangle order/coverage differs");
                }
                check(std::all_of(used.begin(),used.end(),[](bool v){return v;}),"palette unused vertex");
                check(std::all_of(usedBones.begin(),usedBones.end(),[](bool v){return v;}),"palette unused bone slot");
            }
            check(at==expected.size(),"palette triangle coverage incomplete");
        }
    }
}
}
