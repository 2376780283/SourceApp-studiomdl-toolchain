#pragma once
#include "model_toolchain/frontend.h"
#include "model_toolchain/project_export.h"
namespace model_toolchain {
struct PcAnimationSamples {
  std::vector<ProjectTextFile> files;
  std::string reportJson;
};
// Raw/RLE local integer-frame samples. Does not reconstruct sequence or IK.
PcAnimationSamples
recover_pc_raw_animations(const std::vector<std::uint8_t> &mdl,
                          const SmdDocument &engineBind,
                          const std::vector<std::uint8_t> *ani = nullptr);
} // namespace model_toolchain
