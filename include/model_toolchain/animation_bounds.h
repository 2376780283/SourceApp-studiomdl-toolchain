#pragma once
#include "model_toolchain/model_stream.h"
namespace model_toolchain {
// Sampled source-frame linear-blend skin AABB, not an interpolation envelope,
// collision hull, or binary32-engine equivalence. Explicit work ceiling.
BindVertexBounds sampled_animation_bounds(const SmdDocument& bind,
    const ModelDocument::Sequence& clip,const ModelVertexStream& stream,
    std::size_t maxVertexFrames=10000000,
    const std::vector<HitboxSet>& hitboxSets={});
}
