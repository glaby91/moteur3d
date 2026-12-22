#include "m3d_lt25_constant_ranges.h"
#include <cassert>
#include <iostream>
#include <random>
int main(){
 using m3d::lt25::ConstantRanges;
 constexpr std::size_t n=38912;
 ConstantRanges<n> memo;std::array<unsigned char,n> src{},gpu{};
 std::mt19937 rng(173);std::uint64_t bytes=0,calls=0;
 for(unsigned f=0;f<4000;++f){
  for(unsigned i=0;i<64;++i)src[i]=static_cast<unsigned char>(rng());
  if(f%11==0)for(unsigned i=0;i<144;++i)src[20480+i]=static_cast<unsigned char>(rng());
  if(f%97==0)for(auto& x:src)x=static_cast<unsigned char>(rng());
  if(f%151==0)memo.invalidate();
  auto plan=memo.plan(src.data());assert(plan.count<=4);
  std::size_t end=0;
  for(std::size_t i=0;i<plan.count;++i){
   const auto r=plan.ranges[i];assert(r.begin>=end&&r.begin%16==0&&r.end%16==0&&r.begin<r.end&&r.end<=n);
   std::memcpy(gpu.data()+r.begin,src.data()+r.begin,r.end-r.begin);bytes+=r.end-r.begin;++calls;end=r.end;
  }
  assert(src==gpu);memo.commit(src.data());assert(memo.plan(src.data()).count==0);
 }
 std::cout<<"PASS 4000 payloads exact bytes="<<bytes<<" baseline="<<4000ull*n<<" calls="<<calls<<'\n';
}
