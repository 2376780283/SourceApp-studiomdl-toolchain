#include "model_toolchain/project_export.h"
#include "../core/hitboxes.h"
#include "../core/attachments.h"
#include "model_toolchain/qc_flags.h"
#include "../core/sequence_metadata.h"
#include "../core/pose_parameters.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/group_read.h"
#include "model_toolchain/coordinates.h"
#include "model_toolchain/smd_export.h"
#include <iomanip>
#include <cstring>
#include <cmath>
#include <locale>
#include <sstream>
#include <set>
#include <stdexcept>
namespace model_toolchain {
namespace {
std::string quote(const std::string& value,bool empty=false) {
    if((value.empty()&&!empty)||value.size()>4096)throw std::runtime_error("project export name invalid");
    for(unsigned char c:value)if(c<32||c==127||c=='"')throw std::runtime_error("project export name invalid");
    return '"'+value+'"';
}
std::string folded(std::string value) {
    for(auto& c:value)if(c>='A'&&c<='Z')c=char(c+32);
    return value;
}
std::string contentsToQc(std::uint32_t contents) {
    constexpr std::uint32_t solid=1u,grate=8u,monster=0x02000000u,ladder=0x20000000u;
    if(contents&~(solid|grate|monster|ladder))throw std::runtime_error("project export unsupported model contents");
    std::string result;
    auto add=[&](const char* token){if(!result.empty())result+=' ';result+=token;};
    if(contents&grate)add("grate");
    if(contents&solid)add("solid");else add("notsolid");
    if((contents&grate)&&(contents&solid))throw std::runtime_error("project export contents combination is not representable in QC");
    if(contents&ladder)add("ladder");
    if(contents&monster)add("monster");
    return result;
}
}
std::vector<ProjectTextFile> export_experimental_project(const ExperimentalBindGroup& group,std::size_t budget) {
    ModelDocument recovered;recovered.models=read_experimental_group_geometry(group);
    recovered.sequences=read_experimental_group_animations(group);
    auto textAt=[&](std::size_t at) {
        std::string value;
        for(std::size_t i=0;i<=4096;++i) {
            const auto pos=checked_add(at,i);
            if(pos>=group.mdl.size())throw std::runtime_error("project export metadata truncated");
            if(!group.mdl[pos])return value;value+=char(group.mdl[pos]);
        }
        throw std::runtime_error("project export metadata invalid");
    };
    const auto surfaceProperty=textAt(read_u32(group.mdl,308));
    if(surfaceProperty.empty()||surfaceProperty.size()>4096||std::any_of(surfaceProperty.begin(),surfaceProperty.end(),[](unsigned char c){return c<32||c==127;}))
        throw std::runtime_error("project export invalid surface property");
    const auto boneBase=read_u32(group.mdl,160);
    std::vector<std::pair<std::string,std::string>> jointSurfaceProperties;
    std::vector<std::pair<std::string,std::uint32_t>> jointContents;
    constexpr std::uint32_t supportedJointContents=1u|8u|0x02000000u|0x20000000u;
    for(std::size_t b=0;b<recovered.models.front().geometry.bones.size();++b) {
        const auto owner=boneBase+b*216;
        const auto boneFlags=read_u32(group.mdl,owner+160);
        if((boneFlags&~0x007fff1fu)!=0||!(boneFlags&0x400u))
            throw std::runtime_error("project export unsupported bone properties");
        if(boneFlags&0x40000u)recovered.boneMerges.push_back(recovered.models.front().geometry.bones[b].name);
        for(const auto bit:{8u,16u})if(boneFlags&bit)recovered.screenAlignedBones.emplace_back(recovered.models.front().geometry.bones[b].name,bit);
        const auto contents=read_u32(group.mdl,owner+180);
        if(contents&~supportedJointContents)throw std::runtime_error("project export unsupported bone contents");
        const auto parent=recovered.models.front().geometry.bones[b].parent;
        const auto inheritedContents=parent<0?read_u32(group.mdl,296):read_u32(group.mdl,boneBase+static_cast<std::size_t>(parent)*216+180);
        if(contents!=inheritedContents)jointContents.emplace_back(recovered.models.front().geometry.bones[b].name,contents);
        const auto surface=textAt(checked_add(owner,read_u32(group.mdl,owner+176)));
        if(surface.empty()||surface.size()>4096)throw std::runtime_error("project export invalid bone surface property");
        std::string inherited=surfaceProperty;
        for(auto ancestor=parent;ancestor>=0;ancestor=recovered.models.front().geometry.bones[static_cast<std::size_t>(ancestor)].parent){
            const auto ancestorOwner=boneBase+static_cast<std::size_t>(ancestor)*216;
            const auto ancestorSurface=textAt(checked_add(ancestorOwner,read_u32(group.mdl,ancestorOwner+176)));
            if(ancestorSurface!=surfaceProperty){inherited=ancestorSurface;break;}
        }
        if(surface!=inherited)jointSurfaceProperties.emplace_back(recovered.models.front().geometry.bones[b].name,surface);
    }
    auto document=unrotate_document_z90(recovered);
    for(auto& model:document.models)for(auto& v:model.geometry.vertices)v.v=1-v.v;
    // Bounded header strings, never permit scanning outside the fixed name slot.
    std::string modelName;
    for(std::size_t i=12;i<76&&group.mdl[i];++i)modelName+=char(group.mdl[i]);
    if(modelName.size()==64||modelName.find("..")!=std::string::npos||modelName.empty()||
       modelName.front()=='/'||modelName.front()=='\\'||modelName.find(':')!=std::string::npos||
       modelName.size()<4||folded(modelName.substr(modelName.size()-4))!=".mdl")
        throw std::runtime_error("project export model name invalid");
    std::vector<ProjectTextFile> files;std::size_t used=0;
    std::string qc;
    auto appendQc=[&](const std::string& text) {
        if(text.size()>budget-used)throw std::runtime_error("project export byte budget exceeded");
        used+=text.size();qc+=text;
    };
    appendQc("$modelname "+quote(modelName)+"\n");
    appendQc("$surfaceprop "+quote(surfaceProperty)+"\n");
    for(const auto& bone:recovered.boneMerges)appendQc("$bonemerge "+quote(bone)+"\n");
    for(std::size_t b=0;b<recovered.models.front().geometry.bones.size();++b){
        const auto flags=read_u32(group.mdl,read_u32(group.mdl,160)+b*216+160);
        for(const auto bit:{0x00200000u,0x00400000u})if(flags&bit)
            appendQc(std::string("$bonesaveframe ")+quote(recovered.models.front().geometry.bones[b].name)+(bit==0x00200000u?" position\n":" rotation\n"));
    }
    for(const auto& [bone,flags]:recovered.screenAlignedBones)appendQc("$screenalign "+quote(bone)+(flags==8u?" sphere\n":" cylinder\n"));
    for(const auto& [bone,surface]:jointSurfaceProperties)appendQc("$jointsurfaceprop "+quote(bone)+" "+quote(surface)+"\n");
    appendQc("$contents "+contentsToQc(read_u32(group.mdl,296))+"\n");
    for(const auto& [bone,contents]:jointContents)appendQc("$jointcontents "+quote(bone)+" "+contentsToQc(contents)+"\n");
    for(const auto& pose:read_pose_parameters(group.mdl)){std::ostringstream line;line.imbue(std::locale::classic());line<<std::setprecision(17)<<"$poseparameter "<<quote(pose.name)<<' '<<pose.start<<' '<<pose.end;if(pose.looping)line<<" loop "<<pose.loop;appendQc(line.str()+"\n");}
    const auto nodes=read_u32(group.mdl,248),nodeNames=read_u32(group.mdl,256),routes=read_u32(group.mdl,252);
    for(std::size_t i=0;i<nodes;++i)appendQc("$toolchain_node "+quote(textAt(read_u32(group.mdl,nodeNames+i*4)))+"\n");
    for(std::size_t i=0;i<nodes;++i)for(std::size_t j=0;j<nodes;++j)appendQc("$toolchain_route "+std::to_string(i+1)+" "+std::to_string(j+1)+" "+std::to_string(group.mdl.at(routes+i*nodes+j))+"\n");
    emit_hitbox_qc(group.mdl,appendQc);
    emit_attachment_qc(group.mdl,appendQc);
    const auto flags=read_u32(group.mdl,152);
    validate_qc_header_flags(flags);
    for(const auto& flag:qcHeaderFlags) if(flags&flag.bit)
        appendQc(std::string(flag.command)+"\n");
    auto scalar=[&](std::size_t offset) {
        const auto bits=read_u32(group.mdl,offset);float value;std::memcpy(&value,&bits,4);
        if(!std::isfinite(value))throw std::runtime_error("project export nonfinite header metadata");
        return static_cast<double>(value);
    };
    auto metadataLine=[&](const char* command,const std::vector<double>& values) {
        std::ostringstream line;line.imbue(std::locale::classic());line<<command<<std::setprecision(17);
        for(auto value:values)line<<' '<<value;
        appendQc(line.str()+"\n");
    };
    if(const auto hdr2=read_u32(group.mdl,400)) {
        const auto cosine=scalar(checked_add(hdr2,12));
        if(cosine < -1||cosine > 1)throw std::runtime_error("invalid max eye deflection cosine");
        metadataLine("$maxeyedeflection",{std::acos(cosine)*180/std::acos(-1.0)});
    }
    if(group.mdl.at(378))metadataLine("$allowrootlods",{static_cast<double>(group.mdl.at(378))});
    if(flags&0x2000u)metadataLine("$constantdirectionallight",{group.mdl.at(376)/255.0});
    metadataLine("$eyeposition",{scalar(84),-scalar(80),scalar(88)});
    metadataLine("$illumposition",{scalar(96),-scalar(92),scalar(100)});
    for(const auto& bounds:std::vector<std::pair<const char*,std::size_t>>{{"$bbox",104},{"$cbox",128}}) {
        std::vector<double> values;for(std::size_t i=0;i<6;++i)values.push_back(scalar(bounds.second+4*i));
        for(std::size_t i=0;i<3;++i)if(values[i]>values[i+3])throw std::runtime_error("project export inverted header bounds");
        metadataLine(bounds.first,values);
    }
    const auto dirs=read_u32(group.mdl,212),table=read_u32(group.mdl,216);
    if(dirs>128)throw std::runtime_error("project export directories invalid");
    for(std::size_t i=0;i<dirs;++i) {
        const auto at=read_u32(group.mdl,checked_add(table,i*4));std::string path;bool ended=false;
        for(std::size_t c=0;c<=4096;++c) {
            const auto pos=checked_add(at,c);if(pos>=group.mdl.size())throw std::runtime_error("project export directory truncated");
            if(!group.mdl[pos]){ended=true;break;}path+=char(group.mdl[pos]);
        }
        if(!ended)throw std::runtime_error("project export directory invalid");
        appendQc("$cdmaterials "+quote(path,true)+"\n");
    }
    const auto textureCount=read_u32(group.mdl,204),textureTable=read_u32(group.mdl,208);
    const auto skinRefs=read_u32(group.mdl,220),skinFamilies=read_u32(group.mdl,224),skinTable=read_u32(group.mdl,228);
    std::set<std::string> usedMaterials;
    for(const auto& model:document.models)for(const auto& name:model.geometry.triangleMaterials)usedMaterials.insert(name);
    if(skinFamilies>1||usedMaterials.size()!=textureCount){
        std::vector<std::string> textureNames;
        for(std::size_t i=0;i<textureCount;++i){const auto at=textureTable+i*64;textureNames.push_back(textAt(at+read_u32(group.mdl,at)));}
        appendQc("$texturegroup \"skinfamilies\"\n{\n");
        for(std::size_t f=0;f<skinFamilies;++f){
            appendQc(" {");
            for(std::size_t r=0;r<skinRefs;++r){const auto at=skinTable+(f*skinRefs+r)*2;
                const auto id=std::uint16_t(group.mdl.at(at))|(std::uint16_t(group.mdl.at(at+1))<<8);
                if(std::size_t(id)>=textureNames.size())throw std::runtime_error("project export invalid skin material");
                appendQc(" "+quote(textureNames[id]));
            }
            appendQc(" }\n");
        }
        appendQc("}\n");
    }
    auto append=[&](std::string name,std::string text) {
        if(text.size()>budget-used)throw std::runtime_error("project export byte budget exceeded");
        used+=text.size();files.push_back({std::move(name),std::move(text)});
    };
    std::set<std::string> bodies,sequences;
    const auto bodyTable=read_u32(group.mdl,236);std::size_t modelIndex=0;
    for(std::size_t b=0;b<read_u32(group.mdl,232);++b){
        const auto owner=bodyTable+b*16;const auto bodyName=textAt(owner+read_u32(group.mdl,owner));
        if(!bodies.insert(folded(bodyName)).second)throw std::runtime_error("project export duplicate body name");
        const auto count=read_u32(group.mdl,owner+4);const auto table=owner+read_u32(group.mdl,owner+12);
        const bool grouped=count>1||read_u32(group.mdl,table+80)==0;
        if(grouped)appendQc("$bodygroup "+quote(bodyName)+"\n{\n");
        for(std::size_t i=0;i<count;++i){
            if(read_u32(group.mdl,table+i*148+80)==0){appendQc(" blank\n");continue;}
            const auto name="body_"+std::to_string(modelIndex++)+".smd";
            appendQc(grouped?" studio "+quote(name)+"\n":"$body "+quote(bodyName)+" "+quote(name)+"\n");
        }
        if(grouped)appendQc("}\n");
    }
    for(std::size_t i=0;i<document.models.size();++i) {
        const auto& model=document.models[i];const auto name="body_"+std::to_string(i)+".smd";

        append(name,write_smd(model.geometry,std::min(std::size_t(32*1024*1024),budget-used),SmdMaterialSyntax::PcRawLine));
    }
    for(std::size_t i=0;i<document.sequences.size();++i) {
        const auto& clip=document.sequences[i];const auto name="animation_"+std::to_string(i)+".smd";
        if(!sequences.insert(folded(clip.name)).second)throw std::runtime_error("project export duplicate sequence name");
        std::ostringstream fps;fps.imbue(std::locale::classic());fps<<std::setprecision(17)<<clip.fps;
        const auto weightName="recovered_weights_"+std::to_string(i);
        if(!clip.weights.empty()){
            appendQc("$weightlist "+quote(weightName)+" {\n");
            for(std::size_t b=0;b<clip.bones.size();++b){std::ostringstream value;value.imbue(std::locale::classic());value<<std::setprecision(17)<<clip.weights.at(b);appendQc(" "+quote(clip.bones[b].name)+" "+value.str()+"\n");}
            appendQc("}\n");
        }
        appendQc("$sequence "+quote(clip.name)+" "+quote(name)+" { fps "+fps.str()+(clip.loop?" loop":"")+(clip.delta?" predelta":""));
        if(!clip.weights.empty())appendQc(" weightlist "+quote(weightName));
        emit_sequence_options(clip.metadata,appendQc);
        for(const auto& key:clip.movements){
            std::ostringstream record;record.imbue(std::locale::classic());record<<std::setprecision(17)<<"\n toolchain_movement "<<key.endFrame<<' '<<key.flags<<' '<<key.v0<<' '<<key.v1<<' '<<key.angle;
            for(auto value:key.direction)record<<' '<<value;for(auto value:key.position)record<<' '<<value;appendQc(record.str());
        }
        appendQc("\n}\n");
        SmdDocument animation;animation.bones=clip.bones;animation.skeleton=clip.frames;animation.frames=clip.frames.size();
        append(name,write_smd(animation,std::min(std::size_t(8*1024*1024),budget-used),SmdMaterialSyntax::PcRawLine));
    }
    // QC bytes were charged incrementally, including before each SMD export.
    files.push_back({"model.qc",std::move(qc)});return files;
}
}
