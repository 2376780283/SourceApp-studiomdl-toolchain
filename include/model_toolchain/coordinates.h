#pragma once
#include "model_toolchain/document.h"
namespace model_toolchain {
// Explicit Source-style +90deg Z change of model basis. Root transforms are
// premultiplied; child-local transforms are unchanged. UVs are unchanged.
// Does not implement QC $origin/$scale/$upaxis/$staticprop semantics.
// Returns a validated copy; source is unchanged on failure.
ModelDocument rotate_document_z90(const ModelDocument& source);
// Inverse of the above model/root transformation; UV unchanged.
ModelDocument unrotate_document_z90(const ModelDocument& source);
}
