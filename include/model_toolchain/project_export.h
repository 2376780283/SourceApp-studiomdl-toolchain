#pragma once
#include "model_toolchain/bind_group.h"
#include <string>
#include <vector>
namespace model_toolchain {
struct ProjectTextFile { std::string name, text; };
// Only this tool's generated Legacy148 profile. Inverts +Z90 and FlipV once
// to produce PC-style QC/SMD source. No textures, PHY or advanced metadata.
// Fixed output basenames; no input strings are used as filesystem paths.
// Geometry SMD capped at 32 MiB (matching parser), within the total byteBudget.
std::vector<ProjectTextFile> export_experimental_project(
    const ExperimentalBindGroup& group,std::size_t byteBudget=32*1024*1024);
}
