#include "model_toolchain/mdl_material.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=1&&argc!=2) throw std::runtime_error("arguments");
    const std::vector<std::string> names{"toolchain/","","Mixed\\Path"};
    const auto block=write_mdl49_directory_block(names,512);
    if(block.tableFileOffset!=512||block.directoryCount!=3||block.bytes.size()!=36)
        throw std::runtime_error("metadata");
    if(write_mdl49_directory_block(names,512,36).bytes!=block.bytes) throw std::runtime_error("determinism");
    const auto moved=write_mdl49_directory_block(names,1024);
    if(moved.bytes==block.bytes) throw std::runtime_error("file offset ignored");
    const auto empty=write_mdl49_directory_block({},512,0);
    if(!empty.bytes.empty()||empty.directoryCount!=0) throw std::runtime_error("empty list");
    auto reject=[](auto action) { bool rejected=false; try { action(); } catch(const std::runtime_error&) { rejected=true; } if(!rejected) throw std::runtime_error("invalid input accepted"); };
    reject([&]{write_mdl49_directory_block(names,512,35);});
    reject([&]{write_mdl49_directory_block(names,513);});
    reject([&]{write_mdl49_directory_block(names,0x7ffffffc);});
    reject([&]{write_mdl49_directory_block({std::string("bad\0name",8)},512);});
    reject([&]{write_mdl49_directory_block({std::string(4097,'a')},512);});
    reject([&]{write_mdl49_directory_block(std::vector<std::string>(129),512);});
    if(argc==2) { std::ofstream out(argv[1],std::ios::binary); out.write(reinterpret_cast<const char*>(block.bytes.data()),block.bytes.size()); if(!out) throw std::runtime_error("write"); }
}
