#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>
namespace m3d::zmemory {
// FP32 positions and UV, unchanged UNORM10 normals and full 32-bit primitive ID.
struct PackedVertex32 { float p[3]; uint32_t normalPacked; float uv[2]; uint32_t materialReceiver,primitiveId; };
static_assert(sizeof(PackedVertex32)==32 && std::is_trivially_copyable<PackedVertex32>::value);
static_assert(offsetof(PackedVertex32,normalPacked)==12 && offsetof(PackedVertex32,uv)==16 && offsetof(PackedVertex32,materialReceiver)==24 && offsetof(PackedVertex32,primitiveId)==28);
inline constexpr bool canPack(uint32_t material,uint32_t receiver) noexcept {return material<=255u && receiver<=0xffffffu;}
inline constexpr uint32_t packMaterialReceiver(uint32_t material,uint32_t receiver) noexcept {return material|(receiver<<8u);}
inline constexpr uint32_t unpackMaterial(uint32_t word) noexcept {return word&255u;}
inline constexpr uint32_t unpackReceiver(uint32_t word) noexcept {return word>>8u;}
}
