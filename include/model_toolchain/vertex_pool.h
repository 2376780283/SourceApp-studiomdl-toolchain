#pragma once
#include "model_toolchain/material_mesh.h"

namespace model_toolchain {
struct VertexPoolBlock {
    std::string material;
    // Vertex elements, NOT byte offsets. Indices are local to this block.
    std::uint32_t firstVertex, vertexCount;
    std::vector<std::uint16_t> indices;
    std::vector<std::uint32_t> sourceVertices, tangentVertices;
};
struct VertexPool {
    std::vector<VvdVertex> vertices;
    std::vector<VertexPoolBlock> blocks;
};
// Single body, block/material order preserved, no cross-block deduplication.
// Tangent IDs remain scoped to each input material. No hardware/VTX layout implied.
// Validates index/mapping shape and verifies the entire VVD serialization contract.
VertexPool assemble_vertex_pool(const std::vector<PreparedMaterial>& materials,
                               std::size_t boneCount,
                               std::size_t maxVertices = 1000000);
}
