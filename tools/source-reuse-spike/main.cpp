// Source mathlib reuse spike. The implementation is compiled from the checkout,
// not copied into model-toolchain. See docs/model-toolchain/... for scope.
#include "mathlib/mathlib.h"

#include <cmath>
#include <cstdio>

int main() {
    // Source mathlib routines assert that MathLib_Init() has run. The complete
    // initializer selects platform code and has a much larger dependency set;
    // this tiny spike only enables the checked CPU math routines under test.
    s_bMathlibInitialized = true;

    Quaternion q;
    AngleQuaternion(QAngle(0.0f, 90.0f, 0.0f), q);
    matrix3x4_t matrix;
    QuaternionMatrix(q, Vector(3.0f, -2.0f, 5.0f), matrix);

    const Vector input(1.0f, 0.0f, 0.0f);
    Vector output;
    VectorTransform(input, matrix, output);
    const float expected[3] = {3.0f, -1.0f, 5.0f};
    const float actual[3] = {output.x, output.y, output.z};
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(actual[i]) || std::fabs(actual[i] - expected[i]) > 1e-4f) {
            std::fprintf(stderr, "Source mathlib smoke mismatch at %d: %.9g != %.9g\n",
                         i, actual[i], expected[i]);
            return 1;
        }
    }
    std::puts("Source mathlib QuaternionMatrix/VectorTransform smoke passed");
    return 0;
}
