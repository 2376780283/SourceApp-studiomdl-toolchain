#include "model_toolchain/mdl_layout.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=2&&argc!=3) throw std::runtime_error("arguments");
    auto doc=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!doc.ok()) throw std::runtime_error("fixture");
    auto body=doc.document.models[0]; body.name="second"; doc.document.models.push_back(body);
    auto stream=prepare_model_stream(doc.document,SmdUvPolicy::Preserve);
    const auto bytes=write_mdl49_body_block(stream,2);
    if(write_mdl49_body_block(stream,2,bytes.size())!=bytes) throw std::runtime_error("determinism");
    bool rejected=false;
    try { write_mdl49_body_block(stream,2,bytes.size()-1); } catch(const std::runtime_error&) { rejected=true; }
    if(!rejected) throw std::runtime_error("budget");
    const auto legacy=write_mdl49_body_block(stream,2,64*1024*1024,MdlModelProfile::Legacy148);
    if(legacy.size()+16!=bytes.size()) throw std::runtime_error("legacy model stride");
    if(write_mdl49_body_block(stream,2,legacy.size(),MdlModelProfile::Legacy148)!=legacy)
        throw std::runtime_error("legacy determinism");
    rejected=false;
    try {write_mdl49_body_block(stream,2,64*1024*1024,static_cast<MdlModelProfile>(99));}
    catch(const std::runtime_error&){rejected=true;}
    if(!rejected) throw std::runtime_error("invalid profile accepted");
    stream.bodies[1].name=std::string(64,'x'); rejected=false;
    try { write_mdl49_body_block(stream,2); } catch(const std::runtime_error&) { rejected=true; }
    if(!rejected) throw std::runtime_error("name truncation");
    if(argc==3) { std::ofstream file(argv[2],std::ios::binary); file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size()); if(!file) throw std::runtime_error("write"); }
}
