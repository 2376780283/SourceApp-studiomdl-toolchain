#include "model_toolchain/mdl_bone.h"
#include "model_toolchain/binary.h"
#include <cstring>
#include <cmath>
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=1&&argc!=2) throw std::runtime_error("arguments");
    SmdDocument source;
    source.bones={{0,"root",-1},{1,"child",0}};
    source.skeleton={{0,{{0,10,20,30,0,0,std::acos(-1.0)/2},{1,2,0,0,0,0,0}}}};
    const std::vector<BindBoneProperties> props{{0x100,1,"default"},{0x100,1,"metal"}};
    const auto bytes=write_mdl49_bind_bones(source,props);
    if(write_mdl49_bind_bones(source,props,bytes.size())!=bytes) throw std::runtime_error("determinism");
    auto reject=[](auto action) { bool failed=false; try { action(); } catch(const std::runtime_error&) { failed=true; } if(!failed) throw std::runtime_error("invalid accepted"); };
    reject([&]{write_mdl49_bind_bones(source,props,bytes.size()-1);});
    reject([&]{write_mdl49_bind_bones(source,{});});
    auto bad=props; bad[1].surfaceProperty=std::string("bad\0name",8);
    reject([&]{write_mdl49_bind_bones(source,bad);});
    auto rotated=source;
    rotated.skeleton[0].poses[0].rz=4; // cos(2) < 0; alignment must flip all four values
    const auto aligned=write_mdl49_bind_bones(rotated,props);
    auto bits=read_u32(aligned,56); float w; std::memcpy(&w,&bits,4);
    if(w<=0||std::abs(w+std::cos(2.0))>1e-6) throw std::runtime_error("quaternion hemisphere");
    const auto table=write_mdl49_bone_name_table(source);
    if(table!=std::vector<std::uint8_t>{1,0,0,0}) throw std::runtime_error("name order");
    if(write_mdl49_bone_name_table(source,4)!=table) throw std::runtime_error("lookup determinism");
    reject([&]{write_mdl49_bone_name_table(source,3);});
    auto names=source; names.bones[0].name="Child";
    reject([&]{write_mdl49_bone_name_table(names);});
    names=source; names.bones[0].name="\xc3\xa9";
    reject([&]{write_mdl49_bone_name_table(names);});
    names=source; names.bones[0].name="zRoot"; names.bones[1].name="Alpha";
    if(write_mdl49_bone_name_table(names)!=table) throw std::runtime_error("ASCII folding");
    if(argc==2) { std::ofstream file(argv[1],std::ios::binary); file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size()); if(!file) throw std::runtime_error("write"); }
}
