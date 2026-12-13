#pragma once
#include "model_toolchain/animation.h"
namespace model_toolchain {
// Strict decoder for this tool's dense six-channel chain, not a general MDL/ANI
// reader. Rejects noncanonical layout, overlap, trailing bytes and malformed RLE.
ModelDocument::Sequence decode_animation(const SmdDocument& bind,
    const EncodedAnimation& encoded, const std::string& name, double fps, bool loop);
}
