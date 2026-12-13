#pragma once
#include "model_toolchain/bind_pose.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
namespace model_toolchain {
// Preserve model-space transforms while changing parents, for every source frame.
inline void enforce_hierarchy(SmdDocument& asset,const std::vector<std::pair<std::string,std::string>>& rules) {
    if(rules.empty())return;
    auto folded=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
    std::map<std::string,int> names;std::map<int,int> oldParents,parents;
    for(const auto& b:asset.bones){names.emplace(folded(b.name),b.id);oldParents[b.id]=b.parent;parents[b.id]=b.parent;}
    for(const auto& rule:rules) {
        const auto child=names.find(folded(rule.first));const auto parent=names.find(folded(rule.second));
        if(child==names.end()||(!rule.second.empty()&&parent==names.end()))throw std::runtime_error("unknown bone in forced hierarchy");
        parents[child->second]=rule.second.empty()?-1:parent->second;
    }
    std::vector<int> order;std::set<int> done,active;
    std::function<void(int)> visit=[&](int id) {
        if(done.count(id))return;
        if(!active.insert(id).second)throw std::runtime_error("forced hierarchy cycle");
        if(parents.at(id)!=-1)visit(parents.at(id));
        active.erase(id);done.insert(id);order.push_back(id);
    };
    for(const auto& b:asset.bones)visit(b.id);
    auto product=[](const BindMatrix& a,const BindMatrix& b) {
        BindMatrix out{};
        for(int r=0;r<3;++r){for(int c=0;c<3;++c)for(int k=0;k<3;++k)out[r*4+c]+=a[r*4+k]*b[k*4+c];
            out[r*4+3]=a[r*4+3];for(int k=0;k<3;++k)out[r*4+3]+=a[r*4+k]*b[k*4+3];}
        return out;
    };
    for(auto& frame:asset.skeleton) {
        std::map<int,SmdDocument::Pose> poses;for(const auto& p:frame.poses)poses.emplace(p.bone,p);
        std::map<int,BindMatrix> world;
        std::function<void(int)> build=[&](int id){
            if(world.count(id))return;
            const auto& p=poses.at(id);const auto cx=std::cos(p.rx),sx=std::sin(p.rx),cy=std::cos(p.ry),sy=std::sin(p.ry),cz=std::cos(p.rz),sz=std::sin(p.rz);
            BindMatrix local{cz*cy,cz*sy*sx-sz*cx,cz*sy*cx+sz*sx,p.x,sz*cy,sz*sy*sx+cz*cx,sz*sy*cx-cz*sx,p.y,-sy,cy*sx,cy*cx,p.z};
            const auto parent=oldParents.at(id);if(parent!=-1){build(parent);local=product(world.at(parent),local);}world[id]=local;
        };
        for(const auto& b:asset.bones)build(b.id);
        for(auto& p:frame.poses) {
            auto local=world.at(p.bone);const auto parent=parents.at(p.bone);
            if(parent!=-1) {
                const auto& m=world.at(parent);BindMatrix inverse{};
                for(int r=0;r<3;++r){for(int c=0;c<3;++c)inverse[r*4+c]=m[c*4+r];
                    for(int c=0;c<3;++c)inverse[r*4+3]-=inverse[r*4+c]*m[c*4+3];}
                local=product(inverse,local);
            }
            p.x=local[3];p.y=local[7];p.z=local[11];
            p.ry=std::asin(std::clamp(-local[8],-1.0,1.0));
            if(std::abs(local[8])>1-1e-15){p.rx=0;p.rz=std::atan2(-local[1],local[5]);}
            else{p.rx=std::atan2(local[9],local[10]);p.rz=std::atan2(local[4],local[0]);}
        }
    }
    for(auto& b:asset.bones)b.parent=parents.at(b.id);
}
}
