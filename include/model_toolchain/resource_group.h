#pragma once
#include <filesystem>
#include <string>
namespace model_toolchain {
// Bounded structural inventory, never a promise of rendering/physics support.
// Explicit same-stem siblings only; no automatic VTX selection or publication.
std::string inspect_resource_group(const std::filesystem::path &mdl);
// Strict existing MDL48/49 + PHY ragdoll linkage audit. No engine qualification.
std::string check_ragdoll_resources(const std::filesystem::path &mdl,
                                    const std::filesystem::path &phy);
// Validates the complete PHY first. OBJ groups retain solid/hull identity;
// coordinates are raw physics-local units, not render/model-space geometry.
std::string export_phy_local_obj(const std::filesystem::path &mdl,
                                 const std::filesystem::path &phy);
} // namespace model_toolchain
