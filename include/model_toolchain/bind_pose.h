#pragma once
#include "model_toolchain/frontend.h"
#include <array>
namespace model_toolchain {
using BindMatrix = std::array<double,12>; // row-major affine 3x4, column vectors
struct PreparedBindBone {
    int parent;
    std::array<double,4> quaternion; // local x/y/z/w, Rz*Ry*Rx radians
    BindMatrix boneToPose, poseToBone;
};
// Explicit input-space math only; no Source default rotation, bone collapse,
// realignment, scaling, animation conversion or MDL serialization.
std::vector<PreparedBindBone> prepare_bind_pose(const SmdDocument& source);
}
