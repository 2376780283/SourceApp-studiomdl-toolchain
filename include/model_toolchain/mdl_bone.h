#pragma once
#include "model_toolchain/bind_pose.h"
#include "model_toolchain/model_stream.h"
#include <cstdint>
namespace model_toolchain {
struct BindBoneProperties {
    std::uint32_t flags, contents;
    std::string surfaceProperty;
};
// Local 216-byte records plus owner-relative strings. Explicit input space.
// Bind-only: zero compression scales, identity alignment, controllers/physics=-1,
// no procedural rules. Not sufficient for animated or complete MDL output.
std::vector<std::uint8_t> write_mdl49_bind_bones(const SmdDocument& source,
    const std::vector<BindBoneProperties>& properties,
    std::size_t byteBudget=64*1024*1024);
// Validated stream bone IDs must refer to this exact canonical skeleton.
// Returns only BONE_USED_BY_VERTEX_LOD0 (0x400), propagated to ancestors.
// No attachment/hitbox/animation flags, bone collapse or skeleton remapping.
std::vector<std::uint32_t> derive_lod0_bone_usage(const SmdDocument& source,
    const ModelVertexStream& stream);
struct PreparedBindModel {
    ModelVertexStream stream;
    std::vector<std::uint32_t> lod0Usage;
    std::vector<std::uint8_t> boneBytes, boneNameTable;
};
// Constructs stream and bones from the same document. Requires properties flags=0;
// usage is derived, not caller-supplied. contents/surface remain explicit.
// byteBudget covers boneBytes + boneNameTable only, not aggregate peak memory.
// Returned data is mutable and must be revalidated after caller changes.
PreparedBindModel prepare_bind_model(const ModelDocument& document,SmdUvPolicy policy,
    const std::vector<BindBoneProperties>& properties,
    std::size_t maxVerticesPerChunk=65536,std::size_t maxVertices=1000000,
    std::size_t byteBudget=64*1024*1024);
// Validates current stream plus exact deterministic bone bytes/name table and
// derived usage against explicit source/properties (properties flags must be 0).
// Does not authenticate stream geometry/provenance against the source document.
void validate_prepared_bind_model(const SmdDocument& source,
    const PreparedBindModel& prepared,const std::vector<BindBoneProperties>& properties,
    std::size_t byteBudget=64*1024*1024);
// Case-insensitive ASCII ordering, byte bone IDs, tail padded to 4 bytes.
// Rejects non-ASCII and case-fold collisions; preserves original skeleton order.
std::vector<std::uint8_t> write_mdl49_bone_name_table(const SmdDocument& source,
    std::size_t byteBudget=64*1024*1024);
}
