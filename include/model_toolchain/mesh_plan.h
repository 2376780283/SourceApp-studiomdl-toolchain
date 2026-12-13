#pragma once
#include "model_toolchain/model_stream.h"

namespace model_toolchain {
struct MeshBlockRange {
    std::uint32_t blockIndex;
    // Vertex offset relative to this mesh; local index + offset <=65535.
    std::uint32_t meshVertexOffset;
};
struct PlannedMesh {
    std::uint32_t materialId, firstVertex, vertexCount; // firstVertex is body-relative
    std::vector<MeshBlockRange> blocks;
};
struct BodyMeshPlan { std::vector<PlannedMesh> meshes; };
// Validates the stream first. Groups consecutive same-material complete blocks,
// splitting before 65536 vertices. No vertex/index copies, triangle reorder,
// hardware bone palette, stripgroup allocation or binary serialization.
std::vector<BodyMeshPlan> plan_meshes(const ModelVertexStream& stream,std::size_t boneCount);
}
