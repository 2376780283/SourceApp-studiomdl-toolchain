#include "model_toolchain/mesh_plan.h"
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("mesh plan assertion at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main(int argc,char** argv) {
    require(argc==2);
    auto parsed=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc"); require(parsed.ok());
    auto doc=parsed.document;
    auto stream=prepare_model_stream(doc,SmdUvPolicy::Preserve,3);
    auto plan=plan_meshes(stream,1);
    require(plan.size()==1&&plan[0].meshes.size()==1);
    require(plan[0].meshes[0].vertexCount==6&&plan[0].meshes[0].blocks.size()==2);
    require(plan[0].meshes[0].blocks[1].meshVertexOffset==3);
    doc.models[0].geometry.triangleMaterials={"a","b"};
    doc.models.push_back(doc.models[0]); doc.models[1].name="second";
    stream=prepare_model_stream(doc,SmdUvPolicy::Preserve,3);
    plan=plan_meshes(stream,1);
    require(plan.size()==2&&plan[0].meshes.size()==2&&plan[1].meshes.size()==2);
    require(plan[1].meshes[1].firstVertex==3&&plan[1].meshes[1].materialId==1);
    auto bad=stream; bad.bodies[0].blocks[0].firstVertex=1;
    rejects([&]{plan_meshes(bad,1);});
    // Synthetic, already valid intermediate stream: exact uint16 mesh boundary.
    VvdVertex vertex{{0,0,0},{0,0,1},{0,0},{{0,1}},{1,0,0,1}};
    ModelVertexStream large;
    large.vertices.assign(65539,vertex); large.materials={"a"}; large.defaultSkin={0};
    BodyStreamLayout body{}; body.name="large"; body.vertexCount=65539;
    for(auto count:{65533u,3u,3u}) {
        VertexPoolBlock block{}; block.material="a";
        block.firstVertex=body.blocks.empty()?0:body.blocks.back().firstVertex+body.blocks.back().vertexCount;
        block.vertexCount=count; block.sourceVertices.resize(count); block.tangentVertices.resize(count);
        for(std::uint32_t i=0;i<count;++i) block.indices.push_back(static_cast<std::uint16_t>(i));
        // 65533 is not divisible by three; duplicate references complete its triangle.
        while(block.indices.size()%3) block.indices.push_back(0);
        body.blocks.push_back(std::move(block)); body.materialIds.push_back(0);
    }
    large.bodies.push_back(std::move(body));
    const auto boundary=plan_meshes(large,1);
    require(boundary[0].meshes.size()==2);
    const auto& first=boundary[0].meshes[0]; const auto& second=boundary[0].meshes[1];
    require(first.vertexCount==65536&&first.blocks.size()==2&&first.blocks[1].meshVertexOffset==65533);
    require(first.blocks[1].meshVertexOffset+large.bodies[0].blocks[1].indices.back()==65535);
    require(second.firstVertex==65536&&second.vertexCount==3&&second.blocks[0].blockIndex==2);
    require(second.blocks[0].meshVertexOffset==0);
}
