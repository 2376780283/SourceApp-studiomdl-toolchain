#pragma once
#include "model_toolchain/model_stream.h"
namespace model_toolchain {
struct MdlMaterialBlock {
    std::vector<std::uint8_t> bytes;
    // Local block offsets; full MDL header must relocate these to file offsets.
    std::uint32_t textureOffset, textureCount, skinOffset, skinReferenceCount;
};
// 64-byte texture records, owner-relative names and one identity int16 skin.
// No cdtexture directory table, texture groups or full MDL header.
MdlMaterialBlock write_mdl49_material_block(const ModelVertexStream& stream,
    std::size_t boneCount,std::size_t byteBudget=64*1024*1024);
struct MdlDirectoryBlock {
    std::vector<std::uint8_t> bytes;
    std::uint32_t tableFileOffset, directoryCount;
};
// Entries are offsets from full MDL byte zero, NOT entry/block-relative.
// blockFileOffset must be 4-aligned; moving the block requires rebuilding it.
// Exact input order/bytes, including empty directories; no path normalization.
MdlDirectoryBlock write_mdl49_directory_block(const std::vector<std::string>& directories,
    std::size_t blockFileOffset,std::size_t byteBudget=64*1024*1024);
}
