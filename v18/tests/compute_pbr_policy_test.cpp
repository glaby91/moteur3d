#include "m3d_compute_pbr_policy.h"
#include <cstdint>
#include <iostream>
#include <vector>

struct Mip {
    unsigned size;
    std::vector<std::uint16_t> p;
};

int main() {
    using namespace m3d::compute_pbr;
    constexpr std::size_t maxBytes=std::numeric_limits<std::uint32_t>::max();
    static_assert(fitsStructuredBuffer(maxBytes/128u,128u));
    static_assert(!fitsStructuredBuffer(maxBytes/128u+1u,128u));
    static_assert(!fitsStructuredBuffer(0u,128u) && !fitsStructuredBuffer(1u,0u));
    const std::vector<Mip> chain{
        {2, std::vector<std::uint16_t>(4)}, {8, std::vector<std::uint16_t>(64)},
        {4, std::vector<std::uint16_t>(16)}, {16, {1}}, {0, {}}
    };
    const std::vector<Mip> invalid{{4, {1}}};
    if (!selectMip(chain, 4) || selectMip(chain, 4)->size != 4 ||
        !selectMip(chain, 3) || selectMip(chain, 3)->size != 4 ||
        !selectMip(chain, 32) || selectMip(chain, 32)->size != 8 ||
        selectMip(invalid, 4) || !useFlatNormal(1, true) ||
        useFlatNormal(1, false) || useFlatNormal(2, true) ||
        flatNormalRgba != 0xffff8080u || normalMapFlag != 2u) {
        std::cerr << "Compute PBR mip policy failed\n";
        return 1;
    }
    return 0;
}
