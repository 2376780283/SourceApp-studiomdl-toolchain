#include "model_toolchain/bind_pose.h"
#include <cmath>
#include <limits>
#include <stdexcept>
using namespace model_toolchain;
void near(double a,double b) { if(std::abs(a-b)>1e-10) throw std::runtime_error("bind value mismatch"); }
int main() {
    SmdDocument source;
    source.bones={{0,"root",-1},{1,"child",0}};
    const double halfPi=std::acos(-1.0)/2;
    source.skeleton={{0,{{0,10,20,30,0,0,halfPi},{1,2,0,0,halfPi,0,0}}}};
    const auto bind=prepare_bind_pose(source);
    // Parent Z rotation turns child +X translation into global +Y.
    near(bind[1].boneToPose[3],10); near(bind[1].boneToPose[7],22); near(bind[1].boneToPose[11],30);
    // Rz(90)*Rx(90), checked against explicit basis vectors.
    const double basis[9]={0,0,1,1,0,0,0,1,0};
    for(std::size_t r=0;r<3;++r) for(std::size_t c=0;c<3;++c) near(bind[1].boneToPose[r*4+c],basis[r*3+c]);
    for(const auto& bone:bind) for(std::size_t r=0;r<3;++r) {
        for(std::size_t c=0;c<3;++c) { double v=0; for(std::size_t k=0;k<3;++k) v+=bone.poseToBone[r*4+k]*bone.boneToPose[k*4+c]; near(v,r==c?1:0); }
        double translation=bone.poseToBone[r*4+3]; for(std::size_t k=0;k<3;++k) translation+=bone.poseToBone[r*4+k]*bone.boneToPose[k*4+3]; near(translation,0);
    }
    auto reject=[](const SmdDocument& bad) { bool rejected=false; try { prepare_bind_pose(bad); } catch(const std::runtime_error&) { rejected=true; } if(!rejected) throw std::runtime_error("invalid bind accepted"); };
    auto bad=source; bad.bones[0].parent=1; reject(bad);
    bad=source; bad.bones[1].name="root"; reject(bad);
    bad=source; bad.skeleton[0].poses[1].bone=0; reject(bad);
    bad=source; bad.skeleton[0].poses[1].rx=std::numeric_limits<double>::quiet_NaN(); reject(bad);
    bad=source; bad.skeleton[0].poses[0].x=std::numeric_limits<float>::max(); bad.skeleton[0].poses[0].rz=0; bad.skeleton[0].poses[1].x=std::numeric_limits<float>::max(); reject(bad);
    bad=source; bad.skeleton[0].time=1; reject(bad);
}
