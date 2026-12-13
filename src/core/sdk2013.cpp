#include "model_toolchain/sdk2013.h"
#include "model_toolchain/group_read.h"
#include "model_toolchain/binary.h"
#include "model_toolchain/animated_group.h"
#include "model_toolchain/pc_project.h"
#include <stdexcept>
namespace model_toolchain {
void convert_generated_sdk2013(ExperimentalBindGroup& group, bool auditedPhysics) {
  if(checked_add(checked_add(group.mdl.size(),group.vvd.size()),group.vtx.size())>64*1024*1024)
    throw std::runtime_error("SDK2013 group input budget exceeded");
  // Physics-preserved groups have audited physicsbone links. Geometry reader
  // requires -1 links; validate a copy without altering the emitted mapping.
  if(!auditedPhysics)read_experimental_group_animations(group);
  auto geometry=group;
  const auto boneCount=read_u32(geometry.mdl,156),boneTable=read_u32(geometry.mdl,160);
  if(boneCount>128)throw std::runtime_error("SDK2013 bone count outside profile");
  for(std::size_t b=0;b<boneCount;++b)for(unsigned k=0;k<4;++k)
    geometry.mdl.at(checked_add(boneTable,checked_add(b*216,172+k)))=255;
  if(auditedPhysics)read_experimental_group_animations(geometry);
  const auto& input=group.vtx;
  auto u=[&](std::size_t at){return read_u32(input,at);};
  auto rel=[&](std::size_t owner,std::size_t field){const auto raw=u(owner+field);const auto target=std::int64_t(owner)+(raw>=0x80000000u?std::int64_t(raw)-0x100000000ll:raw);if(target<0||std::uint64_t(target)>input.size())throw std::runtime_error("SDK2013 relative offset outside input");return std::size_t(target);};
  // Generated profile has exactly one empty material replacement list.
  // Validate both fields before replacing the container: never discard data.
  const auto replacementTable=u(24);
  if(u(replacementTable)!=0 || u(checked_add(replacementTable,4))!=0)
    throw std::runtime_error("SDK2013 nonempty material replacement table unsupported");
  BinaryWriter out(64*1024*1024);
  for(std::size_t i=0;i<36;++i)out.u8(input.at(i));
  const auto replacements=out.reserve(8);out.patch_u32(24,replacements);
  const auto bodyCount=u(28),bodyBase=u(32);const auto bodies=out.reserve(bodyCount*8);out.patch_u32(32,bodies);
  for(std::size_t b=0;b<bodyCount;++b){
    auto ib=bodyBase+b*8,ob=bodies+b*8;const auto modelCount=u(ib);auto models=out.reserve(modelCount*8);out.patch_u32(ob,modelCount);out.patch_relative(ob+4,ob,models);
    for(std::size_t i=0;i<modelCount;++i){
    auto model=models+i*8,im=rel(ib,4)+i*8,il=rel(im,4);auto lod=out.reserve(12);out.patch_u32(model,1);out.patch_relative(model+4,model,lod);
    auto count=u(il);auto meshes=out.reserve(count*9);out.patch_u32(lod,count);out.patch_u32(lod+4,static_cast<std::uint32_t>(meshes-lod));
    for(std::size_t m=0;m<count;++m){
      auto mesh=rel(il,4)+m*9,om=meshes+m*9;auto ng=u(mesh);auto groups=out.reserve(ng*25);out.patch_u32(om,ng);out.patch_relative(om+4,om,groups);
      for(std::size_t g=0;g<ng;++g){
        auto ig=rel(mesh,4)+g*33,og=groups+g*25;auto nv=u(ig),ni=u(ig+8),ns=u(ig+16);
        auto copy=[&](std::size_t field,std::size_t bytes){auto at=out.bytes().size();auto from=rel(ig,field);for(std::size_t k=0;k<bytes;++k)out.u8(input.at(from+k));out.patch_u32(og+field,at-og);};
        out.patch_u32(og,nv);out.patch_u32(og+8,ni);out.patch_u32(og+16,ns);out.patch_u8(og+24,2);
        copy(4,nv*9);copy(12,ni*2);
        auto strips=out.reserve(ns*27);out.patch_relative(og+20,og,strips);
        for(std::size_t s=0;s<ns;++s){
          auto is=rel(ig,20)+s*35,os=strips+s*27;
          for(std::size_t k=0;k<23;++k)out.patch_u8(os+k,input.at(is+k));
          auto changes=u(is+19);auto at=out.bytes().size();out.patch_u32(os+23,at-os);
          auto from=rel(is,23);for(std::size_t k=0;k<changes*8;++k)out.u8(input.at(from+k));
        }
      }
    }
  }
  }
  group.vtx=out.bytes();
  // The generated header contains no v49-only populated fields. Keep offsets
  // and shared model148/mesh116 records; checksum includes final version48.
  group.mdl.at(4)=48;
  auto snapshot=group.mdl;
  auto patch=[](auto& bytes,std::size_t at,std::uint32_t value){for(unsigned i=0;i<4;++i)bytes.at(at+i)=std::uint8_t(value>>(8*i));};
  patch(snapshot,8,0);patch(snapshot,76,0);
  const auto table=read_u32(snapshot,236);
  for(std::size_t b=0;b<bodyCount;++b){auto body=table+b*16;for(std::size_t i=0;i<read_u32(snapshot,body+4);++i){auto model=body+read_u32(snapshot,body+12)+i*148,mesh=model+read_u32(snapshot,model+76);for(std::size_t m=0;m<read_u32(snapshot,model+72);++m)patch(snapshot,mesh+m*116+32,0);}}
  auto checksum=source_checksum_snapshot(snapshot);patch(group.mdl,8,checksum);patch(group.vvd,8,checksum);patch(group.vtx,16,checksum);
  // Validate final legacy offsets/strides and palettes with the independent
  // PC48 recovery path before allowing the CLI to publish any files.
  export_pc_geometry_project(group);
}
}
