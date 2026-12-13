#pragma once
#include "model_toolchain/bind_group.h"
namespace model_toolchain {
// Experimental local model156, source sequences compiled as dense RLE clips.
// Explicit checksum; no Source finalization or engine acceptance. Optional +Z90
// is coordinated across geometry, bind and clips. FlipV is applied once.
// Total returned output bytes bounded; intermediates not covered by budget.
// Reproducible LOCAL checksum finalizer: snapshots this generated MDL with
// checksum/length/mesh IDs zeroed, then assigns shared checksum to all files.
// Does not claim Source byte parity: optimizer/string ordering differs.
void finalize_experimental_group_checksum(ExperimentalBindGroup& group);
ExperimentalBindGroup write_experimental_animated_group(const ModelDocument& source,
    const std::vector<BindBoneProperties>& properties,const BindContainerMetadata& metadata,
    bool rotateZ90,std::size_t paletteLimit=128,std::size_t byteBudget=64*1024*1024);
}
