#include "model_toolchain/mdl_container.h"
#include "model_toolchain/binary.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc<2||argc>3) throw std::runtime_error("arguments");
    const auto result=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!result.ok()) throw std::runtime_error("fixture");
    auto doc=result.document;
    auto second=doc.models[0]; second.name="second";
    second.geometry.triangleMaterials.assign(second.geometry.triangleMaterials.size(),"second_material");
    doc.models.push_back(second);
    const auto& source=doc.models[0].geometry;
    const std::vector<BindBoneProperties> props(source.bones.size(),{0,1,"default"});
    const auto prepared=prepare_bind_model(doc,SmdUvPolicy::Preserve,props);
    BindContainerMetadata meta{"experimental.mdl","default",{"models/test/",""},0x12345678};
    const auto bytes=write_mdl49_bind_container(source,prepared,props,meta);
    if(write_mdl49_bind_container(source,prepared,props,meta,bytes.size())!=bytes)
        throw std::runtime_error("determinism/budget");
    auto reject=[](auto f) {try {f();} catch(const std::runtime_error&) {return;} throw std::runtime_error("invalid accepted");};
    reject([&]{write_mdl49_bind_container(source,prepared,props,meta,bytes.size()-1);});
    reject([&]{write_mdl49_bind_container(source,prepared,props,meta,407);});
    auto emptyDirectories=meta; emptyDirectories.directories.clear();
    const auto empty=write_mdl49_bind_container(source,prepared,props,emptyDirectories);
    if(read_u32(empty,212)||read_u32(empty,216)) throw std::runtime_error("empty directory header");
    auto invalid=meta; invalid.name=std::string(64,'a');
    reject([&]{write_mdl49_bind_container(source,prepared,props,invalid);});
    invalid=meta; invalid.surfaceProperty="";
    reject([&]{write_mdl49_bind_container(source,prepared,props,invalid);});
    auto changed=prepared; changed.boneBytes[0]^=1;
    reject([&]{write_mdl49_bind_container(source,changed,props,meta);});
    if(argc==3) {
        std::ofstream out(argv[2],std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        if(!out) throw std::runtime_error("write");
    }
}
