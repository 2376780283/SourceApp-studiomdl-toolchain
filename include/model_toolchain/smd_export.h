#pragma once
#include "model_toolchain/frontend.h"
namespace model_toolchain {
// Canonical dense parent-first SMD v1, explicit weights, no coordinate/UV
// changes. Rejects unrepresentable names and invalid data; bounded UTF-8 bytes.
enum class SmdMaterialSyntax { QuotedInternal, PcRawLine };
// PcRawLine matches reference Grab_Triangles' whole-line material reader;
// currently restricted to names also representable by our token frontend.
std::string write_smd(const SmdDocument& source,std::size_t byteBudget=8*1024*1024,
    SmdMaterialSyntax syntax=SmdMaterialSyntax::QuotedInternal);
}
