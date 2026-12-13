#pragma once
#include "model_toolchain/pc_animation.h"
namespace model_toolchain {
PcAnimationSamples export_pc_ani_samples(const std::vector<std::uint8_t> &mdl,
                                         const std::vector<std::uint8_t> &ani);
}
