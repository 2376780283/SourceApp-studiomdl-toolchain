#pragma once
#include "model_toolchain/bind_group.h"
#include "model_toolchain/binary.h"
#include <limits>
#include <stdexcept>
namespace model_toolchain {
// Repackage canonical generated models without touching vertex/animation payloads.
inline void arrange_body_groups(ExperimentalBindGroup& group,const std::vector<ModelDocument::BodyGroup>& groups) {
    if(groups.empty())return;
    const auto originalMdl=group.mdl,originalVtx=group.vtx;
    const auto count=read_u32(originalMdl,232),table=read_u32(originalMdl,236),opt=read_u32(originalVtx,32);
    if(groups.size()>128)throw std::runtime_error("bodygroup count budget exceeded");
    BinaryWriter md(64*1024*1024),tx(64*1024*1024);
    for(auto c:originalMdl)md.u8(c);
    for(auto c:originalVtx)tx.u8(c);
    md.align(4);const auto bodies=md.reserve(groups.size()*16),optimized=tx.reserve(groups.size()*8);
    md.patch_u32(232,groups.size());md.patch_u32(236,bodies);tx.patch_u32(28,groups.size());tx.patch_u32(32,optimized);
    std::uint32_t base=1;std::size_t next=0;
    for(std::size_t b=0;b<groups.size();++b){
        const auto& g=groups[b];
        if(g.name.empty()||g.name.size()>63||g.name.find('\0')!=std::string::npos||g.options.empty()||g.options.size()>32)
            throw std::runtime_error("bodygroup name/options outside profile");
        if(base>std::uint32_t(std::numeric_limits<int>::max())/g.options.size())throw std::runtime_error("bodygroup base overflow");
        const auto owner=bodies+b*16,ob=optimized+b*8,models=md.reserve(g.options.size()*148),oms=tx.reserve(g.options.size()*8);
        md.patch_u32(owner+4,g.options.size());md.patch_u32(owner+8,base);md.patch_relative(owner+12,owner,models);
        tx.patch_u32(ob,g.options.size());tx.patch_relative(ob+4,ob,oms);
        base*=g.options.size();
        for(std::size_t i=0;i<g.options.size();++i){
            const auto& option=g.options[i];const auto model=models+i*148,om=oms+i*8;
            if(option.blank){
                for(std::size_t k=0;k<5;++k)md.patch_u8(model+k,"blank"[k]);
                md.patch_u32(model+76,static_cast<std::uint32_t>(md.bytes().size()-model));
                const auto lod=tx.reserve(12);tx.patch_u32(om,1);tx.patch_relative(om+4,om,lod);tx.patch_u32(lod+4,static_cast<std::uint32_t>(tx.bytes().size()-lod));
                continue;
            }
            if(option.modelIndex!=next||next>=count)throw std::runtime_error("bodygroup models must cover geometry once in source order");
            const auto oldOwner=table+next*16;
            if(read_u32(originalMdl,oldOwner+4)!=1||read_u32(originalVtx,opt+next*8)!=1)throw std::runtime_error("bodygroup input must be flat");
            const auto old=oldOwner+read_u32(originalMdl,oldOwner+12);const auto meshes=read_u32(originalMdl,old+72);const auto mesh=old+read_u32(originalMdl,old+76);
            for(std::size_t k=0;k<148;++k)md.patch_u8(model+k,originalMdl.at(old+k));
            const auto dest=md.reserve(meshes*116);md.patch_relative(model+76,model,dest);
            for(std::size_t m=0;m<meshes;++m){
                for(std::size_t k=0;k<116;++k)md.patch_u8(dest+m*116+k,originalMdl.at(mesh+m*116+k));
                md.patch_u32(dest+m*116+4,static_cast<std::uint32_t>(model-(dest+m*116)));
            }
            const auto oldOb=opt+next*8,oldOm=oldOb+read_u32(originalVtx,oldOb+4),oldLod=oldOm+read_u32(originalVtx,oldOm+4);
            const auto lod=tx.reserve(12);tx.patch_u32(om,1);tx.patch_relative(om+4,om,lod);
            for(std::size_t k=0;k<12;++k)tx.patch_u8(lod+k,originalVtx.at(oldLod+k));
            tx.patch_u32(lod+4,static_cast<std::uint32_t>((oldLod+read_u32(originalVtx,oldLod+4))-lod));
            ++next;
        }
        const auto name=md.bytes().size();for(auto c:g.name)md.u8(c);md.u8(0);md.patch_relative(owner,owner,name);md.align(4);
    }
    if(next!=count)throw std::runtime_error("bodygroup geometry not fully referenced");
    md.patch_u32(76,md.bytes().size());group.mdl=md.bytes();group.vtx=tx.bytes();
}
}
