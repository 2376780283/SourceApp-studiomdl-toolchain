#pragma once
#include "model_toolchain/document.h"
#include <array>
#include <cstdint>
namespace model_toolchain {
struct EncodedAnimation {
    // Per-bone XYZ position / XYZ Euler delta scales; serialize into MDL bone.
    std::vector<std::array<double,6>> scales;
    std::vector<std::uint8_t> chain;
    std::size_t frameCount=0;
    bool delta=false;
};
// Bounded dense non-delta, non-sectioned Euler animation. Six ANIMPOS/ANIMROT
// channels per bone; base pose from bind. No IK/movement/compression parity.
// Frames must be contiguous from zero and canonical. Quantization uses rounded
// int16 samples and finite binary32 scales. Shared scales across clips are NOT
// selected here; callers must not mix clips with different bone scales.
// Optional shared scales must be finite positive binary32 and large enough for
// every sample. Out-of-range samples reject instead of silently clipping.
EncodedAnimation encode_animation_with_scales(const SmdDocument& bind,
    const ModelDocument::Sequence& sequence,const std::vector<std::array<double,6>>& scales,
    std::size_t byteBudget=64*1024*1024);
EncodedAnimation encode_animation(const SmdDocument& bind,
    const ModelDocument::Sequence& sequence,std::size_t byteBudget=64*1024*1024);
}
