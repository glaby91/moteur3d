#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace cse::warp::render {
// Display-referred grading of packed native-endian 0xAARRGGBB pixels.
// The input has already been tone mapped and encoded for display.
struct ImageGrade {
    bool enabled=false;
    float saturation=1.f;
    float contrast=1.f;
    float vignette=0.f;
};
inline bool validImageGrade(const ImageGrade& g) noexcept {
    return std::isfinite(g.saturation) && g.saturation>=0.f && g.saturation<=2.f &&
        std::isfinite(g.contrast) && g.contrast>=.5f && g.contrast<=2.f &&
        std::isfinite(g.vignette) && g.vignette>=0.f && g.vignette<=1.f;
}
inline bool imageGradeActive(const ImageGrade& g) noexcept {
    return g.enabled && (g.saturation!=1.f || g.contrast!=1.f || g.vignette!=0.f);
}
// No allocation. Row padding and the alpha channel are preserved.
// Returns false without modifying the buffer for an invalid layout or setting.
inline bool applyImageGradeArgb32(void* pixels,std::uint32_t width,std::uint32_t height,
                                   std::size_t stride,const ImageGrade& g) noexcept {
    const auto limit=(std::numeric_limits<std::size_t>::max)();
    if(!pixels || !width || !height || std::size_t(width)>limit/4 ||
       stride<std::size_t(width)*4 || stride>limit/height || !validImageGrade(g))return false;
    if(!imageGradeActive(g))return true;
    auto* bytes=static_cast<unsigned char*>(pixels);
    const float invW=2.f/float(width),invH=2.f/float(height);
    const auto byte=[](float v) noexcept -> std::uint32_t {
        return v<=0.f?0u:v>=255.f?255u:std::uint32_t(v+.5f);
    };
    for(std::uint32_t y=0;y<height;++y){
        auto* row=bytes+std::size_t(y)*stride;
        const float ny=(float(y)+.5f)*invH-1.f;
        const float rowShade=1.f-.5f*g.vignette*ny*ny;
        for(std::uint32_t x=0;x<width;++x){
            std::uint32_t p;
            std::memcpy(&p,row+std::size_t(x)*4,4);
            float r=float((p>>16)&255u),b=float(p&255u),green=float((p>>8)&255u);
            if(g.saturation!=1.f){
                const float l=(54.f*r+183.f*green+19.f*b)*(1.f/256.f);
                r=l+(r-l)*g.saturation;green=l+(green-l)*g.saturation;b=l+(b-l)*g.saturation;
            }
            float shade=1.f;
            if(g.vignette!=0.f){
                const float nx=(float(x)+.5f)*invW-1.f;
                shade=rowShade-.5f*g.vignette*nx*nx;
            }
            if(g.contrast!=1.f){
                r=(r-127.5f)*g.contrast+127.5f;
                green=(green-127.5f)*g.contrast+127.5f;
                b=(b-127.5f)*g.contrast+127.5f;
            }
            p=(p&0xff000000u)|(byte(r*shade)<<16)|(byte(green*shade)<<8)|byte(b*shade);
            std::memcpy(row+std::size_t(x)*4,&p,4);
        }
    }
    return true;
}
} // namespace cse::warp::render
