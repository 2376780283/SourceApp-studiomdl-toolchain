#include "model_toolchain/animation_bounds.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/delta_pose.h"
#include "animation_math.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace model_toolchain {
BindVertexBounds sampled_animation_bounds(const SmdDocument& bind,const ModelDocument::Sequence& clip,
    const ModelVertexStream& stream,std::size_t budget,const std::vector<HitboxSet>& hitboxSets) {
    const auto base=prepare_bind_pose(bind); validate_model_stream(stream,base.size());
    if(clip.frames.empty()||clip.bones.size()!=bind.bones.size()||
       checked_multiply(clip.frames.size(),stream.vertices.size())>budget)
        throw std::runtime_error("animation bounds work budget exceeded");
    for(std::size_t b=0;b<base.size();++b)
        if(clip.bones[b].id!=bind.bones[b].id||clip.bones[b].name!=bind.bones[b].name||clip.bones[b].parent!=bind.bones[b].parent)
            throw std::runtime_error("animation bounds hierarchy differs");
    std::vector<std::pair<std::size_t,std::array<double,3>>> hitboxCorners;
    auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
    for(const auto& set:hitboxSets)for(const auto& box:set.boxes){
        std::size_t b=0;while(b<bind.bones.size()&&fold(bind.bones[b].name)!=fold(box.bone))++b;
        if(b==bind.bones.size())throw std::runtime_error("hitbox bone not found");
        for(unsigned mask=0;mask<8;++mask){std::array<double,3> point{};for(unsigned c=0;c<3;++c)point[c]=box.bounds[c+((mask&(1u<<c))?3:0)];hitboxCorners.push_back({b,point});}
    }
    if(checked_multiply(clip.frames.size(),checked_add(stream.vertices.size(),hitboxCorners.size()))>budget)
        throw std::runtime_error("animation hitbox bounds work budget exceeded");
    BindVertexBounds result; bool first=true;
    for(const auto& frame:clip.frames) {
        SmdDocument pose; pose.bones=clip.bones; pose.skeleton={frame}; pose.skeleton[0].time=0;
        for(std::size_t b=0;b<pose.bones.size();++b){
            const auto weight=clip.weights.empty()?1:clip.weights.at(b);
            if(clip.delta){auto delta=animation_scale_rotation(frame.poses[b],weight);delta.x=frame.poses[b].x*weight;delta.y=frame.poses[b].y*weight;delta.z=frame.poses[b].z*weight;pose.skeleton[0].poses[b]=compose_delta_pose(bind.skeleton[0].poses[b],delta,(clip.metadata.flags&16u)!=0);}
            else pose.skeleton[0].poses[b]=animation_interpolate(bind.skeleton[0].poses[b],frame.poses[b],weight);
        }
        const auto animated=prepare_bind_pose(pose);
        for(const auto& corner:hitboxCorners){const auto& matrix=animated[corner.first].boneToPose;
            for(unsigned r=0;r<3;++r){double value=matrix[r*4+3];for(unsigned c=0;c<3;++c)value+=matrix[r*4+c]*corner.second[c];
                if(!std::isfinite(value))throw std::runtime_error("animation hitbox bounds nonfinite");
                if(first)result.minimum[r]=result.maximum[r]=value;else {result.minimum[r]=std::min(result.minimum[r],value);result.maximum[r]=std::max(result.maximum[r],value);}}
            first=false;
        }
        for(const auto& vertex:stream.vertices) {
            std::array<double,3> value{};
            for(const auto& weight:vertex.weights) {
                const auto& inverse=base[weight.bone].poseToBone;
                const auto& matrix=animated[weight.bone].boneToPose;
                std::array<double,3> local{};
                for(std::size_t r=0;r<3;++r) {
                    local[r]=inverse[r*4+3];
                    for(std::size_t c=0;c<3;++c) local[r]+=inverse[r*4+c]*vertex.position[c];
                }
                for(std::size_t r=0;r<3;++r) {
                    double v=matrix[r*4+3];
                    for(std::size_t c=0;c<3;++c) v+=matrix[r*4+c]*local[c];
                    value[r]+=v*weight.value;
                }
            }
            for(std::size_t c=0;c<3;++c) {
                if(!std::isfinite(value[c])) throw std::runtime_error("animation bounds nonfinite");
                if(first) result.minimum[c]=result.maximum[c]=value[c];
                else {result.minimum[c]=std::min(result.minimum[c],value[c]);result.maximum[c]=std::max(result.maximum[c],value[c]);}
            }
            first=false;
        }
    }
    if(first) throw std::runtime_error("animation bounds empty");
    return result;
}
}
