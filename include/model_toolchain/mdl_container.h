#pragma once
#include "model_toolchain/mdl_bone.h"
#include "model_toolchain/mdl_layout.h"
namespace model_toolchain {
struct BindContainerMetadata {
    std::string name, surfaceProperty;
    std::vector<std::string> directories;
    std::uint32_t checksum;
    MdlModelProfile modelProfile=MdlModelProfile::Local156;
};
// Experimental local-branch IDST49: header408, model156, mesh116, bone216.
// Assembles all bind blocks with one identity skin and explicit checksum.
// One synthetic __bind animdesc/local empty chain and sequence (1x1 blend,
// all bone weights=1); source animations are not compiled.
// Zero sequence bounds/hull/view/eye/illumination, no hdr2.
// NOT an engine-loadable compiler output; no coordinate conversion or checksum
// snapshot/finalization. Bounds remain zero rather than inventing hull semantics.
// Budget covers returned bytes, not simultaneous intermediate allocations.
std::vector<std::uint8_t> write_mdl49_bind_container(const SmdDocument& source,
    const PreparedBindModel& prepared,const std::vector<BindBoneProperties>& properties,
    const BindContainerMetadata& metadata,std::size_t byteBudget=64*1024*1024);
}
