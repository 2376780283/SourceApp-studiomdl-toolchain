#include "model_toolchain/palette_plan.h"
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("palette assertion at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main(int argc,char** argv) {
    require(argc==2);
    const auto root=std::filesystem::path(argv[1]);
    auto parsed=build_document(root/"two-bone/model.qc"); require(parsed.ok());
    auto stream=prepare_model_stream(parsed.document,SmdUvPolicy::Preserve);
    auto plan=plan_palettes(stream,2,2);
    validate_palette_plan(stream,plan,2,2);
    auto corrupt=plan; corrupt[0].meshes[0].batches[0].vertices[2].paletteSlots[1]=0;
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    corrupt=plan; corrupt[0].meshes[0].batches[0].vertices[2].weightIndices[1]=0;
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    corrupt=plan; corrupt[0].meshes[0].batches[0].indices[0]=65535;
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    corrupt=plan; std::swap(corrupt[0].meshes[0].batches[0].indices[0],corrupt[0].meshes[0].batches[0].indices[1]);
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    corrupt=plan; corrupt[0].meshes[0].batches[0].vertices[0].weightIndices[2]=1;
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    corrupt=plan; corrupt[0].meshes[0].batches[0].bones[1]=0;
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    corrupt=plan; corrupt[0].meshes[0].batches.clear();
    rejects([&]{validate_palette_plan(stream,corrupt,2,2);});
    rejects([&]{validate_palette_plan(stream,plan,2,1);});
    rejects([&]{validate_palette_plan(stream,plan,2,2,2);});
    const auto& batch=plan[0].meshes[0].batches[0];
    require(batch.bones==std::vector<std::uint8_t>({0,1}));
    require(batch.indices==std::vector<std::uint16_t>({0,1,2}));
    require(batch.vertices[2].numBones==2&&batch.vertices[2].weightIndices[1]==1&&batch.vertices[2].paletteSlots[1]==1);
    rejects([&]{plan_palettes(stream,2,1);});
    rejects([&]{plan_palettes(stream,2,0);});
    rejects([&]{plan_palettes(stream,2,129);});
    rejects([&]{plan_palettes(stream,2,2,2);});
    auto quad=build_document(root/"shared-quad/model.qc"); require(quad.ok());
    const auto shared=plan_palettes(prepare_model_stream(quad.document,SmdUvPolicy::Preserve),1,1);
    require(shared[0].meshes[0].batches[0].vertices.size()==4);
    require(shared[0].meshes[0].batches[0].indices==std::vector<std::uint16_t>({0,1,2,0,2,3}));
    auto& geometry=quad.document.models[0].geometry;
    geometry.bones=parsed.document.models[0].geometry.bones;
    geometry.skeleton=parsed.document.models[0].geometry.skeleton;
    for(std::size_t i=0;i<6;++i) geometry.vertices[i].weights={{i<3?0:1,1}};
    stream=prepare_model_stream(quad.document,SmdUvPolicy::Preserve,3);
    plan=plan_palettes(stream,2,1);
    validate_palette_plan(stream,plan,2,1);
    corrupt=plan; corrupt[0].meshes[0].batches.pop_back();
    rejects([&]{validate_palette_plan(stream,corrupt,2,1);});
    const auto& batches=plan[0].meshes[0].batches;
    require(batches.size()==2&&batches[0].bones==std::vector<std::uint8_t>({0})&&batches[1].bones==std::vector<std::uint8_t>({1}));
    require(batches[1].vertices[0].meshVertex==3&&batches[1].vertices[0].paletteSlots[0]==0);
    const auto merged=plan_palettes(stream,2,2);
    validate_palette_plan(stream,merged,2,2);
    validate_palette_plan(stream,plan,2,2); // valid finer partition is accepted
    require(merged[0].meshes[0].batches.size()==1);
    require(merged[0].meshes[0].batches[0].vertices.size()==6);
    // Decode every mapping against the original shared stream and preserve triangle order.
    std::vector<std::uint16_t> original;
    for(const auto& b:batches) for(auto index:b.indices) {
        const auto& v=b.vertices[index]; original.push_back(v.meshVertex);
        const auto& weights=stream.vertices[v.meshVertex].weights;
        for(std::size_t w=0;w<v.numBones;++w) require(b.bones[v.paletteSlots[w]]==weights[v.weightIndices[w]].bone);
    }
    require(original==std::vector<std::uint16_t>({0,1,2,3,4,5}));
    rejects([&]{plan_palettes(stream,2,1,5);});
    const auto repeated=plan_palettes(stream,2,1);
    require(repeated[0].meshes[0].batches[1].indices==batches[1].indices);
}
