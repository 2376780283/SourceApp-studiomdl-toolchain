#pragma once
#include "model_toolchain/frontend.h"
namespace model_toolchain {
// Same engine-local coordinate space; explicit base, no inferred sequence/IK.
// Full-weight only. Post: base * delta; pre: delta * base.
// Pose-only documents, identical dense skeletons, one explicit base frame.
// Returns all delta frames composed with that base, no QC sequence inference.
SmdDocument compose_delta_animation(const SmdDocument &base,
                                    const SmdDocument &delta, bool post);
SmdDocument::Pose compose_delta_pose(const SmdDocument::Pose &base,
                                     const SmdDocument::Pose &delta, bool post);
} // namespace model_toolchain
