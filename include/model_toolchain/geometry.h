#pragma once
#include "model_toolchain/document.h"
#include <cstdint>

namespace model_toolchain {
// Source-space geometry only: no Source coordinate/UV transforms or binary output yet.
struct PreparedMesh {
    std::string material;
    std::vector<SmdDocument::Vertex> vertices;
    std::vector<std::uint16_t> indices;
};
struct PreparedModel { std::string name; std::vector<PreparedMesh> meshes; };
struct GeometryResult {
    std::vector<PreparedModel> models;
    std::vector<Diagnostic> diagnostics;
    bool ok() const { return diagnostics.empty(); }
};
// Limits can be lowered in tests; each chunk has at most 65536 addressable vertices.
GeometryResult prepare_geometry(const ModelDocument& document, std::size_t maxVerticesPerMesh = 65536);
}
