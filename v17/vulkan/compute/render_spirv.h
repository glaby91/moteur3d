#pragma once
#include "m3d_engine.h"
namespace m3d::vkcompute {
// Offscreen GPU backend. Caller serializes scene mutation as for D3D11.
// Never falls back to raster or CPU; reports errors explicitly.
bool renderSpirv(const Scene&, const Camera&, int width, int height,
                 std::vector<uint32_t>&, Stats&, std::wstring&,
                 const std::filesystem::path& shaderDirectory,
                 unsigned bounces, unsigned samples);
void releaseSpirv() noexcept;
}
