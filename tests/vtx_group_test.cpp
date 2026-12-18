#include "model_toolchain/vtx_group.h"
#include <fstream>
#include <stdexcept>
using namespace model_toolchain;
#define require(v) do { if(!(v)) throw std::runtime_error("VTX group assertion"); } while(false)
int main(int argc,char** argv) {
    require(argc==2||argc==3);
    auto doc=build_document(std::filesystem::path(argv[1])/"shared-quad/model.qc"); require(doc.ok());
    auto stream=prepare_model_stream(doc.document,SmdUvPolicy::Preserve,3);
    auto palettes=plan_palettes(stream,1,1);
    // Split into two legal batches to exercise a nonzero strip owner and vertex offset.
    auto batch=palettes[0].meshes[0].batches[0];
    PaletteBatch first{{0},{batch.vertices[0],batch.vertices[1],batch.vertices[2]},{0,1,2}};
    PaletteBatch second{{0},{batch.vertices[3],batch.vertices[4],batch.vertices[5]},{0,1,2}};
    palettes[0].meshes[0].batches={first,second};
    auto blocks=write_vtx49_groups(stream,palettes,1,1);
    require(blocks.size()==1&&blocks[0].body==0&&blocks[0].mesh==0&&blocks[0].group==0);
    const auto size=blocks[0].bytes.size(); require(size==177);
    require(write_vtx49_groups(stream,palettes,1,1,size)[0].bytes==blocks[0].bytes);
    bool rejected=false;
    try { write_vtx49_groups(stream,palettes,1,1,size-1); } catch(const std::runtime_error&) { rejected=true; }
    require(rejected);
    if(argc==3) {
        std::ofstream out(argv[2],std::ios::binary); require(bool(out));
        out.write(reinterpret_cast<const char*>(blocks[0].bytes.data()),static_cast<std::streamsize>(size)); require(bool(out));
    }
}
