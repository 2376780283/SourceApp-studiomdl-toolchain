#pragma once
#include "model_toolchain/palette_plan.h"

namespace model_toolchain {
struct BoneSlotAssignment {
    std::uint8_t hardwareSlot, globalBone;
};
struct PlannedStrip {
    // Element offsets into owning stripgroup arrays, NOT byte offsets.
    std::size_t firstIndex, indexCount, firstVertex, vertexCount;
    // DX90 shader path: maximum weights on any vertex, NOT palette size.
    std::uint8_t maxVertexBones;
    std::vector<BoneSlotAssignment> boneAssignments;
};
struct PlannedStripGroup {
    std::vector<PaletteVertex> vertices;
    // Group-relative indices, even when the strip begins at nonzero firstVertex.
    std::vector<std::uint16_t> indices;
    std::vector<PlannedStrip> strips;
};
struct MeshStripPlan { std::vector<PlannedStripGroup> groups; };
struct BodyStripPlan { std::vector<MeshStripPlan> meshes; };
// Non-flexed DX90 triangle lists. Emits changed palette slots only within
// each group, reusing resident bones independent of input palette order and
// remapping vertex palette slots. First strip initializes used slots. State resets between
// groups. Splits groups before exceeding 65536 vertices.
// Validates source palette first; does not emit VTX bytes/flags/topology tables
// and does not establish target hardware or Source optimization equivalence.
std::vector<BodyStripPlan> plan_strips(const ModelVertexStream& stream,
    const std::vector<BodyPalettePlan>& palettes,std::size_t boneCount,
    std::size_t paletteLimit,std::size_t maxRetainedVertices=1000000);
}
