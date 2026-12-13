#pragma once
#include "model_toolchain/mdl_container.h"
namespace model_toolchain {
struct ExperimentalBindGroup {
    std::vector<std::uint8_t> mdl, vvd, vtx;
};
// Revalidated bind data, single-LOD local model156 profile, synthetic bind
// animation/sequence only; no source animation compilation/conversion.
// Source bone-ID association is a caller precondition, as with PreparedBindModel;
// revalidation does not authenticate stream geometry against source vertices.
// Explicit checksum shared across files, not Source snapshot finalization.
// Budget covers SUM of returned bytes, not peak intermediate allocations.
// Throws without publishing any file. Not an engine-qualified compile API.
ExperimentalBindGroup write_experimental_bind_group(const SmdDocument& source,
    const PreparedBindModel& prepared,const std::vector<BindBoneProperties>& properties,
    const BindContainerMetadata& metadata,std::size_t paletteLimit,
    std::size_t byteBudget=64*1024*1024);
}
