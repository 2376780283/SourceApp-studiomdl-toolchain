#include "model_toolchain/mdl_bone.h"
#include "model_toolchain/binary.h"
#include <limits>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=2) throw std::runtime_error("arguments");
    auto doc=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!doc.ok()) throw std::runtime_error("fixture");
    auto& source=doc.document.models[0].geometry;
    source.bones.push_back({2,"unused",-1});
    source.skeleton[0].poses.push_back({2,0,0,0,0,0,0});
    const auto stream=prepare_model_stream(doc.document,SmdUvPolicy::Preserve);
    if(derive_lod0_bone_usage(source,stream)!=std::vector<std::uint32_t>{0x400,0x400,0}) throw std::runtime_error("mixed usage");
    auto childOnly=stream;
    for(auto& vertex:childOnly.vertices) vertex.weights={{1,1}};
    const auto usage=derive_lod0_bone_usage(source,childOnly);
    if(usage!=std::vector<std::uint32_t>{0x400,0x400,0}) throw std::runtime_error("ancestor propagation");
    std::vector<BindBoneProperties> props;
    for(auto flags:usage) props.push_back({flags,1,"default"});
    const auto bytes=write_mdl49_bind_bones(source,props);
    for(std::size_t i=0;i<usage.size();++i)
        if(read_u32(bytes,i*216+160)!=usage[i]) throw std::runtime_error("serialized flags");
    auto reject=[&](const ModelVertexStream& bad) { bool failed=false; try { derive_lod0_bone_usage(source,bad); } catch(const std::runtime_error&) { failed=true; } if(!failed) throw std::runtime_error("invalid accepted"); };
    auto bad=stream; bad.vertices[0].weights={{3,1}}; reject(bad);
    bad=stream; bad.vertices[0].weights={{0,std::numeric_limits<double>::quiet_NaN()}}; reject(bad);
    bad=stream; bad.vertices[0].weights={{0,0},{1,1}}; reject(bad);
    bad=stream; bad.bodies[0].vertexByteOffset=48; reject(bad);
}
