#include "model_toolchain/document.h"
#include "model_toolchain/bind_pose.h"
#include "movement.h"
#include "../core/animation_math.h"
#include "model_toolchain/delta_pose.h"
#include "bone_hierarchy.h"
#include <algorithm>
#include <map>
#include <set>
#include <limits>
#include <cmath>
#include <functional>
#include <stdexcept>

namespace model_toolchain {
bool DocumentResult::ok() const {
    return std::none_of(diagnostics.begin(), diagnostics.end(), [](const Diagnostic& d) { return d.severity == "error"; });
}
DocumentResult build_document(const std::filesystem::path& entry, std::size_t maxIncludeDepth,const ProjectSearchOptions& search) {
    DocumentResult result;
    const auto checked = check_qc(entry, maxIncludeDepth, search);
    result.diagnostics = checked.diagnostics;
    if (!checked.ok()) return result;
    result.document.modelName = checked.project.modelName;
    result.document.surfaceProperty = checked.project.surfaceProperty;
    result.document.jointSurfaceProperties = checked.project.jointSurfaceProperties;
    result.document.jointContents = checked.project.jointContents;
    result.document.headerFlags = checked.project.headerFlags;
    result.document.contents = checked.project.contents;
    result.document.poseParameters = checked.project.poseParameters;
    result.document.headerMetadata = checked.project.headerMetadata;
    result.document.textureGroups = checked.project.textureGroups;
    result.document.materialRenames = checked.project.materialRenames;
    result.document.attachments = checked.project.attachments;
    result.document.boneMerges = checked.project.boneMerges;
    result.document.boneSaveFrames = checked.project.boneSaveFrames;
    result.document.screenAlignedBones = checked.project.screenAlignedBones;
    result.document.hitboxSets = checked.project.hitboxSets;
    for(auto& set:result.document.hitboxSets)for(auto& box:set.boxes)
        for(const auto& rename:checked.project.boneRenames) {
            auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
            if(fold(box.bone)==fold(rename.first)){box.bone=rename.second;break;}
        }
    for (const auto& directory : checked.project.materialDirectories)
        result.document.materials.push_back({directory});
    std::map<std::filesystem::path, SmdDocument> assets;
    try {
        std::map<std::size_t,std::size_t> sourceModels;
        std::size_t sourceIndex=0;
        std::vector<std::optional<SmdDocument>> processedAnimations(checked.project.sources.size());
        std::vector<bool> processedDelta(checked.project.sources.size(),false);
        std::size_t retainedVertices=0, retainedPoses=0;
        for (const auto& source : checked.project.sources) {
            const auto& path = source.resolvedPath;
            if (!assets.count(path)) {
                auto parsed=parse_smd(path,result.diagnostics);
                if (!result.ok()) return result;
                if(checked.project.checkNormalizedUvs)for(const auto& vertex:parsed.vertices){
                    // Source v1support reads float32 UVs then flips V using 1.0 - v.
                    const auto u=static_cast<float>(vertex.u);
                    const auto v=static_cast<float>(1.0-static_cast<float>(vertex.v));
                    if(u<0||u>1||v<0||v>1){
                        result.diagnostics.push_back({"error","$checkuv 0to1: UV outside [0,1]",path.string(),0,0});
                        return result;
                    }
                }
                auto scaled=[&](double value) {
                    value*=source.loadScale;
                    if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
                        throw std::runtime_error("scaled source coordinate outside binary32 range");
                    return value;
                };
                for(auto& vertex:parsed.vertices) {vertex.x=scaled(vertex.x);vertex.y=scaled(vertex.y);vertex.z=scaled(vertex.z);}
                for(auto& frame:parsed.skeleton)for(auto& pose:frame.poses) {
                    pose.x=scaled(pose.x);pose.y=scaled(pose.y);pose.z=scaled(pose.z);
                }
                auto folded=[](std::string value) {for(auto& c:value)if(c>='A'&&c<='Z')c+=32;return value;};
                std::set<std::string> names;
                for(auto& bone:parsed.bones) {
                    for(const auto& rename:checked.project.boneRenames)
                        if(folded(bone.name)==folded(rename.first)){bone.name=rename.second;break;}
                    if(!names.insert(folded(bone.name)).second)throw std::runtime_error("bone rename creates duplicate name");
                }
                assets.emplace(path,std::move(parsed));
            }
            auto asset=assets.at(path);
            if(source.frameRange){
                const auto first=std::max((*source.frameRange)[0],asset.skeleton.front().time);
                const auto last=std::min((*source.frameRange)[1],asset.skeleton.back().time);
                if(last<first)throw std::runtime_error("end frame before start frame");
                std::vector<SmdDocument::Frame> frames;
                for(const auto& frame:asset.skeleton)if(frame.time>=first&&frame.time<=last){
                    if(frame.time-first!=int(frames.size()))throw std::runtime_error("frame range contains missing source frame");
                    frames.push_back(frame);frames.back().time-=first;
                }
                if(frames.empty()||frames.size()!=std::size_t(last-first)+1)throw std::runtime_error("frame range contains missing source frame");
                asset.skeleton=std::move(frames);asset.frames=asset.skeleton.size();
            }
            // Bake per-reference Source root adjustment into art space. The writer
            // subsequently applies its standard +90 Z rotation exactly once.
            const auto rx=source.rotation[0],ry=source.rotation[1],rz=source.rotation[2]-std::acos(-1.0)/2;
            const auto cx=std::cos(rx),sx=std::sin(rx),cy=std::cos(ry),sy=std::sin(ry),cz=std::cos(rz),sz=std::sin(rz);
            auto rotate=[&](double x,double y,double z) {
                const auto a=x,b=cx*y-sx*z,c=sx*y+cx*z;
                const auto d=cy*a+sy*c,e=b,f=-sy*a+cy*c;
                return std::array<double,3>{cz*d-sz*e,sz*d+cz*e,f};
            };
            for(auto& vertex:asset.vertices) {
                const auto p=rotate(vertex.x-source.adjustment[0],vertex.y-source.adjustment[1],vertex.z-source.adjustment[2]);
                const auto n=rotate(vertex.nx,vertex.ny,vertex.nz);
                vertex.x=p[0];vertex.y=p[1];vertex.z=p[2];vertex.nx=n[0];vertex.ny=n[1];vertex.nz=n[2];
            }
            for(auto& frame:asset.skeleton)for(auto& pose:frame.poses)
                if(std::find_if(asset.bones.begin(),asset.bones.end(),[&](const auto& bone){return bone.id==pose.bone;})->parent==-1) {
                    const auto p=rotate(pose.x-(source.delta?0:source.adjustment[0]),pose.y-(source.delta?0:source.adjustment[1]),pose.z-(source.delta?0:source.adjustment[2]));
                    const SmdDocument::Pose rotation{pose.bone,0,0,0,rx,ry,rz};
                    if(!source.delta)pose=compose_delta_pose(pose,rotation,false);pose.x=p[0];pose.y=p[1];pose.z=p[2];
                }
            enforce_hierarchy(asset,checked.project.boneHierarchy);
            const auto motionRoot=[&](){
                auto fold=[](std::string name){for(auto& c:name)if(c>='A'&&c<='Z')c+=32;return name;};
                const auto& requested=checked.project.motionRoot;
                const auto found=std::find_if(asset.bones.begin(),asset.bones.end(),[&](const auto& bone){return requested.empty()?bone.parent==-1:fold(bone.name)==fold(requested);});
                if(found==asset.bones.end()||found->parent!=-1)throw std::runtime_error("$root requires existing top-level bone in every source");
                return std::size_t(found-asset.bones.begin());
            }();
            double fps=source.fps;bool delta=source.delta;auto metadata=source.metadata;
            std::vector<std::vector<double>> rotations,positions;
            for(std::size_t w=0;w<checked.project.weightLists.size();++w){
                std::vector<double> r(asset.bones.size(),-1),p(asset.bones.size(),-1);
                for(std::size_t b=0;b<asset.bones.size();++b){
                    if(asset.bones[b].parent==-1)r[b]=p[b]=w?0:1;
                    // Descendants inherit after explicit entries have been applied.
                }
                std::vector<AnimationWeightList::Entry> entries;
                if(w)for(const auto& entry:checked.project.weightLists[0].entries){
                    auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
                    auto found=std::find_if(asset.bones.begin(),asset.bones.end(),[&](const auto& b){return fold(b.name)==fold(entry.bone);});
                    if(found!=asset.bones.end()&&found->parent!=-1)entries.push_back(entry);
                }
                entries.insert(entries.end(),checked.project.weightLists[w].entries.begin(),checked.project.weightLists[w].entries.end());
                for(const auto& entry:entries){
                    auto fold=[](std::string s){for(auto& c:s)if(c>='A'&&c<='Z')c+=32;return s;};
                    std::size_t b=0;while(b<asset.bones.size()&&fold(asset.bones[b].name)!=fold(entry.bone))++b;
                    if(b==asset.bones.size())throw std::runtime_error("weightlist bone not found");r[b]=entry.rotation;p[b]=entry.position;
                }
                for(std::size_t b=0;b<asset.bones.size();++b)if(r[b]<0){const auto parent=asset.bones[b].parent;if(parent<0||std::size_t(parent)>=b)throw std::runtime_error("weightlist hierarchy order");r[b]=r[parent];p[b]=p[parent];}
                rotations.push_back(std::move(r));positions.push_back(std::move(p));
            }
            auto weights=rotations[0],positionWeights=positions[0];
            if(delta&&!checked.project.boneHierarchy.empty())throw std::runtime_error("Delta hierarchy editing unsupported");
            if(source.kind!="body"&&source.lockedMotionAxes){
                if(delta)throw std::runtime_error("Delta global channel locking outside profile");
                auto toEngine=[](SmdDocument::Pose pose){const auto x=pose.x,y=pose.y;pose=compose_delta_pose(pose,{pose.bone,0,0,0,0,0,std::acos(-1.0)/2},false);pose.x=-y;pose.y=x;return pose;};
                const auto first=asset.skeleton.front();
                for(auto& frame:asset.skeleton)for(std::size_t b=0;b<asset.bones.size();++b)if(asset.bones[b].parent==-1){
                    auto pose=toEngine(frame.poses[b]);const auto initial=toEngine(first.poses[b]);
                    if(source.lockedMotionAxes&1)pose.x=initial.x;if(source.lockedMotionAxes&2)pose.y=initial.y;if(source.lockedMotionAxes&4)pose.z=initial.z;
                    if(source.lockedMotionAxes&8)pose.rx=initial.rx;if(source.lockedMotionAxes&16)pose.ry=initial.ry;if(source.lockedMotionAxes&32)pose.rz=initial.rz;
                    const auto x=pose.x,y=pose.y;pose=compose_delta_pose(pose,{pose.bone,0,0,0,0,0,-std::acos(-1.0)/2},false);pose.x=y;pose.y=-x;frame.poses[b]=pose;
                }
            }
            if(source.kind!="body"&&source.fudgeLoop){
                if(asset.skeleton.size()<2||asset.skeleton.size()>=5000||(asset.skeleton.size()+1)>1000000/asset.bones.size())throw std::runtime_error("fudgeloop frame budget");
                auto frame=asset.skeleton.front();frame.time=asset.skeleton.size();
                const auto scale=1.0/double(asset.skeleton.size()-1);
                for(std::size_t b=0;b<frame.poses.size();++b){auto& p=frame.poses[b];const auto& last=asset.skeleton.back().poses[b];p.x=last.x+(last.x-p.x)*scale;p.y=last.y+(last.y-p.y)*scale;p.z=last.z+(last.z-p.z)*scale;}
                asset.skeleton.push_back(std::move(frame));
            }
            std::vector<ModelDocument::Sequence::Movement> movements;int movementStart=0;
            if(source.kind!="body")for(const auto& command:source.commands){
                if(command.kind==AnimationCommand::Kind::WalkFrame){
                    if(delta)throw std::runtime_error("Delta motion extraction outside profile");
                    extract_walk(asset,movementStart,command.value,unsigned(command.reference),movements,-1,nullptr,-1,motionRoot);movementStart=movements.back().endFrame;continue;
                }
                if(command.kind==AnimationCommand::Kind::WalkAlign){
                    if(delta||command.reference>=processedAnimations.size()||!processedAnimations[command.reference]||processedDelta.at(command.reference))throw std::runtime_error("walkalign requires earlier absolute animation");
                    const auto& reference=*processedAnimations[command.reference];
                    if(reference.bones.size()!=asset.bones.size())throw std::runtime_error("walkalign skeleton differs");
                    for(std::size_t b=0;b<asset.bones.size();++b)if(reference.bones[b].name!=asset.bones[b].name||reference.bones[b].parent!=asset.bones[b].parent)throw std::runtime_error("walkalign hierarchy differs");
                    extract_walk(asset,movementStart,command.value,command.axes,movements,int(command.scale),&reference,int(command.targetAngles[0]),motionRoot);movementStart=movements.back().endFrame;continue;
                }
                if(command.kind==AnimationCommand::Kind::CounterRotateTo){
                    if(delta||!command.bone)throw std::runtime_error("counterrotateto requires absolute animation and bone");
                    const auto found=std::find_if(asset.bones.begin(),asset.bones.end(),[&](const auto& bone){return bone.name==*command.bone;});
                    if(found==asset.bones.end())throw std::runtime_error("unknown counterrotateto bone");
                    const auto b=std::size_t(found-asset.bones.begin());const auto radians=std::acos(-1.0)/180;
                    SmdDocument::Pose target{int(b),0,0,0,command.targetAngles[2]*radians,command.targetAngles[0]*radians,command.targetAngles[1]*radians};
                    const SmdDocument::Pose inverseOutputRotation{int(b),0,0,0,0,0,-std::acos(-1.0)/2};
                    target=compose_delta_pose(target,inverseOutputRotation,false);
                    if(command.value){
                        if(result.document.models.empty())throw std::runtime_error("counterrotate requires earlier body bind pose");
                        const auto& bind=result.document.models.front().geometry;
                        if(bind.bones.size()!=asset.bones.size())throw std::runtime_error("counterrotate bind skeleton differs");
                        for(std::size_t j=0;j<asset.bones.size();++j)if(bind.bones[j].name!=asset.bones[j].name||bind.bones[j].parent!=asset.bones[j].parent)throw std::runtime_error("counterrotate bind hierarchy differs");
                        const auto m=prepare_bind_pose(bind)[b].boneToPose;target={int(b),0,0,0,0,0,0};target.ry=std::asin(std::clamp(-m[8],-1.0,1.0));
                        if(std::abs(m[8])>1-1e-15)target.rz=std::atan2(-m[1],m[5]);else{target.rx=std::atan2(m[9],m[10]);target.rz=std::atan2(m[4],m[0]);}
                        const SmdDocument::Pose declarationRotation{int(b),0,0,0,source.rotation[0],source.rotation[1],source.rotation[2]};
                        target=compose_delta_pose(target,declarationRotation,false);
                    }
                    for(auto& frame:asset.skeleton){
                        auto local=target;
                        if(found->parent>=0){
                            SmdDocument sample;sample.bones=asset.bones;sample.skeleton={frame};sample.skeleton[0].time=0;
                            const auto m=prepare_bind_pose(sample)[found->parent].boneToPose;
                            SmdDocument::Pose parent{int(b),0,0,0,0,0,0};parent.ry=std::asin(std::clamp(-m[8],-1.0,1.0));
                            if(std::abs(m[8])>1-1e-15)parent.rz=std::atan2(-m[1],m[5]);else{parent.rx=std::atan2(m[9],m[10]);parent.rz=std::atan2(m[4],m[0]);}
                            local=animation_subtract(parent,target,true);
                        }
                        auto& pose=frame.poses[b];pose.rx=local.rx;pose.ry=local.ry;pose.rz=local.rz;
                    }
                }else if(command.kind==AnimationCommand::Kind::RotateTo){
                    const auto root=std::find_if(asset.bones.begin(),asset.bones.end(),[](const auto& bone){return bone.parent==-1;});
                    if(root==asset.bones.end())throw std::runtime_error("rotateto requires root");
                    const auto b=motionRoot;const auto& first=asset.skeleton.front().poses[b];const auto& last=asset.skeleton.back().poses[b];
                    const double x=movements.empty()?last.x-first.x:movements.back().position[0],y=movements.empty()?last.y-first.y:movements.back().position[1];
                    const double angle=(x!=0||y!=0)?command.scale*std::acos(-1.0)/180-std::atan2(y,x):0;
                    const auto c=std::cos(angle),s=std::sin(angle);
                    auto turn=[&](auto& vector){const auto x=vector[0];vector[0]=c*x-s*vector[1];vector[1]=s*x+c*vector[1];};
                    for(auto& key:movements){turn(key.position);turn(key.direction);}
                    for(auto& frame:asset.skeleton)for(std::size_t j=0;j<asset.bones.size();++j)if(asset.bones[j].parent==-1){auto& pose=frame.poses[j];const auto x=pose.x;pose.x=c*x-s*pose.y;pose.y=s*x+c*pose.y;pose.rz+=angle;}
                }else if(command.kind==AnimationCommand::Kind::FixupLoop){
                    const int last=int(asset.skeleton.size())-1;if(last==0)continue;
                    int start=command.value,end=int(command.scale);
                    if(end-start>int(asset.skeleton.size())){end=int(asset.skeleton.size())+start;if(end<0){end=0;start=-last;}}
                    if(last+start+1<0||end>int(asset.skeleton.size())||end<=start)throw std::runtime_error("fixuploop range outside animation");
                    const auto first=asset.skeleton.front(),final=asset.skeleton.back();
                    std::vector<SmdDocument::Pose> corrections;
                    for(std::size_t b=0;b<asset.bones.size();++b){auto correction=animation_subtract(first.poses[b],final.poses[b],false);correction.x=final.poses[b].x-first.poses[b].x;correction.y=final.poses[b].y-first.poses[b].y;correction.z=final.poses[b].z-first.poses[b].z;corrections.push_back(correction);}
                    auto apply=[&](int frame,double s){const auto sign=s<0?-1.0:1.0;s=std::abs(s);s=sign*s*s*(3-2*s);for(std::size_t b=0;b<asset.bones.size();++b)if(weights[b]>0){auto& pose=asset.skeleton[frame].poses[b];const auto scaled=animation_scale_rotation(corrections[b],s);const auto result=compose_delta_pose(pose,scaled,false);pose.rx=result.rx;pose.ry=result.ry;pose.rz=result.rz;pose.x+=s*corrections[b].x;pose.y+=s*corrections[b].y;pose.z+=s*corrections[b].z;}};
                    for(int j=start+1;j<=0;++j)apply(last+j,-double(j-start)/(end-start));
                    for(int j=0;j<end;++j)apply(j,double(end-j)/(end-start));
                }else if(command.kind==AnimationCommand::Kind::Weights){
                    if(command.reference>=rotations.size())throw std::runtime_error("weightlist reference outside profile");weights=rotations[command.reference];positionWeights=positions[command.reference];
                }else if(command.kind==AnimationCommand::Kind::Compress){
                    std::vector<SmdDocument::Frame> frames;
                    for(std::size_t i=0;i<asset.skeleton.size();i+=command.value){frames.push_back(asset.skeleton[i]);frames.back().time=frames.size()-1;}
                    asset.skeleton=std::move(frames);fps/=command.value;
                    if(!std::isfinite(fps)||fps<=0||static_cast<float>(fps)<=0)throw std::runtime_error("compressed fps outside binary32 range");
                }else if(command.kind==AnimationCommand::Kind::NumFrames){
                    const auto count=std::size_t(command.value);
                    if(count>1000000/asset.bones.size())throw std::runtime_error("animation command pose budget exceeded");
                    if(count>asset.skeleton.size())asset.skeleton.resize(count,asset.skeleton.back());else asset.skeleton.resize(count);
                    for(std::size_t i=0;i<count;++i)asset.skeleton[i].time=i;
                }else if(command.kind==AnimationCommand::Kind::NoAnimation){
                    asset.skeleton.resize(1);asset.skeleton[0].time=0;
                    for(auto& pose:asset.skeleton[0].poses)pose={pose.bone,0,0,0,0,0,0};delta=true;metadata.flags|=32u;std::fill(weights.begin(),weights.end(),0);std::fill(positionWeights.begin(),positionWeights.end(),0);
                }else if(command.kind==AnimationCommand::Kind::Derivative){
                    const auto original=asset.skeleton;
                    if(source.loop&&original.size()<2)throw std::runtime_error("loop derivative requires two frames");
                    const auto wrap=original.size()-(source.loop?2:1);
                    for(std::size_t i=0;i<original.size();++i)for(std::size_t b=0;b<asset.bones.size();++b){
                        if(weights[b]<=0)continue;
                        auto difference=animation_subtract(original[i?i-1:wrap].poses[b],original[i].poses[b],true);
                        auto rotation=animation_scale_rotation(difference,command.scale);
                        rotation.x=difference.x*command.scale;rotation.y=difference.y*command.scale;rotation.z=difference.z*command.scale;
                        asset.skeleton[i].poses[b]=rotation;
                    }
                }else if(command.kind==AnimationCommand::Kind::Subtract||command.kind==AnimationCommand::Kind::PreSubtract||command.kind==AnimationCommand::Kind::Match||command.kind==AnimationCommand::Kind::AlignTo||command.kind==AnimationCommand::Kind::MatchBlend||command.kind==AnimationCommand::Kind::WorldspaceBlend){
                    if(command.reference>=processedAnimations.size()||!processedAnimations[command.reference])throw std::runtime_error("animation reference requires earlier processed declaration");
                    const auto& reference=*processedAnimations[command.reference];
                    if(processedDelta[command.reference]&&(command.kind==AnimationCommand::Kind::WorldspaceBlend||command.kind==AnimationCommand::Kind::AlignTo||command.kind==AnimationCommand::Kind::MatchBlend))throw std::runtime_error("world-space animation reference must be absolute");
                    if(((command.kind!=AnimationCommand::Kind::WorldspaceBlend||!command.scale)&&std::size_t(command.value)>=reference.skeleton.size())||reference.bones.size()!=asset.bones.size())throw std::runtime_error("animation reference frame or skeleton outside profile");
                    for(std::size_t b=0;b<asset.bones.size();++b)if(asset.bones[b].name!=reference.bones[b].name||asset.bones[b].parent!=reference.bones[b].parent)throw std::runtime_error("animation reference hierarchy differs");
                    if(command.kind==AnimationCommand::Kind::WorldspaceBlend){
                        if(delta)throw std::runtime_error("worldspaceblend requires absolute animation");
                        auto worldRotations=[&](const SmdDocument::Frame& frame){std::vector<SmdDocument::Pose> world;for(std::size_t b=0;b<asset.bones.size();++b){auto pose=frame.poses[b];const auto parent=asset.bones[b].parent;if(parent>=0){auto parentPose=world[parent];parentPose.bone=pose.bone;pose=compose_delta_pose(pose,parentPose,false);}world.push_back(pose);}return world;};
                        if(command.scale&&(reference.skeleton.size()<2||asset.skeleton.size()<2))throw std::runtime_error("worldspaceblendloop requires multi-frame animations");
                        for(std::size_t frameIndex=0;frameIndex<asset.skeleton.size();++frameIndex){auto& frame=asset.skeleton[frameIndex];auto sourceFrame=reference.skeleton[0];
                            if(command.scale){const auto period=reference.skeleton.size()-1;const double sample=double(frameIndex)*period/(asset.skeleton.size()-1)+command.value;const auto first=std::size_t(sample);const auto fraction=sample-first;for(std::size_t b=0;b<asset.bones.size();++b)sourceFrame.poses[b]=animation_interpolate(reference.skeleton[first%period].poses[b],reference.skeleton[(first+1)%period].poses[b],fraction);}
                            const auto target=worldRotations(sourceFrame);auto world=worldRotations(frame);for(std::size_t b=0;b<asset.bones.size();++b){if(weights[b]>0)world[b]=animation_interpolate(world[b],target[b],weights[b]);const auto parent=asset.bones[b].parent;auto local=world[b];if(parent>=0){auto parentPose=world[parent];parentPose.bone=local.bone;local=animation_subtract(parentPose,local,true);}auto& pose=frame.poses[b];pose.rx=local.rx;pose.ry=local.ry;pose.rz=local.rz;if(parent>=0){const auto& sourcePose=sourceFrame.poses[b];pose.x+=(sourcePose.x-pose.x)*positionWeights[b];pose.y+=(sourcePose.y-pose.y)*positionWeights[b];pose.z+=(sourcePose.z-pose.z)*positionWeights[b];}}}
                    }else if(command.kind==AnimationCommand::Kind::MatchBlend){
                        const int count=int(asset.skeleton.size()),dest=int(command.scale);
                        if(delta||count<2||dest>=count)throw std::runtime_error("matchblend requires absolute animation and valid destination");
                        const int pre=std::max(int(command.targetAngles[0]),source.loop?-count:-dest),post=std::min(int(command.targetAngles[1]),source.loop?count:count-dest);
                        const auto destination=asset.skeleton[dest];std::vector<SmdDocument::Pose> corrections;
                        for(std::size_t b=0;b<asset.bones.size();++b){auto correction=animation_subtract(destination.poses[b],reference.skeleton[command.value].poses[b],false);correction.x=reference.skeleton[command.value].poses[b].x-destination.poses[b].x;correction.y=reference.skeleton[command.value].poses[b].y-destination.poses[b].y;correction.z=reference.skeleton[command.value].poses[b].z-destination.poses[b].z;corrections.push_back(correction);}
                        auto apply=[&](int frame,double s){for(std::size_t b=0;b<asset.bones.size();++b)if(weights[b]>0){auto& pose=asset.skeleton[frame].poses[b];const auto rotation=animation_scale_rotation(corrections[b],s);const auto result=compose_delta_pose(pose,rotation,false);pose.rx=result.rx;pose.ry=result.ry;pose.rz=result.rz;pose.x+=s*corrections[b].x;pose.y+=s*corrections[b].y;pose.z+=s*corrections[b].z;}};
                        for(int j=pre;j<=post;++j){double s=1-double(j)/(j<0?pre-1:post+1);s=s*s*(3-2*s);int frame=dest+j;if(frame<0)frame+=count-1;else frame%=count-1;if(frame<0||frame>=count)throw std::runtime_error("matchblend wrapped frame outside animation");apply(frame,s);if(source.loop&&frame==0)apply(count-1,s);}
                    }else if(command.kind==AnimationCommand::Kind::AlignTo){
                        const auto root=std::find_if(asset.bones.begin(),asset.bones.end(),[](const auto& bone){return bone.parent==-1;});
                        if(root==asset.bones.end()||delta)throw std::runtime_error("alignto requires absolute root animation");
                        auto b=motionRoot;
                        if(command.bone){auto found=std::find_if(asset.bones.begin(),asset.bones.end(),[&](const auto& bone){return bone.name==*command.bone;});if(found==asset.bones.end())throw std::runtime_error("unknown align bone");b=found-asset.bones.begin();}
                        if(command.scale>=asset.skeleton.size())throw std::runtime_error("align destination frame outside animation");
                        auto world=[&](const SmdDocument& animation,std::size_t frame){SmdDocument sample;sample.bones=animation.bones;sample.skeleton={animation.skeleton[frame]};sample.skeleton[0].time=0;return prepare_bind_pose(sample)[b].boneToPose;};
                        const auto from=world(reference,command.value),to=world(asset,std::size_t(command.scale));
                        auto angles=[](const BindMatrix& m){SmdDocument::Pose p{0,0,0,0,0,0,0};p.ry=std::asin(std::clamp(-m[8],-1.0,1.0));if(std::abs(m[8])>1-1e-15)p.rz=std::atan2(-m[1],m[5]);else{p.rx=std::atan2(m[9],m[10]);p.rz=std::atan2(m[4],m[0]);}return p;};
                        const auto difference=animation_subtract(angles(from),angles(to),false);
                        const auto q=animation_quaternion(difference);SmdDocument::Pose rotation{0,0,0,0,0,0,0};
                        if((command.axes&56)==56)rotation=difference;
                        else for(unsigned axis=0;axis<3;++axis)if(command.axes&((8u<<axis)|(64u<<axis))){
                            AnimationQuaternion selected{0,0,0,q[3]};selected[axis]=q[axis];
                            if(std::hypot(q[axis],q[3])<1e-12)throw std::runtime_error("align rotation axis is singular");
                            const auto euler=animation_euler(selected,0);if(axis==0)rotation.rx=euler.rx;else if(axis==1)rotation.ry=euler.ry;else rotation.rz=euler.rz;
                        }
                        auto inverse=animation_quaternion(rotation);for(unsigned axis=0;axis<3;++axis)inverse[axis]=-inverse[axis];rotation=animation_euler(inverse,0);
                        const auto a=std::cos(rotation.rx),b0=std::sin(rotation.rx),c=std::cos(rotation.ry),d=std::sin(rotation.ry),e=std::cos(rotation.rz),f=std::sin(rotation.rz);
                        auto turn=[&](double x,double y,double z){return std::array<double,3>{e*c*x+(e*d*b0-f*a)*y+(e*d*a+f*b0)*z,f*c*x+(f*d*b0+e*a)*y+(f*d*a-e*b0)*z,-d*x+c*b0*y+c*a*z};};
                        const auto transformed=turn(to[3],to[7],to[11]);
                        const auto x=(command.axes&1)?from[3]-transformed[0]:0,y=(command.axes&2)?from[7]-transformed[1]:0,z=(command.axes&4)?from[11]-transformed[2]:0;
                        for(auto& frame:asset.skeleton)for(std::size_t j=0;j<asset.bones.size();++j)if(asset.bones[j].parent==-1){auto& pose=frame.poses[j];const auto position=turn(pose.x,pose.y,pose.z);rotation.bone=pose.bone;const auto result=compose_delta_pose(pose,rotation,false);pose=result;pose.x=position[0]+x;pose.y=position[1]+y;pose.z=position[2]+z;}
                    }else if(command.kind==AnimationCommand::Kind::Match){
                        const auto first=asset.skeleton.front();
                        for(std::size_t b=0;b<asset.bones.size();++b)if(weights[b]>0){
                            const auto correction=animation_subtract(first.poses[b],reference.skeleton[0].poses[b],true);
                            for(auto& frame:asset.skeleton){auto& pose=frame.poses[b];const auto rotation=compose_delta_pose(pose,correction,true);pose.rx=rotation.rx;pose.ry=rotation.ry;pose.rz=rotation.rz;}
                        }
                    }else{
                        for(auto& frame:asset.skeleton)for(std::size_t b=0;b<asset.bones.size();++b)if(weights[b]>0)frame.poses[b]=animation_subtract(reference.skeleton[command.value].poses[b],frame.poses[b],command.kind==AnimationCommand::Kind::Subtract);
                        delta=true;
                    }
                }else{
                    const auto first=asset.skeleton.front(),last=asset.skeleton.back();
                    for(std::size_t i=0;i<asset.skeleton.size();++i){
                        double t=asset.skeleton.size()==1?1:double(i)/(asset.skeleton.size()-1);
                        if(command.kind==AnimationCommand::Kind::SplineDelta)t=t*t*(3-2*t);
                        for(std::size_t b=0;b<asset.bones.size();++b)if(weights[b]>0){const auto reference=animation_interpolate(first.poses[b],last.poses[b],t);asset.skeleton[i].poses[b]=animation_subtract(reference,asset.skeleton[i].poses[b],true);}
                    }delta=true;
                }
                asset.frames=asset.skeleton.size();
            }
            if(source.kind!="body"){
                const auto count=asset.skeleton.size();
                if(source.motionType){
                    if(delta||!(source.motionType&2496))throw std::runtime_error("global motion requires absolute translation axes");
                    if(count<2)throw std::runtime_error("global motion requires multiple frames");
                    const int finalFrame=int(count)-1;
                    const int end=source.loop?finalFrame:std::max(std::min(movementStart+1,finalFrame),finalFrame-int(fps*source.motionRollback));
                    const unsigned axes=(source.motionType&~192u)|((source.motionType&64u)<<1)|((source.motionType&128u)>>1);
                    if(movementStart<end)extract_walk(asset,movementStart,end,axes,movements,finalFrame,nullptr,-1,motionRoot);
                }
                if(!source.recoveredMovements.empty()){
                    if(delta||source.motionType||!movements.empty()||source.loopStart||std::any_of(source.commands.begin(),source.commands.end(),[](const auto& command){return command.kind!=AnimationCommand::Kind::Weights;}))throw std::runtime_error("recovered movement cannot combine with processing commands");
                    int previous=0;for(const auto& key:source.recoveredMovements){if(key.endFrame<=previous||std::size_t(key.endFrame)>=count)throw std::runtime_error("recovered movement frame outside animation");previous=key.endFrame;movements.push_back({key.endFrame,key.flags,key.v0,key.v1,key.angle,key.direction,key.position});}
                }
                if(source.loopStart&&count>1){
                    if(std::size_t(source.loopStart)>=count)throw std::runtime_error("startloop outside animation");
                    const auto original=asset.skeleton;
                    for(std::size_t i=0;i<count;++i){asset.skeleton[i]=original[(i+source.loopStart)%(count-1)];asset.skeleton[i].time=i;}
                }
                if(source.loop&&count>1&&source.recoveredMovements.empty()){
                    const unsigned axes=(source.motionType&~192u)|((source.motionType&64u)<<1)|((source.motionType&128u)>>1);
                    for(std::size_t b=0;b<asset.bones.size();++b){auto& last=asset.skeleton.back().poses[b];const auto& first=asset.skeleton.front().poses[b];if(!(axes&64))last.x=first.x;if(!(axes&128))last.y=first.y;if(!(axes&256))last.z=first.z;last.rx=first.rx;last.ry=first.ry;if(!(axes&2048))last.rz=first.rz;}
                }
                asset.frames=count;
            }
            if(source.kind=="animation"){
                const auto count=asset.skeleton.size()*asset.bones.size();
                if(count>1000000-retainedPoses)throw std::runtime_error("processed animation pose budget exceeded");
                retainedPoses+=count;
                auto retained=asset;retained.vertices.clear();processedAnimations[sourceIndex]=std::move(retained);processedDelta[sourceIndex]=delta;
            }
            if(delta)for(auto& frame:asset.skeleton)for(std::size_t b=0;b<asset.bones.size();++b){
                auto& pose=frame.poses[b];const auto ratio=weights[b]>0?positionWeights[b]/weights[b]:0;
                if(weights[b]<=0)pose={pose.bone,0,0,0,0,0,0};else{pose.x*=ratio;pose.y*=ratio;pose.z*=ratio;}
            }
            std::size_t poses=0;
            for (const auto& frame : asset.skeleton) poses+=frame.poses.size();
            // Bound retained per-reference copies; input-byte limits alone do not bound expansion.
            if (asset.vertices.size()>1000000-retainedVertices || poses>1000000-retainedPoses)
                throw std::runtime_error("document retained vertex/pose budget exceeded");
            retainedVertices+=asset.vertices.size(); retainedPoses+=poses;
            if (source.kind == "body") {
                if (!asset.triangles) {
                    result.diagnostics.push_back({"error","body source has no triangles",path.string(),0,0});
                    continue;
                }
                sourceModels.emplace(sourceIndex,result.document.models.size());
                result.document.models.push_back({source.name,path.string(),asset});
            } else if (source.kind == "sequence") {
                result.document.sequences.push_back({source.name,path.string(),fps,source.loop,asset.skeleton,asset.bones,metadata,delta,weights,positionWeights,movements});
            }
            ++sourceIndex;
        }
        for(const auto& group:checked.project.bodyGroups){
            ModelDocument::BodyGroup output{group.name,{}};
            for(const auto& option:group.options)output.options.push_back({option.blank,option.blank?0:sourceModels.at(option.sourceIndex)});
            result.document.bodyGroups.push_back(std::move(output));
        }
        result.document.transitionNodes=checked.project.transitionNodes;
        const auto nodeCount=result.document.transitionNodes.size();
        std::vector<int> graph(nodeCount*nodeCount);
        auto nodeIndex=[&](const std::string& name){const auto found=std::find(result.document.transitionNodes.begin(),result.document.transitionNodes.end(),name);if(found==result.document.transitionNodes.end())throw std::runtime_error("unknown transition node");return std::size_t(found-result.document.transitionNodes.begin());};
        for(const auto& sequence:result.document.sequences){const auto& m=sequence.metadata;if(m.entryNode.empty())continue;const auto a=nodeIndex(m.entryNode),b=nodeIndex(m.exitNode);if(a!=b){graph[a*nodeCount+b]=int(b)+1;if(m.reverseTransition)graph[b*nodeCount+a]=int(a)+1;}}
        if(checked.project.calculateTransitions){bool changed=true;while(changed){changed=false;for(std::size_t i=0;i<nodeCount;++i)for(std::size_t j=0;j<nodeCount;++j)if(i!=j&&!graph[i*nodeCount+j])for(std::size_t k=0;k<nodeCount;++k)if(graph[k*nodeCount+j]>0&&graph[i*nodeCount+k]>0){graph[i*nodeCount+j]=-graph[i*nodeCount+k];changed=true;break;}for(auto& value:graph)value=std::abs(value);}}
        for(const auto& skip:checked.project.transitionSkips)graph[nodeIndex(skip.first)*nodeCount+nodeIndex(skip.second)]=0;
        if(!checked.project.recoveredTransitionRoutes.empty()){
            if(checked.project.calculateTransitions||!checked.project.transitionSkips.empty()||checked.project.recoveredTransitionRoutes.size()!=nodeCount*nodeCount)throw std::runtime_error("recovered route graph dimensions or combination");
            std::vector<bool> seen(graph.size());for(const auto& route:checked.project.recoveredTransitionRoutes){if(std::size_t(route[0])>nodeCount||std::size_t(route[1])>nodeCount||std::size_t(route[2])>nodeCount)throw std::runtime_error("recovered route node outside graph");const auto at=(route[0]-1)*nodeCount+route[1]-1;if(seen[at])throw std::runtime_error("duplicate recovered route");seen[at]=true;graph[at]=route[2];}
        }
        result.document.transitionGraph.assign(graph.begin(),graph.end());
        // Initial profile requires identical named hierarchies; retargeting is not implicit.
        if (!result.document.models.empty()) {
            const auto& base = result.document.models.front().geometry.bones;
            auto hierarchy = [](const auto& bones) {
                std::map<int,std::string> names;
                for (const auto& bone : bones) names.emplace(bone.id,bone.name);
                std::map<std::string,std::string> value;
                for (const auto& bone : bones) value.emplace(bone.name,bone.parent == -1 ? "" : names.at(bone.parent));
                return value;
            };
            const auto expected = hierarchy(base);
            for (const auto& model : result.document.models)
                if (hierarchy(model.geometry.bones) != expected)
                    result.diagnostics.push_back({"error","body hierarchy differs; remapping is unsupported",model.path,0,0});
            for (const auto& sequence : result.document.sequences)
                if (hierarchy(sequence.bones) != expected)
                    result.diagnostics.push_back({"error","sequence hierarchy differs; retargeting is unsupported",sequence.path,0,0});
            if (result.ok()) {
                // Stable parent-before-child order, independent of source IDs/node order.
                std::map<std::string,int> canonical;
                std::vector<SmdDocument::Bone> bones;
                std::function<void(const std::string&)> add = [&](const std::string& name) {
                    if (canonical.count(name)) return;
                    const auto& parent = expected.at(name);
                    if (!parent.empty()) add(parent);
                    const int id = static_cast<int>(bones.size());
                    const int parentId = parent.empty() ? -1 : canonical.at(parent);
                    canonical.emplace(name,id); bones.push_back({id,name,parentId});
                };
                for (const auto& [name,parent] : expected) { (void)parent; add(name); }
                auto remap = [&](auto& sourceBones, auto& frames) {
                    std::map<int,int> ids;
                    for (const auto& bone : sourceBones) ids.emplace(bone.id,canonical.at(bone.name));
                    for (auto& frame : frames) {
                        for (auto& pose : frame.poses) pose.bone=ids.at(pose.bone);
                        std::sort(frame.poses.begin(),frame.poses.end(),[](const auto& a,const auto& b){return a.bone<b.bone;});
                    }
                    sourceBones=bones;
                    return ids;
                };
                for (auto& model : result.document.models) {
                    const auto ids=remap(model.geometry.bones,model.geometry.skeleton);
                    for (auto& vertex : model.geometry.vertices) {
                        vertex.bone=ids.at(vertex.bone);
                        for (auto& weight : vertex.weights) weight.first=ids.at(weight.first);
                        std::sort(vertex.weights.begin(),vertex.weights.end());
                    }
                }
                for (auto& sequence : result.document.sequences) remap(sequence.bones,sequence.frames);
                const auto& bind=result.document.models.front().geometry.skeleton.front().poses;
                for (const auto& model : result.document.models) {
                    const auto& poses=model.geometry.skeleton.front().poses;
                    for (std::size_t i=0;i<bind.size();++i) {
                        const auto& a=bind[i]; const auto& b=poses[i];
                        if (std::abs(a.x-b.x)>1e-6 || std::abs(a.y-b.y)>1e-6 || std::abs(a.z-b.z)>1e-6 ||
                            std::abs(a.rx-b.rx)>1e-6 || std::abs(a.ry-b.ry)>1e-6 || std::abs(a.rz-b.rz)>1e-6) {
                            result.diagnostics.push_back({"error","body bind poses differ; reconciliation is unsupported",model.path,0,0});
                            break;
                        }
                    }
                }
            }
        }
    } catch (const std::exception& e) {
        result.diagnostics.push_back({"error",e.what(),entry.string(),0,0});
    }
    return result;
}
}
