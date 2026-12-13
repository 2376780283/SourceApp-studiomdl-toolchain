#pragma once
#include "model_toolchain/delta_pose.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
namespace model_toolchain {
using AnimationQuaternion=std::array<double,4>;
inline AnimationQuaternion animation_quaternion(const SmdDocument::Pose& p){
 const auto a=std::sin(p.rx/2),b=std::cos(p.rx/2),c=std::sin(p.ry/2),d=std::cos(p.ry/2),e=std::sin(p.rz/2),f=std::cos(p.rz/2);
 return {a*d*f-b*c*e,b*c*f+a*d*e,b*d*e-a*c*f,b*d*f+a*c*e};
}
inline SmdDocument::Pose animation_euler(AnimationQuaternion q,int bone){
 const auto length=std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);for(auto& v:q)v/=length;
 const auto x=q[0],y=q[1],z=q[2],w=q[3],s=2*(w*y-z*x);
 SmdDocument::Pose p{bone,0,0,0,0,0,0};
 if(std::abs(s)>1-1e-15){p.ry=std::copysign(std::acos(-1.0)/2,s);p.rz=std::atan2(2*(w*z-x*y),1-2*(x*x+z*z));}
 else{p.rx=std::atan2(2*(w*x+y*z),1-2*(x*x+y*y));p.ry=std::asin(std::clamp(s,-1.0,1.0));p.rz=std::atan2(2*(w*z+x*y),1-2*(y*y+z*z));}return p;
}
inline SmdDocument::Pose animation_interpolate(const SmdDocument::Pose& a,const SmdDocument::Pose& b,double t){
 auto q=animation_quaternion(a),r=animation_quaternion(b);double dot=0;for(unsigned i=0;i<4;++i)dot+=q[i]*r[i];
 if(dot<0){for(auto& v:r)v=-v;dot=-dot;}
 double left=1-t,right=t;
 if(1-dot>0.000001){const auto angle=std::acos(std::clamp(dot,-1.0,1.0)),s=std::sin(angle);left=std::sin((1-t)*angle)/s;right=std::sin(t*angle)/s;}
 for(unsigned i=0;i<4;++i)q[i]=left*q[i]+right*r[i];auto out=animation_euler(q,a.bone);
 out.x=a.x+(b.x-a.x)*t;out.y=a.y+(b.y-a.y)*t;out.z=a.z+(b.z-a.z)*t;return out;
}
inline SmdDocument::Pose animation_scale_rotation(const SmdDocument::Pose& p,double scale){
 auto q=animation_quaternion(p);const auto sinom=std::min(1.0,std::sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]));
 const auto sine=std::sin(std::asin(sinom)*scale),factor=sine/(sinom+std::numeric_limits<float>::epsilon());
 for(unsigned i=0;i<3;++i)q[i]*=factor;q[3]=std::copysign(std::sqrt(std::max(0.0,1-sine*sine)),q[3]);
 return animation_euler(q,p.bone);
}
inline SmdDocument::Pose animation_subtract(const SmdDocument::Pose& reference,const SmdDocument::Pose& value,bool post){
 auto q=animation_quaternion(reference);for(unsigned i=0;i<3;++i)q[i]=-q[i];auto inverse=animation_euler(q,reference.bone);
 inverse.x=-reference.x;inverse.y=-reference.y;inverse.z=-reference.z;
 auto out=compose_delta_pose(inverse,value,post);
 if(!post){out.x=-out.x;out.y=-out.y;out.z=-out.z;}return out;
}
}
