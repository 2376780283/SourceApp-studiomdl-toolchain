#pragma once
#include "model_toolchain/frontend.h"
#include "model_toolchain/tangents.h"
#include <string>

namespace model_toolchain {
enum class SmdUvPolicy { Preserve, FlipV };
struct PreparedMaterial {
    std::string material;
    // sourceVertices maps local vertices to original SMD triangle-corner vertices.
    // tangentVertices identifies the complete deduplicated/split material pool.
    std::vector<TangentChunk> chunks;
};
// Explicit bind-space preparation, NOT a complete Source coordinate conversion.
// Positions, canonical bone IDs and weights are unchanged. Normalizes normals,
// applies the chosen UV policy once, quantizes, deduplicates each complete material,
// generates/splits tangents, then chunks. Does not mutate input or transform poses.
// Single body <=240000 corners; retained copies across materials <=maxRetainedVertices.
std::vector<PreparedMaterial> prepare_smd_materials(
    const SmdDocument& source, SmdUvPolicy uvPolicy,
    std::size_t maxVerticesPerChunk = 65536,
    std::size_t maxRetainedVertices = 1000000);
}
