#pragma once
#include "model_toolchain/project_export.h"
namespace model_toolchain {
// Explicit PC MDL48/model148 VTX25/27, or opt-in CSGO MDL49
// model148/mesh116 VTX33/35 without layout flag; VVD4 single LOD/no fixups.
// Geometry and local raw pose samples; omissions are published in the report.
std::vector<ProjectTextFile>
export_pc_geometry_project(const ExperimentalBindGroup &group, bool csgo49 = false);
} // namespace model_toolchain
