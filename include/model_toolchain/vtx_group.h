#pragma once
#include "model_toolchain/strip_plan.h"

namespace model_toolchain {
struct VtxGroupBlock {
    std::size_t body,mesh,group;
    // Standalone relocatable block starting with 33-byte v49 group header.
    std::vector<std::uint8_t> bytes;
};
// Serializes validated palettes via plan_strips, not arbitrary strip structures.
// Non-flexed HW-skinned, v49 layout, trilists, empty topology tables.
// This is NOT a complete VTX file; no file header/checksum/LOD/material hierarchy.
std::vector<VtxGroupBlock> write_vtx49_groups(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& palettes,std::size_t boneCount,
    std::size_t paletteLimit,std::size_t byteBudget=64*1024*1024);
}
