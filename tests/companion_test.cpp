#include "model_toolchain/vtx.h"
#include "model_toolchain/vvd.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=4) throw std::runtime_error("expected fixtures VVD VTX");
    auto doc=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!doc.ok()) throw std::runtime_error("fixture failed");
    auto body=doc.document.models[0]; body.name="second";
    doc.document.models.push_back(body);
    const auto stream=prepare_model_stream(doc.document,SmdUvPolicy::Preserve);
    const auto palettes=plan_palettes(stream,2,2);
    const auto vvd=write_vvd4(stream.vertices,0x1234abcd,2);
    const auto vtx=write_vtx7(stream,palettes,2,2,0x1234abcd);
    for(const auto& output:std::vector<std::pair<const char*,const std::vector<std::uint8_t>*>>{{argv[2],&vvd},{argv[3],&vtx}}) {
        std::ofstream file(output.first,std::ios::binary);
        file.write(reinterpret_cast<const char*>(output.second->data()),static_cast<std::streamsize>(output.second->size()));
        if(!file) throw std::runtime_error("fixture write failed");
    }
}
