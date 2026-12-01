#include "m3d_zmemory_vertex.h"
#include <cstring>
#include <iostream>
#include <random>
#include <vector>
using namespace m3d::zmemory;
struct Old {float p[3];uint32_t normalPacked;float uv[2];uint32_t material,primitiveId,receiverId;};
static_assert(sizeof(Old)==36);
int main(){
 std::mt19937 rng(261201); uint64_t checked=0,invalid=0;
 for(unsigned trial=0;trial<1000;++trial){
  const unsigned n=1+rng()%2048;std::vector<Old> old(n);std::vector<PackedVertex32> packed(n);
  for(unsigned i=0;i<n;++i){auto& a=old[i];for(auto& x:a.p)x=float(int32_t(rng()))/1000.f;for(auto& x:a.uv)x=float(int32_t(rng()))/100.f;a.normalPacked=rng()&0x3fffffffu;a.primitiveId=rng();a.material=rng()&255u;a.receiverId=rng()&0xffffffu;if(i==0){a.material=255;a.receiverId=0xffffffu;a.primitiveId=0xffffffffu;}if(i==1){a.material=0;a.receiverId=0;a.primitiveId=0x80000000u;}if(!canPack(a.material,a.receiverId))return 1;auto& b=packed[i];std::memcpy(b.p,a.p,12);b.normalPacked=a.normalPacked;std::memcpy(b.uv,a.uv,8);b.materialReceiver=packMaterialReceiver(a.material,a.receiverId);b.primitiveId=a.primitiveId;}
  for(unsigned i=0;i<n;++i){auto& a=old[i];auto& b=packed[i];if(std::memcmp(a.p,b.p,12)||std::memcmp(a.uv,b.uv,8)||a.normalPacked!=b.normalPacked||a.primitiveId!=b.primitiveId||a.material!=unpackMaterial(b.materialReceiver)||a.receiverId!=unpackReceiver(b.materialReceiver))return 2;++checked;}
  for(auto a: {256u,0xffffffffu})if(canPack(a,0))return 3;else ++invalid;
  for(auto a: {0x1000000u,0xffffffffu})if(canPack(0,a))return 4;else ++invalid;
 }
 std::cout<<"configurations=1000 exact_vertices="<<checked<<" invalid_ids_rejected="<<invalid<<" stride=36->32\n";
}
