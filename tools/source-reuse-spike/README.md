# Source reuse spike

Research-only CMake targets. Build with:

```sh
cmake -S model-toolchain/tools/source-reuse-spike -B /tmp/source-reuse
cmake --build /tmp/source-reuse
ctest --test-dir /tmp/source-reuse --output-on-failure
```

`source-mathlib-spike` compiles selected Source mathlib translation units and runs a small
math smoke. The optional `studiomdl-checkuv-spike` links the `checkuv.cpp` temporary compatibility
object with test-only shims and runs only inverse-winding checks. The temporary
`/data/data/com.termux/files/usr/tmp/` header copy applies dependent-base `this->`
qualification. Allocating normalized checks and real StudioMDL allocator/diagnostic
integration are intentionally not covered; this is not an unmodified Source build or a
production target.
