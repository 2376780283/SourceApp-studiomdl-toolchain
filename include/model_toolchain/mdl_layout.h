#pragma once
#include "model_toolchain/mesh_plan.h"
namespace model_toolchain {
enum class MdlModelProfile { Local156, Legacy148 };
// Local reference branch uses 8-byte serialized pointer slots: model stride 156
// (not legacy 148). Mesh stride 116. Runtime pointer slots remain zero.
// Local relocatable bodypart table at offset 0, one model per body.
// Bind geometry only; no header/bones/material table/sequence or complete MDL.
std::vector<std::uint8_t> write_mdl49_body_block(const ModelVertexStream& stream,
    std::size_t boneCount,std::size_t byteBudget=64*1024*1024,
    MdlModelProfile profile=MdlModelProfile::Local156);
}
