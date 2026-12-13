#pragma once
#include "model_toolchain/bind_group.h"
namespace model_toolchain {
// Only accepts this tool's validated generated profile. Rewrites VTX records,
// not a general version-patching converter. Physics checksum must follow MDL.
// auditedPhysics is reserved for rebuild_preserved_physics outputs; caller
// must re-audit final MDL/PHY together after synchronizing the PHY checksum.
void convert_generated_sdk2013(ExperimentalBindGroup& group, bool auditedPhysics = false);
}
