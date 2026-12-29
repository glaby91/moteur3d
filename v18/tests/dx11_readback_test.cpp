#include "m3d_dx11_readback.h"
#include <cstdint>
#include <random>
#include <vector>

int main() {
    std::mt19937 rng(43);
    for(std::size_t width=0;width<1033;++width) {
        // Exercise unaligned input, arbitrary widths and untouched guard pixels.
        std::vector<uint8_t> source(width*4+7);
        for(auto& byte:source)byte=uint8_t(rng());
        std::vector<uint32_t> result(width+4,0x12345678u);
        m3d::dx11readback::opaqueRow(source.data()+3,result.data()+1,width);
        if(result.front()!=0x12345678u || result[width+1]!=0x12345678u)return 1;
        for(std::size_t x=0;x<width;++x) {
            const uint8_t* p=source.data()+3+4*x;
            const uint32_t expected=0xff000000u|(uint32_t(p[0])<<16)|
                                    (uint32_t(p[1])<<8)|uint32_t(p[2]);
            if(result[x+1]!=expected)return 2;
        }
    }
    return 0;
}
