#pragma once
#include "model_toolchain/bind_group.h"
namespace model_toolchain {
// Experimental generated-profile reader: MDL49/Legacy148/bone216,
// VVD4 one LOD/no fixups, VTX7 group33/strip35 trilists/no Flex.
// Per geometry read: <=1M cumulative mesh/group/strip/state rows,
// <=1M expanded corners across all bodies (including repeated indices),
// <=8MiB scanned string bytes and <=32MiB expanded triangle material bytes.
// These are work/retained-text bounds, not a total peak-memory guarantee.
// Returns final-space geometry/bind only. Rejects unsupported features, never
// infers a profile from version or silently drops animation/other metadata.
std::vector<ModelDocument::SourceModel> read_experimental_group_geometry(
    const ExperimentalBindGroup& group);
// Generated-profile animation recovery, final-space, no inverse rotation/UV.
// Validates geometry too; rejects non-dense/layered/blended/IK/external clips.
// Neither API reconstructs QC or preserves arbitrary model metadata.
std::vector<ModelDocument::Sequence> read_experimental_group_animations(
    const ExperimentalBindGroup& group);
}
