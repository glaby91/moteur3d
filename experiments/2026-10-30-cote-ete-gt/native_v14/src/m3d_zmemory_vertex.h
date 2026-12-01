#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
namespace m3d::zmemory {
constexpr uint32_t maxSplitVertices=12000000u;
inline constexpr bool canPack(uint32_t material,uint32_t receiver) noexcept {return material<=255u && receiver<=0xffffffu;}
inline constexpr bool validSplitCount(size_t n) noexcept{return n>0&&n<=maxSplitVertices;}
inline constexpr uint32_t packMaterialReceiver(uint32_t material,uint32_t receiver) noexcept{return material|(receiver<<8u);}
// All positions first (12 B), then attributes (20 B); both in one raw/IA buffer.
// IDs and IEEE bits are preserved; use the original 36-byte format on any overflow.
inline bool writeSplitVertex(std::vector<uint32_t>& words,size_t count,size_t i,const float* pos,uint32_t normal,const float* uv,uint32_t material,uint32_t primitive,uint32_t receiver) noexcept{
 if(!validSplitCount(count)||i>=count||words.size()!=count*8u||!canPack(material,receiver))return false;
 auto* p=words.data()+i*3u;auto* a=words.data()+count*3u+i*5u;
 std::memcpy(p,pos,12);a[0]=normal;std::memcpy(a+1,uv,8);a[3]=packMaterialReceiver(material,receiver);a[4]=primitive;return true;
}
}
