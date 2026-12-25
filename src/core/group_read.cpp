#include "model_toolchain/group_read.h"
#include "hitboxes.h"
#include "attachments.h"
#include "model_toolchain/qc_flags.h"
#include "sequence_metadata.h"
#include "pose_parameters.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/animation_decode.h"
#include <cstring>
#include <cmath>
#include <stdexcept>
namespace model_toolchain {
namespace {
struct ReadBudget {
    std::size_t rows=0,textBytes=0,materialBytes=0;
    static void charge(std::size_t& used,std::size_t count,std::size_t limit) {
        if(count>limit-used)throw std::runtime_error("group reader work budget exceeded");
        used+=count;
    }
    void table(std::size_t count){charge(rows,count,1000000);}
    void text(std::size_t count){charge(textBytes,count,8*1024*1024);}
    void material(std::size_t count){charge(materialBytes,count,32*1024*1024);}
};
struct Input {
    const std::vector<std::uint8_t>& d;
    ReadBudget& budget;
    void span(std::size_t at,std::size_t count,std::size_t stride=1) const {
        const auto size=checked_multiply(count,stride);
        if(at>d.size()||size>d.size()-at) throw std::runtime_error("group reader span outside input");
    }
    unsigned byte(std::size_t at) const {span(at,1);return d[at];}
    unsigned shortValue(std::size_t at) const {span(at,2);return byte(at)|(byte(at+1)<<8);}
    std::uint32_t u(std::size_t at) const {return read_u32(d,at);}
    std::size_t relative(std::size_t owner,std::size_t field) const {
        const auto raw=u(field);const std::int64_t offset=raw>=0x80000000u?std::int64_t(raw)-0x100000000ll:raw;
        const auto target=std::int64_t(owner)+offset;
        if(target<0||std::uint64_t(target)>d.size())throw std::runtime_error("group reader relative outside input");
        return static_cast<std::size_t>(target);
    }
    double f(std::size_t at) const {const auto bits=u(at);float v;std::memcpy(&v,&bits,4);if(!std::isfinite(v))throw std::runtime_error("group reader nonfinite");return v;}
    std::string text(std::size_t at) const {
        std::string s;for(std::size_t i=0;i<=4096;++i){const auto c=byte(checked_add(at,i));budget.text(1);if(!c)return s;s+=char(c);}
        throw std::runtime_error("group reader string budget");
    }
};
void need(bool ok){if(!ok)throw std::runtime_error("group reader profile differs");}
}
std::vector<ModelDocument::SourceModel> read_experimental_group_geometry(const ExperimentalBindGroup& group) {
    if(checked_add(checked_add(group.mdl.size(),group.vvd.size()),group.vtx.size())>64*1024*1024)
        throw std::runtime_error("group reader input budget");
    ReadBudget budget;
    const Input md{group.mdl,budget},vd{group.vvd,budget},tx{group.vtx,budget};md.span(0,408);vd.span(0,64);tx.span(0,36);
    need(md.u(0)==0x54534449&&md.u(4)==49&&md.u(76)==group.mdl.size());
    // This API extracts a restricted generated profile, never silently strips
    // controllers, attachments, Flex, IK, poses, includes or hdr2.
    // Explicit legacy hitboxes are validated before geometry recovery.
    read_hitboxes(group.mdl);
    read_attachments(group.mdl);
    for(auto field:{164u,260u,268u,276u,284u,292u,312u,320u,336u,352u,384u})
        need(md.u(field)==0);
    read_pose_parameters(group.mdl);
    const auto nodeCount=md.u(248);need(nodeCount<=128);
    if(nodeCount){md.span(md.u(252),nodeCount*nodeCount);md.span(md.u(256),nodeCount,4);for(std::size_t i=0;i<nodeCount*nodeCount;++i)need(md.byte(md.u(252)+i)<=nodeCount);for(std::size_t i=0;i<nodeCount;++i)sequence_text(md.text(md.u(md.u(256)+i*4)),4096,false);}else need(md.u(252)==0&&md.u(256)==0);
    for(std::size_t i=0;i<nodeCount;++i)for(std::size_t j=0;j<i;++j){auto fold=[](std::string name){for(auto& c:name)if(c>='A'&&c<='Z')c+=32;return name;};need(fold(md.text(md.u(md.u(256)+i*4)))!=fold(md.text(md.u(md.u(256)+j*4))));}
    if(const auto hdr2=md.u(400)) {
        need(hdr2%4==0&&hdr2>=408);md.span(hdr2,256);
        need(hdr2+256==group.mdl.size());
        for(std::size_t i=0;i<256;i+=4)if(i!=12)need(md.u(hdr2+i)==0);
        const auto cosine=md.f(hdr2+12);need(cosine>=-1&&cosine<=1);
    }
    validate_qc_header_flags(md.u(152));
    const auto checksum=md.u(8);
    need(vd.u(0)==0x56534449&&vd.u(4)==4&&vd.u(8)==checksum&&vd.u(12)==1&&vd.u(48)==0&&vd.u(52)==0);
    const auto vertices=vd.u(16);need(vertices>0&&vertices<=1000000&&vd.u(56)==64&&vd.u(60)==64+vertices*48);
    for(std::size_t i=0;i<8;++i)need(vd.u(16+i*4)==vertices);
    vd.span(64,vertices,48);vd.span(vd.u(60),vertices,16);need(vd.u(60)+vertices*16==group.vvd.size());
    // Recovery regenerates tangents from SMD. Validate the original stream first
    // so a malformed frame is not silently replaced with newly generated data.
    for(std::size_t i=0;i<vertices;++i){
        const auto tangent=vd.u(60)+i*16,normal=64+i*48+28;
        double normalLength=0,tangentLength=0,dot=0;
        for(std::size_t axis=0;axis<3;++axis){
            const auto n=vd.f(normal+axis*4),t=vd.f(tangent+axis*4);
            normalLength+=n*n;tangentLength+=t*t;dot+=n*t;
        }
        const auto handedness=vd.f(tangent+12);
        const bool zeroTangent=tangentLength<=1e-12&&handedness==1;
        need(std::abs(normalLength-1)<=1e-4&&(handedness==-1||handedness==1)&&
             (zeroTangent||(std::abs(tangentLength-1)<=1e-4&&std::abs(dot)<=1e-4)));
    }
    need(tx.u(0)==7&&tx.u(16)==checksum&&tx.u(20)==1);
    const auto stripBoneLimit=tx.shortValue(8),triangleBoneLimit=tx.shortValue(10),vertexBoneLimit=tx.u(12);
    need(stripBoneLimit>=1&&stripBoneLimit<=128&&triangleBoneLimit>=1&&
         triangleBoneLimit<=9&&triangleBoneLimit<=stripBoneLimit&&vertexBoneLimit>=1&&vertexBoneLimit<=3);
    // optimize.h has one replacement-list header per LOD. The generated
    // profile emits an empty list; recovering a nonempty list would lose
    // its material substitutions because this extractor does not export them.
    const auto replacements=tx.relative(0,24);
    need(replacements>=36);tx.span(replacements,1,8);
    if(tx.u(replacements)!=0||tx.u(replacements+4)!=0)
        throw std::runtime_error("group reader material replacement table unsupported");
    const auto boneCount=md.u(156),boneBase=md.u(160);need(boneCount>0&&boneCount<=128);md.span(boneBase,boneCount,216);
    SmdDocument bind;SmdDocument::Frame frame{0,{}};
    for(std::size_t b=0;b<boneCount;++b) {
        const auto at=boneBase+b*216;const auto raw=md.u(at+4);
        need(raw==0xffffffffu||raw<b);
        for(std::size_t c=0;c<6;++c)need(md.u(at+8+c*4)==0xffffffffu);
        need(md.u(at+164)==0&&md.u(at+168)==0);
        bind.bones.push_back({int(b),md.text(md.relative(at,at)),raw==0xffffffffu?-1:int(raw)});
        frame.poses.push_back({int(b),md.f(at+32),md.f(at+36),md.f(at+40),md.f(at+60),md.f(at+64),md.f(at+68)});
    }
    bind.skeleton={frame};bind.frames=1;
    const auto prepared=prepare_bind_pose(bind);
    for(std::size_t b=0;b<boneCount;++b) {
        const auto at=boneBase+b*216;
        double norm=0,dot=0;
        for(std::size_t c=0;c<4;++c) {
            const auto q=md.f(at+44+c*4);norm+=q*q;dot+=q*prepared[b].quaternion[c];
            need(md.f(at+144+c*4)==(c==3?1:0));
        }
        // q and -q describe the same rotation; do not require a hemisphere.
        need(std::abs(norm-1)<=1e-5&&std::abs(std::abs(dot)-1)<=1e-5);
        for(std::size_t c=0;c<12;++c) {
            const auto actual=md.f(at+96+c*4),expected=prepared[b].poseToBone[c];
            need(std::abs(actual-expected)<=1e-4*(1+std::abs(expected)));
        }
        need(md.u(at+172)==0xffffffffu);
    }
    const auto materials=md.u(204),textures=md.u(208),refs=md.u(220),skin=md.u(228);
    const auto families=md.u(224);
    need(materials>0&&materials<=32768&&refs==materials&&families>0&&families<=256&&checked_multiply(refs,families)<=65536);
    md.span(textures,materials,64);md.span(skin,checked_multiply(refs,families),2);
    for(std::size_t i=0;i<checked_multiply(refs,families);++i)need(md.shortValue(skin+i*2)<materials);
    std::vector<std::string> names;
    for(std::size_t i=0;i<materials;++i){const auto at=textures+i*64;names.push_back(md.text(md.relative(at,at)));need(!names.back().empty()&&md.shortValue(skin+i*2)==i);}
    const auto bodies=md.u(232),bodyBase=md.u(236),optBody=tx.u(32);
    need(bodies>0&&bodies<=128&&tx.u(28)==bodies);md.span(bodyBase,bodies,16);tx.span(optBody,bodies,8);
    std::vector<ModelDocument::SourceModel> result;std::size_t total=0,corners=0;
    std::size_t bodyValue=1;
    for(std::size_t b=0;b<bodies;++b) {
        const auto owner=bodyBase+b*16,modelBase=md.relative(owner,owner+12),ob=optBody+b*8,omBase=tx.relative(ob,ob+4);
        const auto options=md.u(owner+4);need(options>0&&options<=32&&tx.u(ob)==options&&md.u(owner+8)==bodyValue);
        need(bodyValue<=0x7fffffffu/options);bodyValue*=options;
        md.span(modelBase,options,148);tx.span(omBase,options,8);
        // Source RemoveRedundantBoneStateChanges resets once per bodypart,
        // then carries hardware slots across models, meshes and stripgroups.
        std::array<int,128> palette;palette.fill(-1);
        for(std::size_t option=0;option<options;++option){
        const auto model=modelBase+option*148,om=omBase+option*8;md.span(model,148);
        const auto meshes=md.u(model+72),count=md.u(model+80);const auto meshBase=md.relative(model,model+76);
        need(tx.u(om)==1);const auto lod=tx.relative(om,om+4);tx.span(lod,1,12);
        // The generated profile has only the base LOD (zero switch point).
        // Check blank options as well: the runtime obtains LOD metadata from
        // the first body/model, which need not contain geometry.
        if(tx.f(lod+8)!=0)
            throw std::runtime_error("group reader LOD switch point unsupported");
        if(count==0){
            need(meshes==0&&tx.u(lod)==0&&md.text(model)=="blank");
            for(auto field:{92u,96u,100u,104u})need(md.u(model+field)==0);
            need(md.u(model+84)==0&&md.u(model+88)==0);
            continue;
        }
        if(options==1)need(meshBase==model+148);
        else need(meshBase>=modelBase+options*148);
        need(count>0&&count<65536&&meshes>0&&meshes<=32768&&md.u(model+84)==total*48&&md.u(model+88)==total*16);
        need(count<=vertices-total);budget.table(meshes);md.span(meshBase,meshes,116);
        for(auto field:{92u,100u})need(md.u(model+field)==0); // attachments/eyeballs
        need(tx.u(lod)==meshes);const auto optMeshes=tx.relative(lod,lod+4);tx.span(optMeshes,meshes,9);
        ModelDocument::SourceModel output;output.name=options==1?md.text(md.relative(owner,owner)):md.text(model);output.geometry=bind;
        std::size_t covered=0;
        for(std::size_t m=0;m<meshes;++m) {
            const auto mesh=meshBase+m*116;const auto material=md.u(mesh),nv=md.u(mesh+8),first=md.u(mesh+12);
            need(material<refs&&md.relative(mesh,mesh+4)==model&&first==covered&&nv<=count-covered&&md.u(mesh+16)==0);
            // Studio_SetRootLOD replaces numvertices/vertexoffset using this
            // table. The generated single-LOD profile repeats its count in
            // every slot, matching the VVD header's finalized LOD counts.
            for(std::size_t level=0;level<8;++level)
                if(md.u(mesh+52+level*4)!=nv)
                    throw std::runtime_error("group reader mesh LOD vertex counts differ");
            const auto optimized=optMeshes+m*9;need(tx.byte(optimized+8)==0x80);const auto ng=tx.u(optimized);const auto groups=tx.relative(optimized,optimized+4);
            need(ng>0&&ng<=100000);budget.table(ng);tx.span(groups,ng,33);
            for(std::size_t g=0;g<ng;++g) {
                const auto at=groups+g*33;const auto nvert=tx.u(at),ni=tx.u(at+8),ns=tx.u(at+16);
                need(nvert>0&&nvert<=65536&&ni>0&&ni<=1000000&&ns>0&&ns<=100000&&tx.byte(at+24)==0x82&&tx.u(at+25)==0&&tx.u(at+29)==0);
                const auto verts=tx.relative(at,at+4),indices=tx.relative(at,at+12),strips=tx.relative(at,at+20);
                budget.table(ns);tx.span(verts,nvert,9);tx.span(indices,ni,2);tx.span(strips,ns,35);
                std::size_t coveredIndices=0;
                for(std::size_t s=0;s<ns;++s) {
                    const auto strip=strips+s*35;const auto n=tx.u(strip),start=tx.u(strip+4),vc=tx.u(strip+8),fv=tx.u(strip+12),changes=tx.u(strip+19);
                    need(n>0&&n%3==0&&start==coveredIndices&&start<=ni&&n<=ni-start&&fv<=nvert&&vc<=nvert-fv&&changes<=stripBoneLimit&&tx.byte(strip+18)==1&&tx.u(strip+27)==0&&tx.u(strip+31)==0);
                    const auto blend=tx.shortValue(strip+16);need(blend>=1&&blend<=vertexBoneLimit);
                    coveredIndices=checked_add(coveredIndices,n);
                    const auto states=tx.relative(strip,strip+23);budget.table(changes);tx.span(states,changes,8);
                    for(std::size_t k=0;k<changes;++k){const auto slot=tx.u(states+k*8),bone=tx.u(states+k*8+4);need(slot<stripBoneLimit&&bone<boneCount);palette[slot]=int(bone);}
                    corners=checked_add(corners,n);
                    // Bound expanded SMD corners across all bodies, including
                    // repeated indices; the compact VVD count is insufficient.
                    if(corners>1000000)
                        throw std::runtime_error("group reader expanded corner budget exceeded (limit 1000000)");
                    budget.material(checked_multiply(n/3,names[material].size()));
                    std::size_t maxVertexBones=0;
                    std::array<bool,128> triangleBones{};std::size_t triangleBoneCount=0;
                    for(std::size_t k=0;k<n;++k) {
                        if(k%3==0){
                            output.geometry.triangleMaterials.push_back(names[material]);
                            triangleBones.fill(false);triangleBoneCount=0;
                        }
                        const auto index=tx.shortValue(indices+(start+k)*2);need(index>=fv&&index<fv+vc);
                        const auto v=verts+index*9;const auto original=tx.shortValue(v+4),nw=tx.byte(v+3);need(original<nv&&nw>0&&nw<=vertexBoneLimit);
                        maxVertexBones=std::max(maxVertexBones,std::size_t(nw));
                        const auto source=64+(total+first+original)*48;need(vd.byte(source+15)==nw);
                        SmdDocument::Vertex vertex{};vertex.bone=int(vd.byte(source+12));
                        vertex.x=vd.f(source+16);vertex.y=vd.f(source+20);vertex.z=vd.f(source+24);
                        vertex.nx=vd.f(source+28);vertex.ny=vd.f(source+32);vertex.nz=vd.f(source+36);
                        const auto normalLength=vertex.nx*vertex.nx+vertex.ny*vertex.ny+vertex.nz*vertex.nz;
                        need(std::abs(normalLength-1)<=1e-3);
                        vertex.u=vd.f(source+40);vertex.v=vd.f(source+44);double sum=0;
                        for(std::size_t w=0;w<nw;++w) {
                            const auto bone=vd.byte(source+12+w),slot=tx.byte(v+6+w),weightIndex=tx.byte(v+w);
                            need(bone<boneCount&&weightIndex==w&&slot<stripBoneLimit&&palette[slot]==int(bone));
                            if(!triangleBones[bone]){triangleBones[bone]=true;need(++triangleBoneCount<=triangleBoneLimit);}
                            const auto weight=vd.f(source+w*4);need(weight>0&&weight<=1);
                            for(const auto& previous:vertex.weights)need(previous.first!=int(bone));
                            sum+=weight;vertex.weights.emplace_back(int(bone),weight);
                        }
                        need(std::abs(sum-1)<=1e-4);output.geometry.vertices.push_back(std::move(vertex));
                    }
                    // DX90 shader strips encode the maximum per-vertex blend count,
                    // not the number of distinct bones in the hardware palette.
                    need(maxVertexBones==blend);
                }
                need(coveredIndices==ni);
            }
            covered+=nv;
        }
        need(covered==count);total+=count;output.geometry.triangles=output.geometry.triangleMaterials.size();result.push_back(std::move(output));
    }
    }
    need(total==vertices&&!result.empty());return result;
}
std::vector<ModelDocument::Sequence> read_experimental_group_animations(const ExperimentalBindGroup& group) {
    const auto models=read_experimental_group_geometry(group);const auto& bind=models.front().geometry;
    ReadBudget budget;
    const Input md{group.mdl,budget};const auto count=md.u(180),sequences=md.u(188);
    need(count>0&&count<=256&&count==sequences);
    const auto animations=md.u(184),table=md.u(192),boneBase=md.u(160);
    md.span(animations,count,100);md.span(table,count,212);
    std::vector<std::array<double,6>> scales(bind.bones.size());
    for(std::size_t b=0;b<scales.size();++b)for(std::size_t c=0;c<6;++c)scales[b][c]=md.f(boneBase+b*216+72+c*4);
    std::vector<ModelDocument::Sequence> result;std::size_t retained=0;
    for(std::size_t i=0;i<count;++i) {
        const auto seq=table+i*212,anim=animations+i*100;
        need(md.relative(seq,seq)==0&&md.relative(anim,anim)==0&&(md.u(seq+12)&~(5u|sequence_metadata_flags))==0&&md.u(anim+12)==(md.u(seq+12)&37u));
        need(md.u(seq+56)==1&&md.u(seq+68)==1&&md.u(seq+72)==1&&
             md.u(seq+76)==0xffffffffu&&md.u(seq+80)==0xffffffffu&&
             md.shortValue(md.relative(seq,seq+60))==i);
        // Only the writer's basic sequence semantics are recoverable. Check
        // both counts and offsets so malformed/unsupported metadata is never
        // silently discarded, including event, hierarchy and zero-frame data.
        need(md.u(seq+16)==0xffffffffu);
        for(auto field:{64u,84u,88u,92u,96u,100u,124u,
                       128u,136u,140u,144u,160u,164u,168u,172u,
                       176u,180u,188u,192u,196u,200u,204u,208u})need(md.u(seq+field)==0);
        for(auto field:{28u,32u,36u,40u,44u,48u,52u,60u,64u,68u,
                       72u,76u,80u,84u,88u,92u,96u})need(md.u(anim+field)==0);
        auto metadata=read_sequence_metadata(group.mdl,seq,md.u(anim+16));
        const auto entry=md.u(seq+112),exit=md.u(seq+116),reverse=md.u(seq+120),nodes=md.u(248);need(entry<=nodes&&exit<=nodes&&bool(entry)==bool(exit)&&reverse<=1&&(!reverse||entry));
        if(entry){metadata.entryNode=md.text(md.u(md.u(256)+(entry-1)*4));metadata.exitNode=md.text(md.u(md.u(256)+(exit-1)*4));metadata.reverseTransition=reverse!=0;}
        const auto weights=md.relative(seq,seq+156);md.span(weights,bind.bones.size(),4);
        std::vector<double> sequenceWeights;
        for(std::size_t b=0;b<bind.bones.size();++b){const auto weight=md.f(weights+b*4);need(weight>=0&&weight<=1&&(!(metadata.flags&32u)||weight==0));sequenceWeights.push_back(weight);}
        const auto frames=md.u(anim+16);need(frames>0&&frames<=5000&&md.f(seq+132)==frames-1);
        retained=checked_add(retained,checked_multiply(frames,bind.bones.size()));need(retained<=1000000);
        const auto chain=md.relative(anim,anim+56);std::size_t owner=chain,end=chain;
        // Walk canonical generated channels to find exact chain end before copy.
        for(std::size_t b=0;b<bind.bones.size();++b) {
            need(md.byte(owner)==b&&md.byte(owner+1)==((md.u(anim+12)&4u)?28:12));end=checked_add(owner,16);
            for(std::size_t c=0;c<6;++c) {
                const auto channel=owner+4+(c<3?6:0);need(md.shortValue(channel+(c%3)*2)+channel==end);
                std::size_t f=0;
                while(f<frames) {
                    const auto valid=md.byte(end),total=md.byte(end+1);
                    need(valid>0&&valid<=total&&total<=frames-f&&!(valid==1&&total==1&&frames-f!=1));
                    md.span(end+2,valid,2);end=checked_add(end,2+valid*2);f+=total;
                }
            }
            const auto next=md.shortValue(owner+2);
            need(b+1<bind.bones.size()?(next>0&&next<=32767&&owner+next==end):next==0);owner=end;
        }
        EncodedAnimation encoded;encoded.scales=scales;encoded.frameCount=frames;encoded.delta=(md.u(anim+12)&4u)!=0;
        encoded.chain.assign(group.mdl.begin()+chain,group.mdl.begin()+end);
        auto clip=decode_animation(bind,encoded,md.text(md.relative(seq,seq+4)),md.f(anim+8),(md.u(seq+12)&1u)!=0);
        clip.metadata=metadata;clip.weights=std::move(sequenceWeights);
        const auto movementCount=md.u(anim+20);need(movementCount<=64&&(!clip.delta||movementCount==0));
        if(movementCount){const auto rows=md.relative(anim,anim+24);md.span(rows,movementCount,44);int previous=0;
            for(std::size_t j=0;j<movementCount;++j){const auto row=rows+j*44;ModelDocument::Sequence::Movement key;key.endFrame=md.u(row);key.flags=md.u(row+4);key.v0=md.f(row+8);key.v1=md.f(row+12);key.angle=md.f(row+16);
                need(key.endFrame>previous&&std::size_t(key.endFrame)<frames&&(key.flags&2496u)&&!(key.flags&~6592u)&&key.v0>=0&&key.v1>=0);previous=key.endFrame;
                double norm=0;for(std::size_t c=0;c<3;++c){key.direction[c]=md.f(row+20+c*4);key.position[c]=md.f(row+32+c*4);norm+=key.direction[c]*key.direction[c];
                    const double prior=clip.movements.empty()?0:clip.movements.back().position[c];const double displacement=key.position[c]-prior;const double expected=key.direction[c]*(key.v0+key.v1)*0.5;
                    need(std::abs(displacement-expected)<=0.0001*std::max(1.0,std::abs(expected)));// Later rotateto commands may rotate paths outside their original extraction axes.
                }need(std::abs(norm-1)<0.0001||(norm==0&&key.v0==0&&key.v1==0));clip.movements.push_back(key);
            }
        }else need(md.u(anim+24)==0);
        need(md.text(md.relative(anim,anim+4))==clip.name);result.push_back(std::move(clip));
    }
    std::vector<unsigned> layerState(result.size());
    auto visitLayer=[&](auto&& self,std::size_t index)->void{
        need(layerState[index]!=1);if(layerState[index]==2)return;layerState[index]=1;
        for(const auto& name:result[index].metadata.addLayers){
            const auto found=std::find_if(result.begin(),result.end(),[&](const auto& clip){return clip.name==name.name;});
            need(found!=result.end());self(self,std::size_t(found-result.begin()));
        }
        layerState[index]=2;
    };
    for(std::size_t i=0;i<result.size();++i)visitLayer(visitLayer,i);
    return result;
}
}
