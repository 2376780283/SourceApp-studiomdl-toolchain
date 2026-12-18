#pragma once
#include <array>
#include <cstdint>
#include <optional>
namespace model_toolchain {
// Header-space values: eye/illum have already undergone the Source (-y,x,z) mapping.
struct QcHeaderMetadata {
    std::optional<std::array<double,3>> eye, illumination;
    std::optional<std::array<double,6>> hull, view;
    std::optional<std::uint8_t> allowedRootLods; // studiohdr_t +378; zero means unrestricted
    std::optional<std::uint8_t> constantDirectionalLight; // studiohdr_t +376, Source float32 truncation
    std::optional<double> maxEyeDeflectionCosine; // hdr2 +12; zero retains engine fallback
};
}
