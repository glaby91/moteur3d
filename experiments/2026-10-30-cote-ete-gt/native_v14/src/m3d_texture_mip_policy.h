#pragma once
#include <cstddef>
#include <cstdint>
namespace m3d::texture_mip {
// Destination mip number is relative to the GPU array, not the source.
// Prefer the matching dimension; for a smaller source reuse its base.
// Source chains are nonempty, ordered from largest to smallest.
template<class Chain>
constexpr std::size_t sourceIndex(const Chain& chain,std::uint32_t side) noexcept {
    for(std::size_t i=0;i<chain.size();++i)
        if(chain[i].size<=side)return i;
    return chain.empty()?0:chain.size()-1;
}
}
