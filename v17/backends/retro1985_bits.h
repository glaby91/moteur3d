#pragma once
// 1985: portable integer texel operations, no Qt, GPU or scene dependencies.
#include <cstddef>
#include <cstdint>
#include <cmath>
namespace cse::retro1985 {
constexpr std::uint32_t lit(std::uint32_t rgb,std::uint8_t c) noexcept {
    const auto channel=[c](std::uint32_t v){return (v*c+127u)/255u;};
    return 0xff000000u|(channel((rgb>>16)&255u)<<16)|
        (channel((rgb>>8)&255u)<<8)|channel(rgb&255u);
}
constexpr std::uint32_t mask(std::uint32_t value,unsigned bits) noexcept {
    const auto b=value&((1u<<(bits>8?8:bits))-1u);
    return b|(b<<8)|(b<<16);
}
// 64-entry reproducible mask table, not a random generator per pixel.
struct Masks {
    std::uint32_t values[64]{};
    constexpr explicit Masks(unsigned bits) {
        std::uint32_t state=0x5du;
        for(auto& m:values){
            state=(state>>1)^((0u-(state&1u))&0xb8u);
            m=mask(state,bits);
        }
    }
};
constexpr Masks subtle{2};
constexpr std::uint32_t sample(const std::uint32_t* texels,unsigned side,
    unsigned shift,std::uint32_t u,std::uint32_t v,unsigned seed,
    const Masks& masks=subtle) noexcept {
    const unsigned x=u>>16,y=v>>16;
    const unsigned index=((y&(side-1u))<<shift)|(x&(side-1u));
    const auto rgb=texels[index]|0xff000000u;
    // A black LIGHT texel must remain dark, even with XOR enabled.
    return (rgb&0xffffffu)?rgb^masks.values[(x^(y*13u)^seed)&63u]:rgb;
}
// Signed texture coordinates in wrapping Q16.16. Conversion only at block
// boundaries. Unsigned addition is defined to wrap, including negative steps.
inline std::uint32_t fixed(double texel) noexcept {
    if(!std::isfinite(texel))return 0;
    const double reduced=(texel>=-65536.0&&texel<65536.0)?texel:std::fmod(texel,65536.0);
    const auto q=static_cast<std::int64_t>(std::floor(reduced*65536.0));
    return static_cast<std::uint32_t>(q);
}
constexpr unsigned shiftFor(unsigned side) noexcept {
    unsigned shift=0;while(side>1){side>>=1;++shift;}return shift;
}
constexpr unsigned sideFor(std::size_t count,std::size_t budget,
    std::size_t metadata,unsigned limit=256) noexcept {
    if(!count||budget/count<metadata+sizeof(std::uint32_t))return 0;
    unsigned side=1;
    while(side<=limit/2 && std::size_t(side*2)*std::size_t(side*2)<=
        (budget/count-metadata)/sizeof(std::uint32_t))side*=2;
    return side;
}
}
