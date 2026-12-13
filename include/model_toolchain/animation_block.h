#pragma once
#include "model_toolchain/animation.h"
namespace model_toolchain {
struct AnimationBlock {
    std::vector<std::uint8_t> bytes;
    std::vector<std::array<double,6>> scales;
    std::uint32_t count=0, animationOffset=0, sequenceOffset=0;
};
// Explicit aligned final file offset needed for anim/seq baseptr backreferences.
// Local100 animdesc/212 seqdesc, dense source clips, 1x1 blends, no events/IK.
// Sequence bounds remain zero pending animated-bounds evaluation.
AnimationBlock write_animation_block(const SmdDocument& bind,
    const std::vector<ModelDocument::Sequence>& clips,std::size_t fileOffset,
    std::size_t byteBudget=64*1024*1024);
}
