#include "model_toolchain/vtx.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("VTX assertion"); } while(false)
int main(int argc,char** argv) {
    require(argc==2||argc==3);
    auto doc=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc"); require(doc.ok());
    auto second=doc.document.models[0]; second.name="second";
    doc.document.models.push_back(second);
    // Two material meshes in the second body.
    doc.document.models[1].geometry.triangleMaterials[1]="other";
    auto stream=prepare_model_stream(doc.document,SmdUvPolicy::Preserve);
    auto palettes=plan_palettes(stream,1,1);
    const auto original=stream.bodies[0].blocks[0].indices;
    auto& indices=stream.bodies[0].blocks[0].indices; indices.clear();
    for(std::size_t i=0;i<16385;++i) indices.insert(indices.end(),original.begin(),original.end());
    const auto batch=palettes[0].meshes[0].batches[0];
    palettes[0].meshes[0].batches.assign(16385,batch);
    const auto bytes=write_vtx7(stream,palettes,1,1,0x89abcdef);
    require(write_vtx7(stream,palettes,1,1,0x89abcdef,bytes.size())==bytes);
    bool rejected=false;
    try { write_vtx7(stream,palettes,1,1,0,bytes.size()-1); } catch(const std::runtime_error&) { rejected=true; }
    require(rejected);
    if(argc==3) {
        std::ofstream out(argv[2],std::ios::binary); require(bool(out));
        out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size())); require(bool(out));
    }
}
