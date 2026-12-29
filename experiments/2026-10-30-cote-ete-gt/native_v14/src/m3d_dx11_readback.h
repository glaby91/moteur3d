#pragma once
#include <cstddef>
#include <cstdint>
#if defined(_M_X64) || defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#define M3D_DX11_READBACK_SSE2 1
#endif

namespace m3d::dx11readback {
// R8G8B8A8_UNORM bytes to Qt's opaque 0xFFRRGGBB pixels. The alpha
// preserving path is separate because it also needs unpremultiplication.
inline void opaqueRow(const uint8_t* src,uint32_t* dst,std::size_t count) noexcept {
    std::size_t x=0;
#if defined(M3D_DX11_READBACK_SSE2)
    const __m128i green=_mm_set1_epi32(0x0000ff00);
    const __m128i red=_mm_set1_epi32(0x000000ff);
    const __m128i blue=_mm_set1_epi32(0x00ff0000);
    const __m128i alpha=_mm_set1_epi32(static_cast<int>(0xff000000u));
    for(;count-x>=4;x+=4) {
        const __m128i rgba=_mm_loadu_si128(reinterpret_cast<const __m128i*>(src+4*x));
        const __m128i rb=_mm_or_si128(_mm_slli_epi32(_mm_and_si128(rgba,red),16),
                                      _mm_srli_epi32(_mm_and_si128(rgba,blue),16));
        const __m128i argb=_mm_or_si128(_mm_or_si128(rb,_mm_and_si128(rgba,green)),alpha);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst+x),argb);
    }
#endif
    for(;x<count;++x) {
        const uint8_t* p=src+4*x;
        dst[x]=0xff000000u|(uint32_t(p[0])<<16)|(uint32_t(p[1])<<8)|uint32_t(p[2]);
    }
}
} // namespace m3d::dx11readback
#if defined(M3D_DX11_READBACK_SSE2)
#undef M3D_DX11_READBACK_SSE2
#endif
