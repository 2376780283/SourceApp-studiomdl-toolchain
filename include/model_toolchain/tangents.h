#pragma once
#include "model_toolchain/vvd.h"
#include <array>

namespace model_toolchain {
// Input positions/normals/UV must already be in final space. Existing tangent fields ignored.
// Keeps vertex/index order. Degenerate UV contributes zero; vertices without valid
// contributions receive a deterministic orthogonal unit tangent (experimental,
// unlike Source's possible zero tangent). Rejects degenerate geometry, unused vertices and mixed
// mirrored handedness at a shared vertex (caller must split that seam first).
// Source-inspired normalized triangle derivative accumulation, not bit-identical parity.
struct TangentMesh {
    std::vector<VvdVertex> vertices;
    std::vector<std::array<std::uint32_t,3>> triangles;
    // New vertex -> original vertex, for later metadata/mesh remapping.
    std::vector<std::uint32_t> sourceVertices;
};
// Run on a complete final-space material mesh BEFORE uint16 chunking.
// Keeps original vertices in place, appends opposite-handed copies in encounter order.
// Preserves triangle order/winding; rejects unused inputs and expansion beyond maxVertices.
TangentMesh generate_tangent_mesh(const std::vector<VvdVertex>& vertices,
                                 const std::vector<std::array<std::uint32_t,3>>& triangles,
                                 std::size_t maxVertices = 1000000);
struct TangentChunk {
    std::vector<VvdVertex> vertices;
    std::vector<std::uint16_t> indices;
    // Local vertex -> input vertex, and local vertex -> complete tangent mesh vertex.
    std::vector<std::uint32_t> sourceVertices, tangentVertices;
};
// Rounds position/normal/UV to their serialized binary32 values before topology math.
// Rejects non-finite/overflow; ignores existing tangents and preserves weights/indices.
// No normalization, coordinate transform, UV flip, deduplication or weight conversion.
std::vector<VvdVertex> quantize_tangent_inputs(const std::vector<VvdVertex>& vertices);
// Complete final-space material mesh -> binary32 inputs -> seam split/tangents -> whole-triangle chunks.
// No per-chunk tangent recomputation. Total retained vertex copies are bounded separately.
std::vector<TangentChunk> prepare_tangent_chunks(
    const std::vector<VvdVertex>& vertices,
    const std::vector<std::array<std::uint32_t,3>>& triangles,
    std::size_t maxVerticesPerChunk = 65536,
    std::size_t maxRetainedVertices = 1000000);
std::vector<VvdVertex> generate_tangents(const std::vector<VvdVertex>& vertices,
                                       const std::vector<std::array<std::uint32_t,3>>& triangles);
}
