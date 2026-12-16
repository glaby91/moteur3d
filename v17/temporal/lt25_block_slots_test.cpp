#include "m3d_lt25_block_slots.h"
#include "m3d_ze2_shared_light.h"
#include <cassert>
#include <iostream>
#include <random>
struct Block{uint32_t first,count;};
int main(){
 using namespace m3d::escargot_gpu;
 lt25::BlockSlots<Block,512> slots;SharedLightPlan<Block> plan;
 std::vector<Block> input;std::array<uint64_t,512> gpu{};
 uint64_t hits=0,misses=0;std::mt19937 rng(173);
 for(uint32_t f=0;f<2000;++f){
  input.clear();
  // 240 stable blocks and 16 changing blocks, repeated across receivers.
  for(uint32_t i=0;i<256;++i){uint32_t key=i<240?i:1000+f*16+(i-240);input.push_back({key*8,8});}
  auto second=input;std::shuffle(second.begin(),second.end(),rng);input.insert(input.end(),second.begin(),second.end());
  std::shuffle(input.begin(),input.end(),rng);assert(plan.build(input));
  if(f%137==0){slots.invalidate();gpu.fill(0);}
  lt25::BlockSlots<Block,512>::Work w;assert(slots.prepare(plan,input.size(),w));assert(w.hits+w.dirty==plan.groups);
  assert(w.records.size()==input.size()+w.dirty);
  for(std::size_t i=input.size();i<w.records.size();++i){
   auto b=w.records[i];auto off=b.count>>6;assert(off&&((off-1)%32)==0&&(off-1)/32<gpu.size());
   gpu[(off-1)/32]=(uint64_t(b.first)<<6)|(b.count&63u);
  }
  for(std::size_t i=0;i<input.size();++i){
   auto b=w.records[i];assert(b.first==input[i].first&&(b.count&63u)==input[i].count);
   auto off=b.count>>6;assert(off&&((off-1)%32)==0&&(off-1)/32<gpu.size());
   assert(gpu[(off-1)/32]==((uint64_t(b.first)<<6)|input[i].count));
  }
  hits+=w.hits;misses+=w.dirty;
 }
 lt25::BlockSlots<Block,32> tiny;lt25::BlockSlots<Block,32>::Work w;assert(!tiny.prepare(plan,input.size(),w));
 std::cout<<"PASS 2000 plans hits="<<hits<<" misses="<<misses<<" exact slot content\n";
}
