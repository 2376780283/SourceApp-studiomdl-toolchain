#pragma once
#include "model_toolchain/document.h"
#include "../core/animation_math.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace model_toolchain {
// Translation-only extractLinearMotion: the curve is measured against the
// selected root, but its inverse translation applies to every root bone.
inline void extract_walk(SmdDocument& asset,int start,int requested,unsigned flags,
                         std::vector<ModelDocument::Sequence::Movement>& keys,int measurement=-1,const SmdDocument* reference=nullptr,int referenceFrame=-1,std::size_t selectedRoot=std::numeric_limits<std::size_t>::max()){
    if(measurement<0)measurement=std::min(requested,int(asset.skeleton.size())-1);
    if(measurement<start||measurement>=int(asset.skeleton.size()))throw std::runtime_error("movement measurement frame outside animation");
    const int end=std::min(requested,int(asset.skeleton.size())-1);
    if(start<0||start>=end||keys.size()>=64)throw std::runtime_error("walkframe empty segment or movement budget exceeded");
    const auto root=std::find_if(asset.bones.begin(),asset.bones.end(),[](const auto& b){return b.parent==-1;});
    if(root==asset.bones.end())throw std::runtime_error("walkframe requires root bone");
    const auto b=selectedRoot==std::numeric_limits<std::size_t>::max()?std::size_t(root-asset.bones.begin()):selectedRoot;
    if(b>=asset.bones.size()||asset.bones[b].parent!=-1)throw std::runtime_error("movement root outside top-level profile");
    auto xyz=[](const auto& p){return std::array<double,3>{p.x,p.y,p.z};};
    if(!reference){reference=&asset;referenceFrame=start;}
    if(referenceFrame<0||referenceFrame>=int(reference->skeleton.size()))throw std::runtime_error("walkalign reference frame outside animation");
    auto p0=xyz(reference->skeleton[referenceFrame].poses[b]);const auto p2=xyz(asset.skeleton[measurement].poses[b]);
    double yaw=0;
    if(flags&2048){
        const auto delta=animation_subtract(reference->skeleton[referenceFrame].poses[b],asset.skeleton[measurement].poses[b],false);
        const auto q=animation_quaternion(delta);const auto norm=std::hypot(q[2],q[3]);
        if(norm<1e-12)throw std::runtime_error("singular yaw movement projection");
        yaw=2*std::atan2(q[2]/norm,q[3]/norm);const double pi=std::acos(-1.0);while(yaw>pi)yaw-=2*pi;while(yaw<-pi)yaw+=2*pi;
        const auto midDelta=animation_subtract(reference->skeleton[referenceFrame].poses[b],asset.skeleton[(start+measurement)/2].poses[b],false);
        const auto mq=animation_quaternion(midDelta);double middle=2*std::atan2(mq[2],mq[3]);while(middle>pi)middle-=2*pi;while(middle<-pi)middle+=2*pi;
        if(middle>pi/4&&yaw<0)yaw+=2*pi;if(middle<-pi/4&&yaw>0)yaw-=2*pi;
        const auto x=p0[0];p0[0]=std::cos(yaw)*x-std::sin(yaw)*p0[1];p0[1]=std::sin(yaw)*x+std::cos(yaw)*p0[1];
    }
    const auto mid=(start+measurement)/2;const double fraction=(start+measurement)*0.5-mid;
    const auto m0=xyz(asset.skeleton[mid].poses[b]),m1=xyz(asset.skeleton[mid+1].poses[b]);
    ModelDocument::Sequence::Movement key;key.endFrame=end;key.flags=flags;key.angle=yaw*180/std::acos(-1.0);
    double d1=0,d2=0;
    for(int c=0;c<3;++c){if(flags&(64u<<c)){key.position[c]=p2[c]-p0[c];const auto middle=m0[c]*(1-fraction)+m1[c]*fraction-p0[c];d1+=middle*middle;d2+=key.position[c]*key.position[c];}}
    d1=std::sqrt(d1);d2=std::sqrt(d2);key.v0=4*d1-d2;key.v1=3*d2-4*d1;
    if(flags&4096)key.v0=key.v1=d2;
    else if(key.v0<0){key.v0=0;key.v1=2*d2;}
    else if(key.v1<0){key.v0=2*d2;key.v1=0;}
    else if(key.v0+key.v1>0.01&&std::abs(key.v0-key.v1)/(key.v0+key.v1)<0.2)key.v0=key.v1=d2;
    for(int c=0;c<3;++c)key.direction[c]=d2>0?key.position[c]/d2:0;
    for(std::size_t i=start;i<asset.skeleton.size();++i){
        const double t=std::min(1.0,double(i-start)/(end-start));const double distance=key.v0*t+0.5*(key.v1-key.v0)*t*t;
        for(std::size_t j=0;j<asset.bones.size();++j)if(asset.bones[j].parent==-1){auto& p=asset.skeleton[i].poses[j];p.x-=key.direction[0]*distance;p.y-=key.direction[1]*distance;p.z-=key.direction[2]*distance;
            if(yaw!=0){const auto x=p.x;p.x=std::cos(yaw*t)*x+std::sin(yaw*t)*p.y;p.y=-std::sin(yaw*t)*x+std::cos(yaw*t)*p.y;SmdDocument::Pose inverse{p.bone,0,0,0,0,0,-yaw*t};const auto rotated=compose_delta_pose(p,inverse,false);p.rx=rotated.rx;p.ry=rotated.ry;p.rz=rotated.rz;}}
    }
    if(!keys.empty()){
        const auto angle=keys.back().angle*std::acos(-1.0)/180;const auto x=key.position[0];key.position[0]=std::cos(angle)*x-std::sin(angle)*key.position[1];key.position[1]=std::sin(angle)*x+std::cos(angle)*key.position[1];
        const auto dx=key.direction[0];key.direction[0]=std::cos(angle)*dx-std::sin(angle)*key.direction[1];key.direction[1]=std::sin(angle)*dx+std::cos(angle)*key.direction[1];
        for(int c=0;c<3;++c)key.position[c]+=keys.back().position[c];key.angle+=keys.back().angle;
    }
    keys.push_back(key);
}
}
