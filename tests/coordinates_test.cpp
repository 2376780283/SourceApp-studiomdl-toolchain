#include "model_toolchain/coordinates.h"
#include "model_toolchain/bind_pose.h"
#include <cmath>
#include <limits>
#include <stdexcept>
using namespace model_toolchain;
void need(bool v){if(!v)throw std::runtime_error("coordinate contract");}
int main(int argc,char** argv) {
    need(argc==2);
    const auto built=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc"); need(built.ok());
    auto doc=built.document;
    auto& source=doc.models[0].geometry;
    source.skeleton[0].poses[0].rx=0.3; source.skeleton[0].poses[0].ry=-0.4;
    const auto before=prepare_bind_pose(source);
    const auto rotated=rotate_document_z90(doc);
    const auto after=prepare_bind_pose(rotated.models[0].geometry);
    for(std::size_t b=0;b<before.size();++b) {
        const auto& a=before[b].boneToPose; const auto& z=after[b].boneToPose;
        for(std::size_t c=0;c<4;++c) {need(std::abs(z[c]+a[4+c])<1e-12);need(std::abs(z[4+c]-a[c])<1e-12);need(std::abs(z[8+c]-a[8+c])<1e-12);}
    }
    const auto& v=source.vertices[0]; const auto& r=rotated.models[0].geometry.vertices[0];
    need(r.x==-v.y&&r.y==v.x&&r.nx==-v.ny&&r.ny==v.nx&&r.u==v.u&&r.v==v.v);
    for(std::size_t s=0;s<doc.sequences.size();++s)
        for(std::size_t f=0;f<doc.sequences[s].frames.size();++f) {
            const auto& a=doc.sequences[s].frames[f].poses[0]; const auto& z=rotated.sequences[s].frames[f].poses[0];
            need(z.x==-a.y&&z.y==a.x&&std::abs(z.rz-a.rz-1.5707963267948966)<1e-12);
        }
    auto reject=[&](auto input){try{rotate_document_z90(input);}catch(const std::runtime_error&){return;}throw std::runtime_error("invalid accepted");};
    auto bad=doc; bad.models[0].geometry.vertices[0].x=std::numeric_limits<double>::infinity(); reject(bad);
    bad=doc; bad.models[0].geometry.skeleton[0].poses.pop_back(); reject(bad);
    bad=doc; bad.sequences[0].bones[0].name="different"; reject(bad);
    auto round=doc; for(int i=0;i<4;++i) round=rotate_document_z90(round);
    need(std::abs(round.models[0].geometry.vertices[0].x-v.x)<1e-12);
}
