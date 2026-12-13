#pragma once
#include "model_toolchain/mesh_plan.h"

namespace model_toolchain {
struct PaletteVertex {
    std::uint16_t meshVertex;
    std::uint8_t numBones;
    std::array<std::uint8_t,3> weightIndices{}, paletteSlots{};
};
struct PaletteBatch {
    // slot -> global bone ID; all slots explicitly assigned for each batch.
    std::vector<std::uint8_t> bones;
    std::vector<PaletteVertex> vertices;
    std::vector<std::uint16_t> indices;
};
struct MeshPalettePlan { std::vector<PaletteBatch> batches; };
struct BodyPalettePlan { std::vector<MeshPalettePlan> meshes; };
// Checks mapping/coverage against validated source geometry, not greedy optimality
// or serialized VTX bytes. Unused slots must be zero, all vertices/bones referenced.
void validate_palette_plan(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& plan,std::size_t boneCount,
    std::size_t paletteLimit,std::size_t maxRetainedVertices=1000000);
// Greedy ordered triangle batches, explicit palette limit [1,128]. Rejects a
// triangle that alone exceeds the limit; never drops/reorders weights.
// One batch <=65536 unique mesh vertices. Retained copies across batches bounded.
// Not Source optimization parity or a VTX stripgroup/state-change serializer.
std::vector<BodyPalettePlan> plan_palettes(const ModelVertexStream& stream,
    std::size_t boneCount,std::size_t paletteLimit,std::size_t maxRetainedVertices=1000000);
}
