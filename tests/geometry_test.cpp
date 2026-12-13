#include "model_toolchain/geometry.h"
#include <stdexcept>
#include <limits>
using namespace model_toolchain;
#define require(value) do { if(!(value)) throw std::runtime_error("geometry expectation failed at line "+std::to_string(__LINE__)); } while(false)
int main(int argc,char** argv) {
    require(argc==2);
    auto document=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc");
    require(document.ok());
    auto prepared=prepare_geometry(document.document);
    require(prepared.ok());
    const auto& mesh=prepared.models.at(0).meshes.at(0);
    require(mesh.vertices.size()==4);
    require(mesh.indices==std::vector<std::uint16_t>({0,1,2,0,2,3}));
    auto repeat=prepare_geometry(document.document);
    require(repeat.models[0].meshes[0].indices==mesh.indices);
    auto split=prepare_geometry(document.document,3);
    require(split.ok()&&split.models[0].meshes.size()==2);
    for(const auto& chunk:split.models[0].meshes) require(chunk.vertices.size()==3&&chunk.indices.size()==3);
    auto changed=document.document;
    changed.models[0].geometry.vertices[3].u=0.25;
    require(prepare_geometry(changed).models[0].meshes[0].vertices.size()==5);
    changed=document.document; changed.models[0].geometry.vertices[3].nx=0.5;
    require(prepare_geometry(changed).models[0].meshes[0].vertices.size()==5);
    changed=document.document;
    changed.models[0].geometry.bones.push_back({1,"second",0});
    changed.models[0].geometry.vertices[3].weights={{1,1}};
    require(prepare_geometry(changed).models[0].meshes[0].vertices.size()==5);
    changed=document.document; changed.models[0].geometry.triangleMaterials[1]="other";
    require(prepare_geometry(changed).models[0].meshes.size()==2);
    changed=document.document; changed.models[0].geometry.vertices[0].x=std::numeric_limits<double>::quiet_NaN();
    require(!prepare_geometry(changed).ok());
    require(!prepare_geometry(document.document,2).ok());
    require(!prepare_geometry(document.document,65537).ok());
    changed=document.document; changed.models[0].geometry.vertices.pop_back();
    require(!prepare_geometry(changed).ok());
    // Exercise the actual uint16 boundary, including index 65535, without splitting triangles.
    changed=document.document; auto& geo=changed.models[0].geometry;
    const auto vertex=geo.vertices[0]; geo.vertices.clear(); geo.triangleMaterials.clear();
    for(std::size_t i=0;i<65538;++i) { auto v=vertex; v.x=double(i<65536?i:0); geo.vertices.push_back(v); }
    geo.triangles=geo.vertices.size()/3; geo.triangleMaterials.resize(geo.triangles,"material");
    auto boundary=prepare_geometry(changed); require(boundary.ok());
    require(boundary.models[0].meshes.size()==1);
    require(boundary.models[0].meshes[0].vertices.size()==65536);
    require(boundary.models[0].meshes[0].indices[65535]==65535);
    geo.vertices[65536].x=65536; geo.vertices[65537].x=65537;
    boundary=prepare_geometry(changed); require(boundary.ok());
    require(boundary.models[0].meshes.size()==2);
    require(boundary.models[0].meshes[0].vertices.size()==65535);
}
