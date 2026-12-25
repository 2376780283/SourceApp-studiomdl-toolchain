#include "tier0/platform.h"
#include "tier0/dbg.h"
#include "mathlib/mathlib.h"
#include <cmath>

bool HushAsserts() { return true; }

const CPUInformation* GetCPUInformation() {
    static CPUInformation info{};
    return &info;
}

// The spike intentionally disables Source's platform-specific SSE dispatch.
// These symbols satisfy the dispatch table while the smoke test uses generic
// routines; this is not an Android SIMD port.
void FASTCALL _SSE_VectorNormalizeFast(Vector& v) {
    const float scale = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    v.x *= scale; v.y *= scale; v.z *= scale;
}
float _SSE_InvRSquared(const float* v) {
    const float r2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    return r2 < 1.0f ? 1.0f : 1.0f / r2;
}
float _SSE_Sqrt(float v) { return std::sqrt(v); }
float _SSE_RSqrtAccurate(float v) { return 1.0f / std::sqrt(v); }
float _SSE_RSqrtFast(float v) { return 1.0f / std::sqrt(v); }
