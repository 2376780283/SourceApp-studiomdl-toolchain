#include "model_toolchain/animation_block.h"
#include "model_toolchain/binary.h"
#include <stdexcept>
using namespace model_toolchain;
void need(bool v){if(!v)throw std::runtime_error("animation block contract");}
int main(int argc,char** argv) {
    need(argc==2); auto doc=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc"); need(doc.ok());
    auto clips=doc.document.sequences; clips.push_back(clips[0]); clips[1].name="second"; clips[1].loop=true;
    clips[1].frames[0].poses[0].x+=10;
    const auto& bind=doc.document.models[0].geometry;
    const auto block=write_animation_block(bind,clips,512);
    need(block.count==2&&block.sequenceOffset==200);
    for(std::size_t i=0;i<2;++i) {
        const auto a=i*100,s=200+i*212;
        need(read_u32(block.bytes,a)==0u-static_cast<std::uint32_t>(512+a));
        need(read_u32(block.bytes,s)==0u-static_cast<std::uint32_t>(512+s));
        need(read_u32(block.bytes,a+12)==i);
        const auto blend=s+read_u32(block.bytes,s+60); need(block.bytes[blend]==i&&block.bytes[blend+1]==0);
        need(read_u32(block.bytes,a+56)>0);
    }
    need(write_animation_block(bind,clips,512,block.bytes.size()).bytes==block.bytes);
    auto reject=[&](auto f){try{f();}catch(const std::runtime_error&){return;}throw std::runtime_error("invalid accepted");};
    reject([&]{write_animation_block(bind,clips,512,block.bytes.size()-1);});
    reject([&]{write_animation_block(bind,clips,513);});
    auto duplicate=clips; duplicate[1].name=duplicate[0].name;
    reject([&]{write_animation_block(bind,duplicate,512);});
    reject([&]{write_animation_block(bind,clips,0x7ffffffc);});
}
