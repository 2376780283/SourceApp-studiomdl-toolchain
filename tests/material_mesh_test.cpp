#include "model_toolchain/material_mesh.h"
#include "model_toolchain/document.h"
#include <stdexcept>
#include <limits>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("material assertion at line "+std::to_string(__LINE__)); } while(false)
template<class F> void rejects(F f) { try { f(); } catch(const std::runtime_error&) { return; } throw std::runtime_error("expected rejection"); }
int main(int argc,char** argv) {
    require(argc==2);
    auto doc=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc"); require(doc.ok());
    const auto& source=doc.document.models.at(0).geometry;
    const auto prepared=prepare_smd_materials(source,SmdUvPolicy::FlipV);
    require(prepared.size()==1&&prepared[0].chunks.size()==1);
    const auto& chunk=prepared[0].chunks[0];
    require(chunk.vertices.size()==4&&chunk.indices==std::vector<std::uint16_t>({0,1,2,0,2,3}));
    require(chunk.sourceVertices==std::vector<std::uint32_t>({0,1,2,5}));
    require(write_vvd4(chunk.vertices,1,source.bones.size()).size()==320);
    const auto preserved=prepare_smd_materials(source,SmdUvPolicy::Preserve);
    for(std::size_t i=0;i<chunk.vertices.size();++i) {
        const auto& original=source.vertices[chunk.sourceVertices[i]];
        require((chunk.vertices[i].position==std::array<double,3>({original.x,original.y,original.z})));
        require(chunk.vertices[i].uv[1]==double(float(1-original.v)));
        require(chunk.vertices[i].tangent[3]==-preserved[0].chunks[0].vertices[i].tangent[3]);
    }
    const auto split=prepare_smd_materials(source,SmdUvPolicy::FlipV,3);
    require(split[0].chunks.size()==2&&split[0].chunks[1].sourceVertices==std::vector<std::uint32_t>({0,2,5}));
    auto changed=source; changed.triangleMaterials={"z","a"};
    const auto materials=prepare_smd_materials(changed,SmdUvPolicy::Preserve);
    require(materials.size()==2&&materials[0].material=="z"&&materials[1].material=="a");
    rejects([&]{prepare_smd_materials(changed,SmdUvPolicy::Preserve,65536,5);});
    changed=source; for(auto& v:changed.vertices) { v.nx*=2;v.ny*=2;v.nz*=2; }
    require(prepare_smd_materials(changed,SmdUvPolicy::Preserve)[0].chunks[0].vertices[0].normal==preserved[0].chunks[0].vertices[0].normal);
    changed=source; changed.vertices[0].weights={{128,1}};
    rejects([&]{prepare_smd_materials(changed,SmdUvPolicy::Preserve);});
    changed=source; changed.vertices[0].nx=std::numeric_limits<double>::quiet_NaN();
    rejects([&]{prepare_smd_materials(changed,SmdUvPolicy::Preserve);});
    changed=source; changed.triangleMaterials.pop_back();
    rejects([&]{prepare_smd_materials(changed,SmdUvPolicy::Preserve);});
    require(source.vertices.size()==6); // input document unchanged
}
