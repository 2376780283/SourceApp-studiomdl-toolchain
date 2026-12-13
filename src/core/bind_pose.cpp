#include "model_toolchain/bind_pose.h"
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>
namespace model_toolchain {
std::vector<PreparedBindBone> prepare_bind_pose(const SmdDocument& source) {
    const auto count=source.bones.size();
    if(!count||count>128||source.skeleton.empty()||source.skeleton[0].time!=0||source.skeleton[0].poses.size()!=count)
        throw std::runtime_error("bind skeleton missing or outside profile");
    std::vector<PreparedBindBone> result;
    std::unordered_set<std::string> names;
    for(std::size_t i=0;i<count;++i) {
        const auto& bone=source.bones[i]; const auto& p=source.skeleton[0].poses[i];
        if(bone.id!=int(i)||bone.parent< -1||bone.parent>=int(i)||p.bone!=int(i)||bone.name.empty()||
           bone.name.size()>4096||bone.name.find('\0')!=std::string::npos||!names.insert(bone.name).second)
            throw std::runtime_error("bind hierarchy is not canonical");
        for(double v:{p.x,p.y,p.z,p.rx,p.ry,p.rz})
            if(!std::isfinite(v)||std::abs(v)>std::numeric_limits<float>::max())
                throw std::runtime_error("bind input outside finite binary32 range");
        const double sx=std::sin(p.rx/2),cx=std::cos(p.rx/2),sy=std::sin(p.ry/2),cy=std::cos(p.ry/2),sz=std::sin(p.rz/2),cz=std::cos(p.rz/2);
        const double x=sx*cy*cz-cx*sy*sz,y=cx*sy*cz+sx*cy*sz,z=cx*cy*sz-sx*sy*cz,w=cx*cy*cz+sx*sy*sz;
        BindMatrix local{1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),p.x,
                         2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),p.y,
                         2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y),p.z};
        auto global=local;
        if(bone.parent>=0) {
            const auto& parent=result[bone.parent].boneToPose;
            for(std::size_t r=0;r<3;++r) {
                for(std::size_t c=0;c<3;++c) {
                    global[r*4+c]=0;
                    for(std::size_t k=0;k<3;++k) global[r*4+c]+=parent[r*4+k]*local[k*4+c];
                }
                global[r*4+3]=parent[r*4+3];
                for(std::size_t k=0;k<3;++k) global[r*4+3]+=parent[r*4+k]*local[k*4+3];
            }
        }
        BindMatrix inverse{};
        for(std::size_t r=0;r<3;++r) {
            for(std::size_t c=0;c<3;++c) inverse[r*4+c]=global[c*4+r];
            for(std::size_t k=0;k<3;++k) inverse[r*4+3]-=inverse[r*4+k]*global[k*4+3];
        }
        for(const auto& matrix:{global,inverse}) for(double value:matrix)
            if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
                throw std::runtime_error("bind matrix outside finite binary32 range");
        result.push_back({bone.parent,{x,y,z,w},global,inverse});
    }
    return result;
}
}
