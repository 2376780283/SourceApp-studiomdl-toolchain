#pragma once
#include "model_toolchain/vtx_group.h"
namespace model_toolchain {
// Complete single-LOD v7 container using v49 group/strip layouts. One model per
// body; no material replacements/Flex/topology. Caller supplies matching MDL/VVD
// checksum, not calculated here. Experimental structural output, not engine acceptance.
std::vector<std::uint8_t> write_vtx7(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& palettes,std::size_t boneCount,
    std::size_t paletteLimit,std::uint32_t checksum,
    std::size_t byteBudget=64*1024*1024);
}
