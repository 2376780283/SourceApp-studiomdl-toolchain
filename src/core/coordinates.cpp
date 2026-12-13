#include "model_toolchain/coordinates.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/binary.h"
#include <cmath>
#include <limits>
#include <stdexcept>
namespace model_toolchain {
namespace {
constexpr double halfPi=1.57079632679489661923;
void finite(double value) {
    if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
        throw std::runtime_error("coordinate outside finite binary32 range");
}
void frames(std::vector<SmdDocument::Frame>& values,const std::vector<SmdDocument::Bone>& bones,bool inverse,bool delta=false) {
    int previous=-1;
    for(auto& frame:values) {
        if(frame.time<=previous||frame.poses.size()!=bones.size()) throw std::runtime_error("coordinate frames invalid");
        previous=frame.time;
        for(std::size_t i=0;i<bones.size();++i) {
            auto& p=frame.poses[i];
            if(p.bone!=static_cast<int>(i)) throw std::runtime_error("coordinate poses not canonical");
            for(double v:{p.x,p.y,p.z,p.rx,p.ry,p.rz}) finite(v);
            if(bones[i].parent==-1) {
                const auto x=p.x; p.x=inverse?p.y:-p.y; p.y=inverse?-x:x;
                if(!delta)p.rz+=inverse?-halfPi:halfPi; finite(p.rz);
            }
        }
    }
}
}
static ModelDocument rotate_document(const ModelDocument& source,bool inverse) {
    if(source.models.empty()||source.models.size()>128) throw std::runtime_error("coordinate bodies invalid");
    // Validate before making a potentially large copy.
    const auto& master=source.models.front().geometry.bones;
    std::size_t retained=0;
    for(const auto& model:source.models) {
        prepare_bind_pose(model.geometry);
        if(model.geometry.bones.size()!=master.size()) throw std::runtime_error("coordinate body hierarchy differs");
        for(std::size_t i=0;i<master.size();++i)
            if(model.geometry.bones[i].name!=master[i].name||model.geometry.bones[i].parent!=master[i].parent)
                throw std::runtime_error("coordinate body hierarchy differs");
        retained=checked_add(retained,model.geometry.vertices.size());
        retained=checked_add(retained,checked_multiply(model.geometry.skeleton.size(),master.size()));
    }
    for(const auto& sequence:source.sequences) {
        if(sequence.bones.size()!=master.size()||sequence.frames.empty()) throw std::runtime_error("coordinate sequence hierarchy differs");
        for(std::size_t i=0;i<master.size();++i)
            if(sequence.bones[i].id!=master[i].id||sequence.bones[i].name!=master[i].name||sequence.bones[i].parent!=master[i].parent)
                throw std::runtime_error("coordinate sequence hierarchy differs");
    }
    for(const auto& sequence:source.sequences)
        retained=checked_add(retained,checked_multiply(sequence.frames.size(),master.size()));
    if(retained>1000000) throw std::runtime_error("coordinate retained budget exceeded");
    auto result=source;
    for(auto& model:result.models) {
        auto& geometry=model.geometry;
        for(auto& v:geometry.vertices) {
            for(double n:{v.x,v.y,v.z,v.nx,v.ny,v.nz}) finite(n);
            const auto x=v.x,nx=v.nx; v.x=inverse?v.y:-v.y; v.y=inverse?-x:x;
            v.nx=inverse?v.ny:-v.ny; v.ny=inverse?-nx:nx;
        }
        frames(geometry.skeleton,geometry.bones,inverse);
        prepare_bind_pose(geometry);
    }
    for(auto& sequence:result.sequences){
        frames(sequence.frames,sequence.bones,inverse,sequence.delta);
        for(auto& key:sequence.movements){
            key.flags=(key.flags&~192u)|((key.flags&64u)<<1)|((key.flags&128u)>>1);
            for(auto* vector:{&key.direction,&key.position}){const auto x=(*vector)[0];(*vector)[0]=inverse?(*vector)[1]:-(*vector)[1];(*vector)[1]=inverse?-x:x;}
        }
    }
    return result;
}
ModelDocument rotate_document_z90(const ModelDocument& source) {return rotate_document(source,false);}
ModelDocument unrotate_document_z90(const ModelDocument& source) {return rotate_document(source,true);}
}
