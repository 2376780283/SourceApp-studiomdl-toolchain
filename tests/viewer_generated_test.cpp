#include "model_toolchain/animated_group.h"
#include "model_toolchain/animation_decode.h"
#include "model_toolchain/coordinates.h"
#include "model_toolchain/group_read.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/smd_export.h"
#include "model_toolchain/project_export.h"
#include <fstream>
#include "source_geometry.h"
#include "source_bones.h"
#include "source_animation.h"
#include <stdexcept>
using namespace model_toolchain;
int main(int argc,char** argv) {
    if(argc!=2) throw std::runtime_error("arguments");
    const auto built=build_document(std::filesystem::path(argv[1])/"two-bone/model.qc");
    if(!built.ok()) throw std::runtime_error("fixture");
    auto doc=built.document; auto& clip=doc.sequences[0];clip.frames.clear();
    for(int f=0;f<300;++f) {
        auto frame=doc.models[0].geometry.skeleton[0]; frame.time=f;
        frame.poses[0].x+=f*0.01; frame.poses[0].y-=f*0.003; frame.poses[0].z+=f*0.002;
        frame.poses[1].rx+=f*0.001; frame.poses[1].ry-=f*0.0007; frame.poses[1].rz+=f*0.002;
        clip.frames.push_back(frame);
    }
    const BindContainerMetadata meta{"viewer.mdl","default",{},123,MdlModelProfile::Legacy148};
    const std::vector<BindBoneProperties> props(2,{0,1,"default"});
    auto group=write_experimental_animated_group(doc,props,meta,true,2);
    const auto project=export_experimental_project(group);
    std::size_t projectSize=0;for(const auto& file:project)projectSize+=file.text.size();
    if(export_experimental_project(group,projectSize).size()!=project.size())throw std::runtime_error("project exact budget differs");
    bool budgetRejected=false;
    try{export_experimental_project(group,projectSize-1);}catch(const std::runtime_error&){budgetRejected=true;}
    if(!budgetRejected)throw std::runtime_error("project budget accepted");
    const auto recovered=read_experimental_group_geometry(group);
    if(recovered.size()!=1||recovered[0].geometry.vertices.size()!=3||write_smd(recovered[0].geometry).empty())
        throw std::runtime_error("generated geometry recovery differs");
    auto rejectGeometry=[](const ExperimentalBindGroup& input) {
        try{read_experimental_group_geometry(input);}catch(const std::runtime_error&){return;}
        throw std::runtime_error("corrupt geometry accepted");
    };
    auto damaged=group;damaged.mdl[236]=255;rejectGeometry(damaged);
    damaged=group;damaged.vvd[15]=2;rejectGeometry(damaged);
    damaged=group;damaged.vtx.resize(40);rejectGeometry(damaged);
    damaged=group;damaged.mdl[240]=1;rejectGeometry(damaged);
    const auto diskBones=read_u32(group.mdl,160);
    for(auto offset:{44u,96u,144u,172u}) {
        damaged=group;
        const auto at=diskBones+offset;
        damaged.mdl[at]=0;damaged.mdl[at+1]=0;damaged.mdl[at+2]=128;damaged.mdl[at+3]=63;
        rejectGeometry(damaged);
    }
    // Quaternion sign is not a change of rotation.
    damaged=group;
    for(std::size_t b=0;b<2;++b)for(std::size_t c=0;c<4;++c)damaged.mdl[diskBones+b*216+44+c*4+3]^=128;
    read_experimental_group_geometry(damaged);
    // Many texture entries alias one long string: small input, large scan work.
    damaged=group;
    auto patchWord=[](std::vector<std::uint8_t>& data,std::size_t at,std::size_t value) {
        for(std::size_t c=0;c<4;++c)data[at+c]=static_cast<std::uint8_t>(value>>(c*8));
    };
    // Compact repeated indices expand past the old 240000-corner cap.
    // Aliased groups must still charge a single budget across the whole read.
    {
        auto large=group;
        const auto body=read_u32(large.vtx,32);
        const auto model=body+read_u32(large.vtx,body+4);
        const auto lod=model+read_u32(large.vtx,model+4);
        const auto mesh=lod+read_u32(large.vtx,lod+4);
        const auto header=mesh+read_u32(large.vtx,mesh+4);
        const auto verts=header+read_u32(large.vtx,header+4);
        const auto indices=header+read_u32(large.vtx,header+12);
        const auto strip=header+read_u32(large.vtx,header+20);
        constexpr std::size_t cornerCount=240003;
        const auto repeated=large.vtx.size();
        for(std::size_t i=0;i<cornerCount;++i){
            large.vtx.push_back(group.vtx[indices+(i%3)*2]);
            large.vtx.push_back(group.vtx[indices+(i%3)*2+1]);
        }
        patchWord(large.vtx,header+8,cornerCount);
        patchWord(large.vtx,header+12,repeated-header);
        patchWord(large.vtx,strip,cornerCount);
        const auto expanded=read_experimental_group_geometry(large);
        if(expanded[0].geometry.vertices.size()!=cornerCount)
            throw std::runtime_error("large corner recovery differs");
        const auto headers=large.vtx.size();
        const std::vector<std::uint8_t> templateHeader(large.vtx.begin()+header,large.vtx.begin()+header+33);
        for(std::size_t i=0;i<5;++i){
            const auto owner=large.vtx.size();
            large.vtx.insert(large.vtx.end(),templateHeader.begin(),templateHeader.end());
            patchWord(large.vtx,owner+4,verts-owner);
            patchWord(large.vtx,owner+12,repeated-owner);
            patchWord(large.vtx,owner+20,strip-owner);
        }
        patchWord(large.vtx,mesh,5);
        patchWord(large.vtx,mesh+4,headers-mesh);
        try {
            read_experimental_group_geometry(large);
            throw std::logic_error("expanded corner budget accepted");
        } catch(const std::runtime_error& e) {
            if(std::string(e.what())!="group reader expanded corner budget exceeded (limit 1000000)")throw;
        }
    }
    const std::size_t aliases=2050,textureTable=damaged.mdl.size();
    damaged.mdl.resize(textureTable+aliases*64,0);
    const auto skinTable=damaged.mdl.size();damaged.mdl.resize(skinTable+aliases*2,0);
    const auto sharedName=damaged.mdl.size();damaged.mdl.insert(damaged.mdl.end(),4096,'x');damaged.mdl.push_back(0);
    for(std::size_t i=0;i<aliases;++i) {
        patchWord(damaged.mdl,textureTable+i*64,sharedName-textureTable-i*64);
        damaged.mdl[skinTable+i*2]=static_cast<std::uint8_t>(i);
        damaged.mdl[skinTable+i*2+1]=static_cast<std::uint8_t>(i>>8);
    }
    for(auto entry:{std::pair<std::size_t,std::size_t>{204,aliases},{208,textureTable},
                    {220,aliases},{228,skinTable},{76,damaged.mdl.size()}})
        patchWord(damaged.mdl,entry.first,entry.second);
    try {
        read_experimental_group_geometry(damaged);
        throw std::logic_error("aliased text budget accepted");
    } catch(const std::runtime_error& e) {
        if(std::string(e.what())!="group reader work budget exceeded")throw;
    }
    auto rejectAnimation=[](const ExperimentalBindGroup& input) {
        try{read_experimental_group_animations(input);}catch(const std::runtime_error&){return;}
        throw std::runtime_error("corrupt animation accepted");
    };
    const auto seqOffset=read_u32(group.mdl,192),animOffset=read_u32(group.mdl,184);
    for(auto field:{std::size_t(seqOffset+148),std::size_t(seqOffset+56),std::size_t(animOffset+52)}) {
        damaged=group;damaged.mdl[field]=2;rejectAnimation(damaged);
    }
    for(auto offset:{24u,28u,112u,136u,172u,180u,188u}) {
        damaged=group;damaged.mdl[seqOffset+offset]=1;rejectAnimation(damaged);
    }
    for(auto offset:{24u,64u,76u,80u,88u,92u}) {
        damaged=group;damaged.mdl[animOffset+offset]=1;rejectAnimation(damaged);
    }
    damaged=group;damaged.mdl[seqOffset+132]=0;damaged.mdl[seqOffset+133]=0;
    damaged.mdl[seqOffset+134]=0;damaged.mdl[seqOffset+135]=0;rejectAnimation(damaged);
    const auto chainOffset=animOffset+read_u32(group.mdl,animOffset+56);
    damaged=group;damaged.mdl[chainOffset+16]=0;rejectAnimation(damaged);
    auto localMeta=meta;localMeta.modelProfile=MdlModelProfile::Local156;
    rejectGeometry(write_experimental_animated_group(doc,props,localMeta,true,2));
    finalize_experimental_group_checksum(group);
    const auto expected=group.mdl; finalize_experimental_group_checksum(group);
    if(group.mdl!=expected) throw std::runtime_error("checksum finalization not deterministic");
    auto malformed=group; malformed.vtx.resize(4); const auto unchanged=malformed.mdl;
    bool rejected=false; try{finalize_experimental_group_checksum(malformed);}catch(const std::runtime_error&){rejected=true;}
    if(!rejected||malformed.mdl!=unchanged) throw std::runtime_error("checksum failure mutated group");
    const viewer::source::Reader mdl(group.mdl,"generated.mdl"),vvd(group.vvd,"generated.vvd"),vtx(group.vtx,"generated.vtx");
    const auto sequenceBase=mdl.u32(192);
    for(std::size_t c=0;c<3;++c) {
        if(mdl.u32(104+c*4)!=mdl.u32(sequenceBase+32+c*4)||
           mdl.u32(116+c*4)!=mdl.u32(sequenceBase+44+c*4)||mdl.u32(128+c*4)||mdl.u32(140+c*4))
            throw std::runtime_error("default hull/view differs");
    }
    const auto geometry=viewer::source::buildStaticGeometry(mdl,vvd,vtx);
    const auto bones=viewer::source::readBones(mdl);
    const auto sequences=viewer::source::readSequences(mdl,bones);
    const auto recoveredClips=read_experimental_group_animations(group);
    if(recoveredClips.size()!=1||recoveredClips[0].frames.size()!=300)
        throw std::runtime_error("generated animation recovery differs");
    if(geometry.meshes.size()!=1||bones.size()!=2||sequences.size()!=1||sequences[0].frames!=300||
       !sequences[0].diagnostic.empty()||sequences[0].poses.size()!=600)
        throw std::runtime_error("viewer generated contract: meshes="+std::to_string(geometry.meshes.size())+" bones="+std::to_string(bones.size())+" sequences="+std::to_string(sequences.size())+" diagnostic="+(sequences.empty()?"missing":sequences[0].diagnostic)+" frames="+(sequences.empty()?"0":std::to_string(sequences[0].frames))+" poses="+(sequences.empty()?"0":std::to_string(sequences[0].poses.size())));
    ModelDocument rebuilt;rebuilt.modelName="roundtrip.mdl";rebuilt.models=recovered;rebuilt.sequences=recoveredClips;
    // Reader returns final UV; existing writer flips once, so undo it explicitly.
    for(auto& body:rebuilt.models)for(auto& v:body.geometry.vertices)v.v=1-v.v;
    const auto rebuiltGroup=write_experimental_animated_group(rebuilt,props,meta,false,2);
    const auto rebuiltClips=read_experimental_group_animations(rebuiltGroup);
    const auto rebuiltModels=read_experimental_group_geometry(rebuiltGroup);
    if(rebuiltModels[0].geometry.vertices.size()!=recovered[0].geometry.vertices.size())
        throw std::runtime_error("roundtrip geometry differs");
    for(std::size_t f=0;f<300;++f)for(std::size_t b=0;b<2;++b) {
        const auto& a=recoveredClips[0].frames[f].poses[b];const auto& z=rebuiltClips[0].frames[f].poses[b];
        for(auto delta:{a.x-z.x,a.y-z.y,a.z-z.z,a.rx-z.rx,a.ry-z.ry,a.rz-z.rz})
            if(std::abs(delta)>0.0002)throw std::runtime_error("roundtrip animation drift");
    }
    const auto rotated=rotate_document_z90(doc);
    const auto& bind=rotated.models[0].geometry;
    const auto encoded=encode_animation(bind,rotated.sequences[0]);
    const auto decoded=decode_animation(bind,encoded,clip.name,clip.fps,clip.loop);
    for(std::size_t f=0;f<300;++f) for(std::size_t b=0;b<2;++b) {
        const auto& p=decoded.frames[f].poses[b];
        const auto& recoveredPose=recoveredClips[0].frames[f].poses[b];
        if(p.x!=recoveredPose.x||p.y!=recoveredPose.y||p.z!=recoveredPose.z||
           p.rx!=recoveredPose.rx||p.ry!=recoveredPose.ry||p.rz!=recoveredPose.rz)
            throw std::runtime_error("recovered animation differs");
        const auto& actual=sequences[0].poses[f*2+b];
        if(std::abs(actual.position.x-p.x)>1e-6||std::abs(actual.position.y-p.y)>1e-6||
           std::abs(actual.position.z-p.z)>1e-6) throw std::runtime_error("viewer generated position differs");
        const auto q=viewer::source::eulerQuaternion({float(p.rx),float(p.ry),float(p.rz)});
        double dot=0; for(std::size_t c=0;c<4;++c) dot+=q[c]*actual.quaternion[c];
        if(std::abs(std::abs(dot)-1)>1e-5) throw std::runtime_error("viewer generated rotation differs");
    }
}
