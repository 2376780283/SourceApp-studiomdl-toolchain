#include "model_toolchain/animated_group.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/animation_bounds.h"
#include <fstream>
#include <cmath>
#include <stdexcept>
using namespace model_toolchain;
void need(bool v){if(!v)throw std::runtime_error("animated group contract");}
int main(int argc,char** argv) {
    need(argc==2||argc==3); auto built=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc"); need(built.ok());
    auto doc=built.document; auto& clip=doc.sequences[0]; clip.frames.clear();
    for(int f=0;f<300;++f) {auto frame=doc.models[0].geometry.skeleton[0];frame.time=f;frame.poses[0].x+=f*0.01;frame.poses[1].rz+=f*0.002;clip.frames.push_back(frame);}
    const std::vector<BindBoneProperties> props(2,{0,1,"default"});
    const BindContainerMetadata meta{"animated.mdl","default",{},0x12345678,MdlModelProfile::Legacy148};
    const auto stream=prepare_model_stream(doc,SmdUvPolicy::FlipV);
    auto translated=clip; translated.frames={doc.models[0].geometry.skeleton[0]};
    for(auto& p:translated.frames[0].poses) if(doc.models[0].geometry.bones[p.bone].parent==-1) p.x+=5;
    const auto bounds=sampled_animation_bounds(doc.models[0].geometry,translated,stream);
    need(std::abs(bounds.minimum[0]-stream.bindBounds.minimum[0]-5)<1e-6);
    bool limited=false;try{sampled_animation_bounds(doc.models[0].geometry,translated,stream,0);}catch(const std::runtime_error&){limited=true;}need(limited);
    const auto result=write_experimental_animated_group(doc,props,meta,true,2);
    need(read_u32(result.mdl,180)==1&&read_u32(result.mdl,188)==1);
    const auto animation=read_u32(result.mdl,184);need(read_u32(result.mdl,animation+16)==300);
    need(read_u32(result.mdl,animation)==0u-animation);
    const auto body=read_u32(result.mdl,236); const auto model=body+read_u32(result.mdl,body+12);
    need(read_u32(result.mdl,model+76)==148);
    const auto bones=read_u32(result.mdl,160); need(read_u32(result.mdl,bones+76)!=0);
    const auto total=result.mdl.size()+result.vvd.size()+result.vtx.size();
    need(write_experimental_animated_group(doc,props,meta,true,2,total).mdl==result.mdl);
    bool failed=false;try{write_experimental_animated_group(doc,props,meta,true,2,total-1);}catch(const std::runtime_error&){failed=true;} need(failed);
    if(argc==3) {std::ofstream out(argv[2],std::ios::binary);out.write(reinterpret_cast<const char*>(result.mdl.data()),result.mdl.size());need(bool(out));}
}
