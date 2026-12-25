#include "model_toolchain/animated_group.h"
#include "material_renames.h"
#include "sequence_metadata.h"
#include "pose_parameters.h"
#include "model_toolchain/qc_flags.h"
#include "model_toolchain/animation_block.h"
#include "model_toolchain/animation_bounds.h"
#include "model_toolchain/animation_decode.h"
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/coordinates.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/vtx.h"
#include "model_toolchain/vvd.h"
#include "body_groups.h"
#include "texture_groups.h"
#include "hitboxes.h"
#include "attachments.h"
#include <stdexcept>
#include <cmath>
#include <limits>
namespace model_toolchain {
void finalize_experimental_group_checksum(ExperimentalBindGroup& group) {
    auto snapshot=group.mdl;
    auto patch=[](std::vector<std::uint8_t>& bytes,std::size_t at,std::uint32_t value) {
        if(bytes.size()<4||at>bytes.size()-4) throw std::runtime_error("checksum patch outside output");
        for(std::size_t i=0;i<4;++i) bytes[at+i]=static_cast<std::uint8_t>(value>>(i*8));
    };
    if(read_u32(snapshot,0)!=0x54534449||read_u32(snapshot,4)!=49||
       read_u32(snapshot,76)!=snapshot.size()||read_u32(group.vvd,0)!=0x56534449||
       read_u32(group.vvd,4)!=4||read_u32(group.vtx,0)!=7)
        throw std::runtime_error("checksum group profile differs");
    patch(snapshot,8,0); patch(snapshot,76,0);
    const auto count=read_u32(snapshot,232),table=read_u32(snapshot,236);
    if(count>128) throw std::runtime_error("checksum body count invalid");
    for(std::size_t b=0;b<count;++b) {
        const auto owner=checked_add(table,checked_multiply(b,16));
        const auto models=read_u32(snapshot,owner+4);
        if(!models||models>32)throw std::runtime_error("checksum model count invalid");
        for(std::size_t i=0;i<models;++i){
        const auto model=checked_add(checked_add(owner,read_u32(snapshot,owner+12)),i*148);
        const auto meshes=read_u32(snapshot,model+72);
        const auto base=checked_add(model,read_u32(snapshot,model+76));
        if(meshes>32768) throw std::runtime_error("checksum mesh count invalid");
        for(std::size_t m=0;m<meshes;++m) patch(snapshot,checked_add(base,checked_add(checked_multiply(m,116),32)),0);
        }
    }
    const auto checksum=source_checksum_snapshot(snapshot);
    // Validate all destinations before mutating caller-owned arrays.
    read_u32(group.vvd,8); read_u32(group.vtx,16);
    patch(group.mdl,8,checksum); patch(group.vvd,8,checksum); patch(group.vtx,16,checksum);
}
ExperimentalBindGroup write_experimental_animated_group(const ModelDocument& source,
    const std::vector<BindBoneProperties>& properties,const BindContainerMetadata& metadata,
    bool rotate,std::size_t paletteLimit,std::size_t budget) {
    if(!paletteLimit||paletteLimit>128||source.models.empty()||source.sequences.empty())
        throw std::runtime_error("animated group outside profile");
    auto document=rotate?rotate_document_z90(source):source;
    apply_material_renames(document,document.materialRenames);
    // Bounds and serialization must use the same binary32 hitbox coordinates.
    // Normalize here as callers may construct ModelDocument without the QC frontend.
    for(auto& set:document.hitboxSets)for(auto& box:set.boxes){
        for(auto& value:box.bounds){
            if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
                throw std::runtime_error("hitbox outside binary32 range");
            value=static_cast<float>(value);
        }
    }
    const auto& bind=document.models.front().geometry;
    if(properties.size()!=bind.bones.size())throw std::runtime_error("MDL bone properties count differs");
    auto resolvedProperties=properties;
    auto foldedBone=[](std::string value){for(auto& c:value)if(c>='A'&&c<='Z')c+=32;return value;};
    std::vector<std::optional<std::string>> explicitSurface(bind.bones.size());
    std::vector<std::optional<std::uint32_t>> explicitContents(bind.bones.size());
    for(const auto& property:document.jointContents){
        const auto found=std::find_if(bind.bones.begin(),bind.bones.end(),[&](const auto& bone){return foldedBone(bone.name)==foldedBone(property.first);});
        if(found==bind.bones.end())throw std::runtime_error("joint contents bone not found");
        explicitContents[static_cast<std::size_t>(found-bind.bones.begin())]=property.second;
    }
    std::vector<std::size_t> boneOrder(bind.bones.size());
    for(std::size_t b=0;b<boneOrder.size();++b)boneOrder[b]=b;
    auto boneDepth=[&](std::size_t bone){std::size_t depth=0;for(auto parent=bind.bones[bone].parent;parent>=0;parent=bind.bones[static_cast<std::size_t>(parent)].parent)++depth;return depth;};
    std::stable_sort(boneOrder.begin(),boneOrder.end(),[&](auto a,auto b){return boneDepth(a)<boneDepth(b);});
    for(const auto b:boneOrder){if(explicitContents[b])resolvedProperties[b].contents=*explicitContents[b];else if(bind.bones[b].parent>=0)resolvedProperties[b].contents=resolvedProperties[static_cast<std::size_t>(bind.bones[b].parent)].contents;else resolvedProperties[b].contents=document.contents;}
    for(const auto& property:document.jointSurfaceProperties){
        const auto found=std::find_if(bind.bones.begin(),bind.bones.end(),[&](const auto& bone){return foldedBone(bone.name)==foldedBone(property.first);});
        if(found==bind.bones.end())throw std::runtime_error("joint surface property bone not found");
        explicitSurface[static_cast<std::size_t>(found-bind.bones.begin())]=property.second;
    }
    for(std::size_t b=0;b<resolvedProperties.size();++b){
        const auto inherited=explicitSurface[b]?*explicitSurface[b]:(bind.bones[b].parent>=0?resolvedProperties[static_cast<std::size_t>(bind.bones[b].parent)].surfaceProperty:document.surfaceProperty);
        resolvedProperties[b].surfaceProperty=inherited;
    }
    const auto prepared=prepare_bind_model(document,SmdUvPolicy::FlipV,resolvedProperties);
    ExperimentalBindGroup result;
    auto containerMetadata=metadata;
    containerMetadata.surfaceProperty=document.surfaceProperty;
    result.mdl=write_mdl49_bind_container(bind,prepared,resolvedProperties,containerMetadata,budget);
    const auto block=write_animation_block(bind,document.sequences,result.mdl.size(),budget-result.mdl.size());
    const auto old=result.mdl.size();
    result.mdl.insert(result.mdl.end(),block.bytes.begin(),block.bytes.end());
    auto patch=[&](std::size_t at,std::uint32_t v){
        if(at>result.mdl.size()-4) throw std::runtime_error("animated group patch outside output");
        for(std::size_t i=0;i<4;++i) result.mdl[at+i]=static_cast<std::uint8_t>(v>>(i*8));
    };
    // The old synthetic bind descriptors become unreachable padding. Existing
    // absolute directory/surface offsets stay valid; source tables replace header refs.
    patch(180,block.count); patch(184,static_cast<std::uint32_t>(old+block.animationOffset));
    patch(188,block.count); patch(192,static_cast<std::uint32_t>(old+block.sequenceOffset));
    write_pose_parameters(result.mdl,document.poseParameters,budget);
    for(std::size_t i=0;i<document.sequences.size();++i){const auto& name=document.sequences[i].metadata.cyclePose;if(name.empty())continue;const auto found=std::find_if(document.poseParameters.begin(),document.poseParameters.end(),[&](const auto& pose){return pose.name==name;});if(found==document.poseParameters.end())throw std::runtime_error("cycle pose parameter missing");patch(old+block.sequenceOffset+i*212+184,found-document.poseParameters.begin());}
    for(std::size_t i=0;i<document.sequences.size();++i){
        const auto seq=old+block.sequenceOffset+i*212;
        const auto& layers=document.sequences[i].metadata.addLayers;
        if(layers.empty())continue;
        const auto table=seq+read_u32(result.mdl,seq+152);
        auto fold=[](std::string name){for(auto& c:name)if(c>='A'&&c<='Z')c+=32;return name;};
        for(std::size_t j=0;j<layers.size();++j){
            if(layers[j].pose.empty())continue;
            const auto found=std::find_if(document.poseParameters.begin(),document.poseParameters.end(),[&](const auto& pose){return fold(pose.name)==fold(layers[j].pose);});
            if(found==document.poseParameters.end())throw std::runtime_error("layer pose parameter missing");
            const auto row=table+j*24;patch(row,read_u32(result.mdl,row)|(std::uint32_t(found-document.poseParameters.begin())<<16));
        }
    }
    const auto nodeCount=document.transitionNodes.size();
    if(nodeCount>128||document.transitionGraph.size()!=nodeCount*nodeCount)throw std::runtime_error("transition graph dimensions");
    if(!nodeCount)for(const auto& sequence:document.sequences)if(!sequence.metadata.entryNode.empty())throw std::runtime_error("sequence node requires transition table");
    if(nodeCount){
        for(std::size_t i=0;i<nodeCount;++i)for(std::size_t j=0;j<i;++j){auto fold=[](std::string name){for(auto& c:name)if(c>='A'&&c<='Z')c+=32;return name;};if(fold(document.transitionNodes[i])==fold(document.transitionNodes[j]))throw std::runtime_error("duplicate transition node");}
        BinaryWriter nodes(budget-result.mdl.size());const auto names=nodes.reserve(nodeCount*4);const auto graph=nodes.bytes().size();
        for(auto value:document.transitionGraph){if(value>nodeCount)throw std::runtime_error("transition route outside nodes");nodes.u8(value);}
        for(std::size_t i=0;i<nodeCount;++i){sequence_text(document.transitionNodes[i],4096,false);nodes.patch_u32(names+i*4,result.mdl.size()+nodes.bytes().size());for(unsigned char c:document.transitionNodes[i])nodes.u8(c);nodes.u8(0);}
        patch(252,result.mdl.size()+graph);patch(256,result.mdl.size()+names);patch(248,nodeCount);result.mdl.insert(result.mdl.end(),nodes.bytes().begin(),nodes.bytes().end());
        for(std::size_t i=0;i<document.sequences.size();++i){const auto& m=document.sequences[i].metadata;if(m.entryNode.empty())continue;auto index=[&](const std::string& name){const auto found=std::find(document.transitionNodes.begin(),document.transitionNodes.end(),name);if(found==document.transitionNodes.end())throw std::runtime_error("sequence transition node missing");return unsigned(found-document.transitionNodes.begin()+1);};const auto seq=old+block.sequenceOffset+i*212;patch(seq+112,index(m.entryNode));patch(seq+116,index(m.exitNode));}
    }
    patch(76,static_cast<std::uint32_t>(result.mdl.size()));
    validate_qc_header_flags(document.headerFlags);
    patch(152,document.headerFlags);
    if(document.headerMetadata.allowedRootLods)
        result.mdl.at(378)=*document.headerMetadata.allowedRootLods;
    if(bool(document.headerFlags&0x2000u)!=document.headerMetadata.constantDirectionalLight.has_value())
        throw std::runtime_error("constant directional light flag/value mismatch");
    if(document.headerMetadata.constantDirectionalLight)
        result.mdl.at(376)=*document.headerMetadata.constantDirectionalLight;
    patch(296,document.contents);
    std::size_t totalWork=0,hitboxCorners=0;
    for(const auto& set:document.hitboxSets)hitboxCorners=checked_add(hitboxCorners,checked_multiply(set.boxes.size(),8));
    for(const auto& clip:document.sequences)
        totalWork=checked_add(totalWork,checked_multiply(clip.frames.size(),checked_add(prepared.stream.vertices.size(),hitboxCorners)));
    if(totalWork>5000000) throw std::runtime_error("animated group bounds work budget exceeded");
    for(std::size_t i=0;i<document.sequences.size();++i) {
        auto bounds=sampled_animation_bounds(bind,document.sequences[i],prepared.stream,10000000,document.hitboxSets);
        const auto& clip=document.sequences[i];
        const auto encoded=encode_animation_with_scales(bind,clip,block.scales);
        auto decoded=decode_animation(bind,encoded,clip.name,clip.fps,clip.loop);decoded.metadata=clip.metadata;decoded.weights=clip.weights;
        const auto decodedBounds=sampled_animation_bounds(bind,decoded,prepared.stream,10000000,document.hitboxSets);
        for(std::size_t c=0;c<3;++c) {
            bounds.minimum[c]=std::min(bounds.minimum[c],decodedBounds.minimum[c]);
            bounds.maximum[c]=std::max(bounds.maximum[c],decodedBounds.maximum[c]);
        }
        if(!clip.metadata.addLayers.empty()){
            if(!document.headerMetadata.hull)throw std::runtime_error("addlayer requires explicit $bbox envelope");
            for(std::size_t c=0;c<3;++c){bounds.minimum[c]=std::min(bounds.minimum[c],(*document.headerMetadata.hull)[c]);bounds.maximum[c]=std::max(bounds.maximum[c],(*document.headerMetadata.hull)[c+3]);}
        }
        const auto sequence=old+block.sequenceOffset+i*212;
        for(std::size_t c=0;c<3;++c) {
            auto lowValue=static_cast<float>(bounds.minimum[c]);
            auto highValue=static_cast<float>(bounds.maximum[c]);
            if(static_cast<double>(lowValue)>bounds.minimum[c])
                lowValue=std::nextafter(lowValue,-std::numeric_limits<float>::infinity());
            if(static_cast<double>(highValue)<bounds.maximum[c])
                highValue=std::nextafter(highValue,std::numeric_limits<float>::infinity());
            BinaryWriter low(4),high(4); low.f32(lowValue); high.f32(highValue);
            patch(sequence+32+c*4,read_u32(low.bytes(),0)); patch(sequence+44+c*4,read_u32(high.bytes(),0));
            // Reference default hull uses sequence zero when no $bbox or PHY.
            // view_bb stays zero: runtime uses per-sequence clipping bounds.
            if(i==0) {
                patch(104+c*4,read_u32(low.bytes(),0)); patch(116+c*4,read_u32(high.bytes(),0));
            }
        }
    }
    auto metadataVector=[&](std::size_t offset,const auto& values) {
        if(!values)return;
        for(std::size_t i=0;i<values->size();++i) {
            const auto value=(*values)[i];
            if(!std::isfinite(value)||std::abs(value)>std::numeric_limits<float>::max())
                throw std::runtime_error("QC header metadata outside binary32 range");
            BinaryWriter scalar(4);scalar.f32(static_cast<float>(value));
            patch(offset+4*i,read_u32(scalar.bytes(),0));
        }
    };
    for(const auto* bounds:{&document.headerMetadata.hull,&document.headerMetadata.view})
        if(*bounds)for(std::size_t i=0;i<3;++i)
            if((**bounds)[i]>(**bounds)[i+3])throw std::runtime_error("QC header metadata inverted bounds");
    metadataVector(80,document.headerMetadata.eye);
    metadataVector(92,document.headerMetadata.illumination);
    metadataVector(104,document.headerMetadata.hull);
    metadataVector(128,document.headerMetadata.view);
    write_texture_groups(result.mdl,document.textureGroups,budget);
    write_hitboxes(result.mdl,document.hitboxSets,budget);
    // Absolute requests use compiler/world coordinates, not source geometry
    // origin/upaxis adjustment. Option order was already applied by the frontend.
    auto attachments=document.attachments;
    if(!attachments.empty()){
        const auto bones=prepare_bind_pose(bind);
        for(auto& attachment:attachments)if(attachment.absolute){
            std::size_t b=bind.bones.size();
            for(std::size_t i=0;i<bind.bones.size();++i)
                if(attachment_fold(bind.bones[i].name)==attachment_fold(attachment.bone)){
                    if(b!=bind.bones.size())throw std::runtime_error("ambiguous attachment bone");b=i;
                }
            if(b==bind.bones.size())throw std::runtime_error("attachment bone not found");
            validate_attachment(attachment);
            const auto world=attachment.local;const auto& inverse=bones[b].poseToBone;
            for(unsigned r=0;r<3;++r){
                for(unsigned c=0;c<3;++c){attachment.local[r*4+c]=0;for(unsigned k=0;k<3;++k)attachment.local[r*4+c]+=inverse[r*4+k]*world[k*4+c];}
                attachment.local[r*4+3]=inverse[r*4+3];for(unsigned k=0;k<3;++k)attachment.local[r*4+3]+=inverse[r*4+k]*world[k*4+3];
            }
            attachment.absolute=false;
        }
    }
    write_attachments(result.mdl,attachments,budget);
    if(document.headerMetadata.maxEyeDeflectionCosine) {
        const auto cosine=*document.headerMetadata.maxEyeDeflectionCosine;
        if(!std::isfinite(cosine)||cosine < -1||cosine > 1)
            throw std::runtime_error("invalid max eye deflection cosine");
        const auto offset=checked_add(result.mdl.size(),3)&~std::size_t(3);
        const auto end=checked_add(offset,256); // PC studiohdr2_t, no optional substructures
        if(end>budget||end>std::numeric_limits<std::uint32_t>::max())throw std::runtime_error("hdr2 byte budget exceeded");
        result.mdl.resize(end,0);
        patch(400,static_cast<std::uint32_t>(offset));
        BinaryWriter value(4);value.f32(static_cast<float>(cosine));
        patch(offset+12,read_u32(value.bytes(),0));patch(76,static_cast<std::uint32_t>(end));
    }
    const auto bones=read_u32(result.mdl,160);
    if(document.screenAlignedBones.size()>128)throw std::runtime_error("screenalign count budget exceeded");
    for(const auto& screenAlign:document.screenAlignedBones){
        const auto& name=screenAlign.first;const auto flags=screenAlign.second;
        if(flags!=8u&&flags!=16u)throw std::runtime_error("unsupported screenalign flags");
        const auto found=std::find_if(bind.bones.begin(),bind.bones.end(),[&](const auto& bone){return foldedBone(bone.name)==foldedBone(name);});
        if(found==bind.bones.end())throw std::runtime_error("screenalign bone not found");
        const auto at=bones+static_cast<std::size_t>(found-bind.bones.begin())*216+160;
        patch(at,read_u32(result.mdl,at)|flags);
    }
    if(document.boneMerges.size()>128)throw std::runtime_error("bonemerge count budget exceeded");
    if(document.boneSaveFrames.size()>128)throw std::runtime_error("bonesaveframe count budget exceeded");
    for(const auto& save:document.boneSaveFrames){
        const auto found=std::find_if(bind.bones.begin(),bind.bones.end(),[&](const auto& bone){return foldedBone(bone.name)==foldedBone(save.first);});
        if(found==bind.bones.end()||(save.second&~0x00600000u)||!save.second)throw std::runtime_error("bonesaveframe outside supported profile");
        const auto at=bones+static_cast<std::size_t>(found-bind.bones.begin())*216+160;
        patch(at,read_u32(result.mdl,at)|save.second);
    }
    for(const auto& name:document.boneMerges){
        const auto found=std::find_if(bind.bones.begin(),bind.bones.end(),[&](const auto& bone){return foldedBone(bone.name)==foldedBone(name);});
        if(found==bind.bones.end())throw std::runtime_error("bonemerge bone not found");
        for(auto b=static_cast<int>(found-bind.bones.begin());b>=0;b=bind.bones[static_cast<std::size_t>(b)].parent){
            const auto at=bones+static_cast<std::size_t>(b)*216+160;
            patch(at,read_u32(result.mdl,at)|0x40000u);
        }
    }
    for(std::size_t b=0;b<block.scales.size();++b) for(std::size_t c=0;c<6;++c) {
        BinaryWriter value(4); value.f32(block.scales[b][c]);
        patch(bones+b*216+72+c*4,read_u32(value.bytes(),0));
    }
    auto remaining=budget-result.mdl.size();
    result.vvd=write_vvd4(prepared.stream.vertices,metadata.checksum,bind.bones.size(),remaining);
    remaining-=result.vvd.size();
    const auto palettes=plan_palettes(prepared.stream,bind.bones.size(),paletteLimit);
    result.vtx=write_vtx7(prepared.stream,palettes,bind.bones.size(),paletteLimit,metadata.checksum,remaining);
    bool selection=false;std::size_t referenced=0,bodyBase=1,optionCount=0;
    if(document.bodyGroups.size()>128)throw std::runtime_error("bodygroup count budget exceeded");
    for(const auto& g:document.bodyGroups){
        if(g.name.empty()||g.name.size()>63||g.name.find('\0')!=std::string::npos||g.options.empty()||g.options.size()>32)
            throw std::runtime_error("bodygroup name/options outside profile");
        if(bodyBase>0x7fffffffu/g.options.size())throw std::runtime_error("bodygroup base overflow");
        bodyBase*=g.options.size();optionCount+=g.options.size();
        if(optionCount>128)throw std::runtime_error("bodygroup aggregate model budget exceeded");
        for(const auto& option:g.options)if(!option.blank){
            if(option.modelIndex!=referenced++)throw std::runtime_error("bodygroup models must cover geometry once in source order");
        }
        if(g.options.size()!=1||g.options.front().blank||g.name!=document.models.at(g.options.front().modelIndex).name)selection=true;
    }
    if(!document.bodyGroups.empty()&&referenced!=document.models.size())throw std::runtime_error("bodygroup geometry not fully referenced");
    if(selection){
        if(metadata.modelProfile!=MdlModelProfile::Legacy148)throw std::runtime_error("bodygroup selection requires Legacy148 model profile");
        // hdr2 must remain the terminal generated block after repackaging.
        std::vector<std::uint8_t> hdr2;
        if(const auto offset=read_u32(result.mdl,400)){
            hdr2.assign(result.mdl.begin()+offset,result.mdl.end());result.mdl.resize(offset);patch(400,0);
        }
        arrange_body_groups(result,document.bodyGroups);
        if(!hdr2.empty()){
            const auto offset=result.mdl.size();result.mdl.insert(result.mdl.end(),hdr2.begin(),hdr2.end());patch(400,offset);patch(76,result.mdl.size());
        }
        if(checked_add(checked_add(result.mdl.size(),result.vvd.size()),result.vtx.size())>budget)throw std::runtime_error("bodygroup output budget exceeded");
    }
    return result;
}
}
