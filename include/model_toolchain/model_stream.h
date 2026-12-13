#pragma once
#include "model_toolchain/document.h"
#include "model_toolchain/vertex_pool.h"

namespace model_toolchain {
// Axis-aligned bounds of serialized bind-space positions only.
// Not animation, collision hull, hitbox or final MDL view bounds.
struct BindVertexBounds {
    std::array<double,3> minimum{}, maximum{};
};
struct BodyStreamLayout {
    std::string name;
    std::uint32_t firstVertex, vertexCount;
    // Relative to VVD vertex/tangent block bases, NOT file start.
    std::uint32_t vertexByteOffset, tangentByteOffset;
    // firstVertex within each block is body-relative.
    std::vector<VertexPoolBlock> blocks;
    // Parallel to blocks; indexes ModelVertexStream::materials (default skin slots).
    std::vector<std::uint32_t> materialIds;
    BindVertexBounds bindBounds;
};
struct ModelVertexStream {
    std::vector<VvdVertex> vertices;
    std::vector<BodyStreamLayout> bodies;
    // Exact names, first encounter across bodies/blocks; no case/path normalization.
    std::vector<std::string> materials;
    // One identity skin family only; texture groups/replacements remain unsupported.
    std::vector<std::uint16_t> defaultSkin;
    BindVertexBounds bindBounds;
};
// Validates numeric VVD input plus contiguous body/block coverage, offsets, local
// indices, mapping sizes, first-encounter materials, identity skin and exact bounds.
// Provenance values cannot be authenticated without the original source document.
// Does not validate skeleton/animation semantics or serialized MDL/VTX bytes.
VvdLayout validate_model_stream(const ModelVertexStream& stream, std::size_t boneCount);
// Bind-space only. Requires identical canonical skeleton and frame-0 bind pose.
// Does not convert animations, apply Source default rotation or write MDL/VTX.
ModelVertexStream prepare_model_stream(const ModelDocument& document,SmdUvPolicy uvPolicy,
                                      std::size_t maxVerticesPerChunk=65536,
                                      std::size_t maxVertices=1000000);
}
