#include "model_toolchain/bind_group.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=2&&argc!=5) throw std::runtime_error("arguments");
    auto doc=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!doc.ok()) throw std::runtime_error("fixture");
    auto second=doc.document.models[0]; second.name="second";
    second.geometry.triangleMaterials.assign(second.geometry.triangleMaterials.size(),"second_material");
    doc.document.models.push_back(second);
    const auto& source=doc.document.models[0].geometry;
    const std::vector<BindBoneProperties> props(source.bones.size(),{0,1,"default"});
    const auto prepared=prepare_bind_model(doc.document,SmdUvPolicy::Preserve,props);
    const BindContainerMetadata meta{"experimental.mdl","default",{"models/test/"},0x1234abcd};
    const auto group=write_experimental_bind_group(source,prepared,props,meta,2);
    const auto size=group.mdl.size()+group.vvd.size()+group.vtx.size();
    const auto exact=write_experimental_bind_group(source,prepared,props,meta,2,size);
    if(exact.mdl!=group.mdl||exact.vvd!=group.vvd||exact.vtx!=group.vtx) throw std::runtime_error("determinism");
    auto reject=[](auto f){try{f();}catch(const std::runtime_error&){return;}throw std::runtime_error("invalid accepted");};
    reject([&]{write_experimental_bind_group(source,prepared,props,meta,2,size-1);});
    reject([&]{write_experimental_bind_group(source,prepared,props,meta,0);});
    reject([&]{write_experimental_bind_group(source,prepared,props,meta,129);});
    reject([&]{write_experimental_bind_group(source,prepared,props,meta,2,0);});
    if(argc==5) {
        const std::vector<std::uint8_t>* files[]={&group.mdl,&group.vvd,&group.vtx};
        for(int i=0;i<3;++i) {
            std::ofstream out(argv[i+2],std::ios::binary);
            out.write(reinterpret_cast<const char*>(files[i]->data()),static_cast<std::streamsize>(files[i]->size()));
            if(!out) throw std::runtime_error("write");
        }
    }
}
