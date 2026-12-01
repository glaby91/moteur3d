#include "m3d_zmemory_vertex.h"
#include <cstring>
#include <iostream>
#include <random>
#include <vector>
using namespace m3d::zmemory;
struct Old {float p[3];uint32_t normal;float uv[2];uint32_t material,primitive,receiver;};
static_assert(sizeof(Old)==36);
int main(){
 std::mt19937 rng(261201); uint64_t checked=0,invalid=0;
 for(unsigned trial=0;trial<1000;++trial){
  const unsigned n=1+rng()%2048;std::vector<Old> old(n);std::vector<uint32_t> words(n*8u);
  for(unsigned i=0;i<n;++i){auto& a=old[i];for(auto& x:a.p){uint32_t b=rng();std::memcpy(&x,&b,4);}for(auto& x:a.uv){uint32_t b=rng();std::memcpy(&x,&b,4);}a.normal=rng();a.primitive=rng();a.material=rng()&255u;a.receiver=rng()&0xffffffu;if(i==0){a.material=255;a.receiver=0xffffffu;a.primitive=0xffffffffu;}if(i==1){a.material=0;a.receiver=0;a.primitive=0x80000000u;}if(!writeSplitVertex(words,n,i,a.p,a.normal,a.uv,a.material,a.primitive,a.receiver))return 1;}
  for(unsigned i=0;i<n;++i){auto& a=old[i];const auto* p=words.data()+i*3u;const auto* b=words.data()+n*3u+i*5u;if(std::memcmp(a.p,p,12)||std::memcmp(a.uv,b+1,8)||a.normal!=b[0]||a.primitive!=b[4]||a.material!=(b[3]&255u)||a.receiver!=(b[3]>>8u))return 2;++checked;}
  const auto& a=old[0];auto before=words;
  if(writeSplitVertex(words,n,n,a.p,a.normal,a.uv,0,0,0)||writeSplitVertex(words,n,0,a.p,a.normal,a.uv,256,0,0)||writeSplitVertex(words,n,0,a.p,a.normal,a.uv,0,0,0x1000000u)||writeSplitVertex(words,0,0,a.p,a.normal,a.uv,0,0,0)||writeSplitVertex(words,maxSplitVertices+1ull,0,a.p,a.normal,a.uv,0,0,0)||writeSplitVertex(words,n+1,0,a.p,a.normal,a.uv,0,0,0)||words!=before)return 3;
  invalid+=6;
 }
 std::cout<<"configurations=1000 exact_vertices="<<checked<<" invalid_inputs_rejected="<<invalid<<" stride=36->32\n";
}
