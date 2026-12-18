#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include <string>
#include "model_toolchain/bind_group.h"
namespace model_toolchain {
struct PhysicsAxisLimit { double minimum, maximum, friction; };
struct PhysicsSolid {
 unsigned index;
 std::string boneName;
 double mass, damping, rotationalDamping;
 // Validated serialized IVP local-space collision object, not a convex generator.
 std::vector<std::uint8_t> collisionPayload;
};
struct PhysicsJoint { unsigned parent, child; std::array<PhysicsAxisLimit,3> axes; };
struct PhysicsPropertyBlock { std::string kind; std::vector<std::pair<std::string,std::string>> fields; };
struct PhysicsDocument {
 std::vector<PhysicsSolid> solids;
 std::vector<PhysicsJoint> joints;
 // Preserve auxiliary collision rules/friction and unknown fields losslessly.
 std::vector<PhysicsPropertyBlock> blocks;
};
struct PhysicsRebuild {
 ExperimentalBindGroup group;
 std::vector<std::uint8_t> phy;
 std::string report;
 // Structural linkage audit embedded in report; compare after format conversion.
 std::string audit;
};
// Existing validated IVP payload reuse only: unchanged named bind spaces required.
PhysicsRebuild rebuild_preserved_physics(const std::vector<std::uint8_t>& originalMdl,
 const std::vector<std::uint8_t>& originalPhy, ExperimentalBindGroup rebuilt);
}
