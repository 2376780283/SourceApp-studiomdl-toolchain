#pragma once
#include <array>
#include <optional>
namespace model_toolchain {
// Header-space values: eye/illum have already undergone the Source (-y,x,z) mapping.
struct QcHeaderMetadata {
    std::optional<std::array<double,3>> eye, illumination;
    std::optional<std::array<double,6>> hull, view;
    std::optional<double> maxEyeDeflectionCosine; // hdr2 +12; zero retains engine fallback
};
}
