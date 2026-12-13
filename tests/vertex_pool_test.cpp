#include "model_toolchain/vertex_pool.h"
#include "model_toolchain/document.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("pool assertion at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main(int argc,char** argv) {
    require(argc==2);
    auto doc=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc"); require(doc.ok());
    auto source=doc.document.models.at(0).geometry;
    auto materials=prepare_smd_materials(source,SmdUvPolicy::FlipV,3);
    auto pool=assemble_vertex_pool(materials,1);
    require(pool.vertices.size()==6&&pool.blocks.size()==2);
    require(pool.blocks[0].firstVertex==0&&pool.blocks[1].firstVertex==3);
    require(pool.blocks[1].vertexCount==3&&pool.blocks[1].sourceVertices==std::vector<std::uint32_t>({0,2,5}));
    for(std::size_t b=0;b<pool.blocks.size();++b) for(std::size_t i=0;i<3;++i)
        require(pool.vertices[pool.blocks[b].firstVertex+i].tangent==materials[0].chunks[b].vertices[i].tangent);
    const auto bytes=write_vvd4(pool.vertices,0x12345678,1);
    require(bytes.size()==448&&read_u32(bytes,16)==6&&read_u32(bytes,60)==352);
    // Block offset is in vertices: second block's first vertex is byte 64 + 3*48.
    require(read_u32(bytes,64+pool.blocks[1].firstVertex*48)==0x3f800000);
    source.triangleMaterials={"z","a"}; materials=prepare_smd_materials(source,SmdUvPolicy::Preserve);
    pool=assemble_vertex_pool(materials,1);
    require(pool.blocks[0].material=="z"&&pool.blocks[1].material=="a");
    rejects([&]{assemble_vertex_pool(materials,1,5);});
    rejects([&]{assemble_vertex_pool(materials,0);});
    auto bad=materials; bad[0].chunks[0].indices[0]=3;
    rejects([&]{assemble_vertex_pool(bad,1);});
    bad=materials; bad[0].chunks[0].sourceVertices.pop_back();
    rejects([&]{assemble_vertex_pool(bad,1);});
    bad=materials; bad[1].material=bad[0].material;
    rejects([&]{assemble_vertex_pool(bad,1);});
    bad=materials; bad[0].chunks[0].vertices[0].tangent[3]=0;
    rejects([&]{assemble_vertex_pool(bad,1);});
    source.bones.push_back({1,"second",0});
    source.vertices[0].weights={{0,.5},{1,.50000999}};
    rejects([&]{prepare_smd_materials(source,SmdUvPolicy::Preserve);});
}
