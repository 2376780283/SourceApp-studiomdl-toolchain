#include "model_toolchain/mdl_material.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=2&&argc!=3) throw std::runtime_error("arguments");
    auto doc=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc");
    if(!doc.ok()) throw std::runtime_error("fixture");
    doc.document.models[0].geometry.triangleMaterials={"materials/first","second"};
    auto stream=prepare_model_stream(doc.document,SmdUvPolicy::Preserve);
    const auto block=write_mdl49_material_block(stream,1);
    if(block.textureOffset!=0||block.textureCount!=2||block.skinOffset!=152||block.skinReferenceCount!=2)
        throw std::runtime_error("metadata");
    if(write_mdl49_material_block(stream,1,block.bytes.size()).bytes!=block.bytes) throw std::runtime_error("determinism");
    bool rejected=false;
    try { write_mdl49_material_block(stream,1,block.bytes.size()-1); } catch(const std::runtime_error&) { rejected=true; }
    if(!rejected) throw std::runtime_error("budget");
    // Rename both material registry and source block so stream validation remains valid.
    stream.materials[0]=std::string("bad\0name",8);
    stream.bodies[0].blocks[0].material=stream.materials[0];
    rejected=false;
    try { write_mdl49_material_block(stream,1); } catch(const std::runtime_error&) { rejected=true; }
    if(!rejected) throw std::runtime_error("embedded NUL");
    if(argc==3) { std::ofstream file(argv[2],std::ios::binary); file.write(reinterpret_cast<const char*>(block.bytes.data()),block.bytes.size()); if(!file) throw std::runtime_error("write"); }
}
