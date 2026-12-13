#include "model_toolchain/mdl_bone.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=2) throw std::runtime_error("arguments");
    auto doc=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!doc.ok()) throw std::runtime_error("fixture");
    auto second=doc.document.models[0]; second.name="second";
    doc.document.models.push_back(second);
    const std::vector<BindBoneProperties> props(2,{0,1,"default"});
    const auto prepared=prepare_bind_model(doc.document,SmdUvPolicy::Preserve,props);
    if(prepared.stream.bodies.size()!=2||prepared.stream.vertices.size()!=6||
       prepared.lod0Usage!=std::vector<std::uint32_t>{0x400,0x400}||
       prepared.boneNameTable!=std::vector<std::uint8_t>{1,0,0,0}) throw std::runtime_error("association");
    for(std::size_t i=0;i<2;++i)
        if(read_u32(prepared.boneBytes,i*216+160)!=prepared.lod0Usage[i]) throw std::runtime_error("flags");
    const auto budget=prepared.boneBytes.size()+prepared.boneNameTable.size();
    if(prepare_bind_model(doc.document,SmdUvPolicy::Preserve,props,65536,1000000,budget).boneBytes!=prepared.boneBytes)
        throw std::runtime_error("exact budget");
    auto reject=[](auto action) { bool failed=false; try { action(); } catch(const std::runtime_error&) { failed=true; } if(!failed) throw std::runtime_error("invalid accepted"); };
    reject([&]{prepare_bind_model(doc.document,SmdUvPolicy::Preserve,props,65536,1000000,budget-1);});
    reject([&]{prepare_bind_model(doc.document,SmdUvPolicy::Preserve,props,65536,1000000,0);});
    const auto& source=doc.document.models[0].geometry;
    validate_prepared_bind_model(source,prepared,props,budget);
    reject([&]{validate_prepared_bind_model(source,prepared,props,budget-1);});
    auto changed=prepared; changed.lod0Usage[0]=0;
    reject([&]{validate_prepared_bind_model(source,changed,props);});
    changed=prepared; changed.boneNameTable[0]=0;
    reject([&]{validate_prepared_bind_model(source,changed,props);});
    changed=prepared; changed.boneBytes[160]^=1;
    reject([&]{validate_prepared_bind_model(source,changed,props);});
    changed=prepared; changed.boneBytes.pop_back();
    reject([&]{validate_prepared_bind_model(source,changed,props);});
    changed=prepared; changed.stream.vertices[0].weights={{99,1}};
    reject([&]{validate_prepared_bind_model(source,changed,props);});
    auto changedProps=props; changedProps[0].surfaceProperty="metal";
    reject([&]{validate_prepared_bind_model(source,prepared,changedProps);});
    auto changedSource=source; changedSource.skeleton[0].poses[0].x+=1;
    reject([&]{validate_prepared_bind_model(changedSource,prepared,props);});
    auto badProps=props; badProps[0].flags=0x100;
    reject([&]{prepare_bind_model(doc.document,SmdUvPolicy::Preserve,badProps);});
    auto bad=doc.document; bad.models[1].geometry.bones[1].name="other";
    reject([&]{prepare_bind_model(bad,SmdUvPolicy::Preserve,props);});
    bad=doc.document; bad.models[1].geometry.skeleton[0].poses[1].x+=1;
    reject([&]{prepare_bind_model(bad,SmdUvPolicy::Preserve,props);});
    bad=doc.document; bad.models.clear();
    reject([&]{prepare_bind_model(bad,SmdUvPolicy::Preserve,props);});
    reject([&]{prepare_bind_model(doc.document,SmdUvPolicy::Preserve,{});});
}
