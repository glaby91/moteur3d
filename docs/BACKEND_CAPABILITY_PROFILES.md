# Backend capability profiles — first implementation slice

## Purpose

Keep one shared execution policy while allowing each backend and device to expose its actual limits and measured preferences. The profile separates:

- **Supported:** hard capabilities reported by the active device/backend. Unsupported work or formats must never be submitted.
- **Preferred:** a measured tuning hint, such as a texture format, shadow format, feature path, or compute workgroup size. A preference never overrides support.

The profile belongs to a backend family plus the active device/driver, not to an API name alone. Vulkan Raster and a future Vulkan ray-tracing path are separate execution modes; two Vulkan GPUs may also expose different formats or limits.

## Implemented in this branch

`v17/backends/backend_capabilities.h` provides a small, dependency-free capability profile and resolver. It chooses a plan before a renderer pass starts:

- refuses required ray tracing when it is unsupported and skips optional ray tracing with an explicit fallback flag;
- clamps output width and height independently to the profile's hard limits before allocating/rendering, preserving aspect ratio;
- chooses a supported shadow format that meets the requested minimum, or reports a precision fallback/failure;
- prefers compressed textures when one of the supported compressed formats is available, otherwise uses an accepted uncompressed format or reports that no usable format exists;
- clamps a measured compute workgroup preference to the device's maximum.

`backend_capabilities_test.cpp` exercises four **synthetic** profiles: a constrained 8-bit profile, a raster profile with a compressed texture option, a compute profile with ray tracing, and a CPU profile. The fixtures are policy examples, not claims about real DX11/Vulkan/LumaTrace hardware.

## Simulation and validation

The test replays 1,000 deterministic rounds across the four fixtures (4,000 simulated profile resolutions), checks that selected features/formats are supported, verifies limits and fallbacks, and repeats each request to check deterministic output. It does not measure FPS, image quality, driver behavior, or physical GPU utilization.

The isolated C++ test passed five consecutive runs with 27,561 assertions each. AddressSanitizer and UndefinedBehaviorSanitizer also passed with LeakSanitizer disabled because the runtime reports that leak detection cannot operate under its `ptrace` restriction.

Each run deterministically skipped 1,543 unsupported ray-tracing requests, reduced 3,618 extents to the synthetic device limits, selected a lower shadow precision in 530 requests, used an uncompressed fallback in 1,038 requests, clamped 1,000 workgroup hints, and selected zero unsupported formats. These are policy outcomes from the fixtures, not measured performance savings.

Run the isolated test directly with:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  v17/backends/backend_capabilities_test.cpp -o backend_capabilities_test
./backend_capabilities_test
```

Or build the repository's `v17_backend_capabilities_test` target and run `ctest -R '^v17_backend_capabilities$' --output-on-failure`.

## Integration boundary and audit findings

This branch adds the shared policy model and its regression simulation; it does **not** yet route production renderer or Z-Escargot work through the resolver. During the audit, Vulkan's renderer was found to query some format capabilities locally (including an RGBA32F GI image and an R16 shadow path). Those existing checks remain authoritative until each backend reports a complete runtime profile. Centralizing them safely requires wiring queries from each renderer/device initialization path and then making render, texture upload, shadow, and Escargot passes consume the resolved plan.

The next integration gate is to populate runtime support for Vulkan, DX11, LumaTrace and CPU, then add per-device performance preferences only from repeatable measurements. In particular, compressed formats, depth/shadow formats, compute sizes, ray-tracing support and output limits must be queried from the active device or proven in the specific backend. Do not copy the synthetic fixtures into production defaults and do not claim a GPU optimization until native tests and hardware benchmarks confirm it.
