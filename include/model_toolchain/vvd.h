#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include <cstddef>

namespace model_toolchain {
// Explicit final-space input. This API neither transforms QC/SMD coordinates nor generates tangents.
struct VvdVertex {
    std::array<double,3> position, normal;
    std::array<double,2> uv;
    struct Weight { int bone; double value; };
    std::vector<Weight> weights;
    std::array<double,4> tangent;
};
struct VvdLayout {
    // Byte offsets from file start, and total serialized byte count.
    std::uint32_t vertexDataStart, tangentDataStart, byteLength;
};
// No output allocation on success. Checks the exact writer contract, including budget
// and actual binary32 values. Does not modify vertices or independently validate file bytes.
VvdLayout validate_vvd4(const std::vector<VvdVertex>& vertices, std::size_t boneCount,
                       std::size_t byteBudget = 64*1024*1024);
// Single LOD, no fixups, bounded to the initial <=128 bone profile.
// Throws on invalid input; no files are written and no partial bytes are returned.
std::vector<std::uint8_t> write_vvd4(const std::vector<VvdVertex>& vertices,
                                  std::uint32_t checksum, std::size_t boneCount,
                                  std::size_t byteBudget = 64*1024*1024);
}
