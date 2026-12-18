#include "model_toolchain/strip_plan.h"
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("strip assertion line "+std::to_string(__LINE__)); } while(false)
int main(int argc,char** argv) {
    require(argc==2);
    const auto document=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    require(document.ok());
    auto stream=prepare_model_stream(document.document,SmdUvPolicy::Preserve);
    auto palettes=plan_palettes(stream,2,2);
    auto result=plan_strips(stream,palettes,2,2);
    const auto& first=result[0].meshes[0].groups[0];
    require(first.strips.size()==1&&first.strips[0].maxVertexBones==2);
    require(first.strips[0].boneAssignments[1].hardwareSlot==1&&first.strips[0].boneAssignments[1].globalBone==1);
    // Valid finer partitions deliberately force cumulative group-index overflow.
    constexpr std::size_t count=21846;
    auto& indices=stream.bodies[0].blocks[0].indices;
    indices.clear();
    for(std::size_t i=0;i<count;++i) indices.insert(indices.end(),{0,1,2});
    const auto batch=palettes[0].meshes[0].batches[0];
    palettes[0].meshes[0].batches.assign(count,batch);
    result=plan_strips(stream,palettes,2,2);
    const auto& groups=result[0].meshes[0].groups;
    require(groups.size()==2&&groups[0].vertices.size()==65535&&groups[1].vertices.size()==3);
    require(groups[0].indices.back()==65534&&groups[1].indices[0]==0);
    require(groups[0].strips[1].firstVertex==3&&groups[0].strips[1].firstIndex==3);
    require(groups[0].indices[3]==3&&groups[0].vertices[3].meshVertex==0);
    std::size_t triangles=0;
    for(const auto& group:groups) for(const auto& strip:group.strips) {
        require(strip.boneAssignments.size()==(strip.firstIndex==0?2:0)&&strip.maxVertexBones==2);
        for(std::size_t i=0;i<strip.indexCount;++i) {
            const auto index=group.indices[strip.firstIndex+i];
            require(index>=strip.firstVertex&&index<strip.firstVertex+strip.vertexCount);
            require(group.vertices[index].meshVertex==i%3);
        }
        triangles+=strip.indexCount/3;
    }
    require(triangles==count);
    // Replay changing palettes and slot permutations. State
    // changes must reproduce every source weight without redundant loads.
    auto stateStream=stream;
    stateStream.bodies[0].blocks[0].indices={0,1,2,0,1,2,0,1,2,0,1,2};
    auto statePalettes=palettes;
    auto swapped=batch;
    std::swap(swapped.bones[0],swapped.bones[1]);
    for(auto& vertex:swapped.vertices)for(std::size_t w=0;w<vertex.numBones;++w)
        vertex.paletteSlots[w]=1-vertex.paletteSlots[w];
    statePalettes[0].meshes[0].batches={batch,swapped,swapped,batch};
    const auto statePlan=plan_strips(stateStream,statePalettes,2,2);
    const auto& stateGroup=statePlan[0].meshes[0].groups[0];
    require(stateGroup.strips[0].boneAssignments.size()==2);
    for(std::size_t i=1;i<4;++i)require(stateGroup.strips[i].boneAssignments.empty());
    std::array<int,128> hardware;hardware.fill(-1);
    for(const auto& strip:stateGroup.strips){
        for(const auto& assignment:strip.boneAssignments){
            require(hardware[assignment.hardwareSlot]!=assignment.globalBone);
            hardware[assignment.hardwareSlot]=assignment.globalBone;
        }
        for(std::size_t i=0;i<strip.indexCount;++i){
            const auto& vertex=stateGroup.vertices[stateGroup.indices[strip.firstIndex+i]];
            const auto& weights=stateStream.vertices[vertex.meshVertex].weights;
            for(std::size_t w=0;w<vertex.numBones;++w)
                require(hardware[vertex.paletteSlots[w]]==weights[vertex.weightIndices[w]].bone);
        }
    }
    // A single-bone middle batch must not evict the other resident bone.
    auto shrinkStream=stateStream;
    shrinkStream.vertices[2].weights={{0,1}};
    shrinkStream.bodies[0].blocks[0].indices={0,1,2,0,1,2,0,1,2};
    auto shrinkBatch=batch;
    shrinkBatch.vertices[2].numBones=1;
    shrinkBatch.vertices[2].weightIndices[1]=0;
    shrinkBatch.vertices[2].paletteSlots[1]=0;
    auto shrinkPalettes=statePalettes;
    // First/last triangles include bone 1; middle triangle references root only.
    shrinkStream.vertices[1].weights={{1,1}};
    shrinkBatch.vertices[1].paletteSlots[0]=1;
    auto middle=shrinkBatch;middle.bones={0};
    middle.vertices={shrinkBatch.vertices[0],shrinkBatch.vertices[2]};
    middle.indices={0,1,0};
    shrinkStream.bodies[0].blocks[0].indices={0,1,2,0,2,0,0,1,2};
    shrinkPalettes[0].meshes[0].batches={shrinkBatch,middle,shrinkBatch};
    const auto shrinkPlan=plan_strips(shrinkStream,shrinkPalettes,2,2);
    const auto& shrinkStrips=shrinkPlan[0].meshes[0].groups[0].strips;
    require(shrinkStrips[0].boneAssignments.size()==2&&shrinkStrips[1].boneAssignments.empty()&&shrinkStrips[2].boneAssignments.empty());
    // Palette size and shader blend count differ: three unique bones, one per vertex.
    for(std::size_t i=0;i<3;++i) stream.vertices[i].weights={{static_cast<int>(i),1}};
    palettes=plan_palettes(stream,3,3);
    result=plan_strips(stream,palettes,3,3);
    require(result[0].meshes[0].groups[0].strips[0].boneAssignments.size()==3);
    require(result[0].meshes[0].groups[0].strips[0].maxVertexBones==1);
    palettes[0].meshes[0].batches[0].indices[0]=65535;
    bool rejected=false;
    try { plan_strips(stream,palettes,3,3); } catch(const std::runtime_error&) { rejected=true; }
    require(rejected);
    const auto quad=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc");
    require(quad.ok());
    stream=prepare_model_stream(quad.document,SmdUvPolicy::Preserve);
    palettes=plan_palettes(stream,1,1);
    const auto quadBatch=palettes[0].meshes[0].batches[0];
    auto& quadIndices=stream.bodies[0].blocks[0].indices;
    const auto original=quadIndices; quadIndices.clear();
    for(std::size_t i=0;i<16385;++i) quadIndices.insert(quadIndices.end(),original.begin(),original.end());
    palettes[0].meshes[0].batches.assign(16385,quadBatch);
    result=plan_strips(stream,palettes,1,1);
    const auto& exact=result[0].meshes[0].groups;
    require(exact.size()==2&&exact[0].vertices.size()==65536&&exact[0].indices.back()==65535);
    require(exact[1].strips[0].firstVertex==0&&exact[1].indices.back()==3);
}
