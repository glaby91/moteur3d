#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace m3d::compute_pbr {

// D3D11 buffer sizes and element counts are 32-bit. Check before multiplying
// or narrowing so an oversized scene cannot produce a truncated GPU buffer.
inline constexpr bool fitsStructuredBuffer(std::size_t count,std::size_t stride) noexcept {
    return count!=0 && stride!=0 &&
        count<=std::numeric_limits<std::uint32_t>::max()/stride;
}

// The atlas is bounded independently of the size of the authored textures.
template<class Chain>
const typename Chain::value_type* selectMip(const Chain& chain, std::uint32_t size) {
    using Element = typename Chain::value_type;
    const Element* selected = nullptr;
    for (const auto& candidate : chain) {
        if (!candidate.size || candidate.p.size() != std::size_t(candidate.size) * candidate.size)
            continue;
        if (candidate.size == size) return &candidate;
        if (candidate.size > size) {
            if (!selected || selected->size < size || candidate.size < selected->size)
                selected = &candidate;
        } else if (!selected || (selected->size < size && candidate.size > selected->size)) {
            selected = &candidate;
        }
    }
    return selected;
}

// DXGI R8G8B8A8_UNORM, tangent-space (0.5, 0.5, 1).
inline constexpr std::uint32_t flatNormalRgba = 0xffff8080u;
// GpuMaterial.flags bit 0 marks the mirror, bit 1 an authored normal map.
inline constexpr std::uint32_t normalMapFlag = 2u;
inline bool useFlatNormal(unsigned kind, bool emptyChain) {
    return kind == 1 && emptyChain;
}

} // namespace m3d::compute_pbr
