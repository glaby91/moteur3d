#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_ze2_shared_light.h"
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <utility>
struct Block {uint32_t first,count;};
using Plan=m3d::escargot_gpu::SharedLightPlan<Block>;
static void check(bool valid){if(!valid)throw std::runtime_error("ZE2 light packing error");}
static void verify(Plan& plan,const std::vector<Block>& blocks){
    using Key=std::pair<uint32_t,uint32_t>;
    std::map<Key,unsigned> freq,offsets;
    uint32_t total=0,saved=0,unique=0;
    for(auto b:blocks){++freq[{b.first,b.count}];total+=b.count;}
    for(auto [key,k]:freq)if(k>1){unique+=key.second;saved+=(k-1)*key.second;}
    check(plan.build(blocks)==(saved>=1024&&saved*10>=total));
    check(plan.unique==unique&&plan.saved==saved&&unique<=60000);
    check(plan.records.size()==blocks.size()+plan.groups);
    uint32_t next=1;
    for(size_t i=blocks.size();i<plan.records.size();++i){
        auto b=plan.records[i];uint32_t n=b.count&63;
        check((b.count>>6)==next&&offsets.emplace(Key{b.first,n},next).second);
        next+=n;
    }
    check(next==unique+1);
    for(size_t i=0;i<blocks.size();++i){
        auto b=blocks[i],r=plan.records[i];Key key{b.first,b.count};
        check(r.first==b.first&&(r.count&63)==b.count);
        check((r.count>>6)==(freq.at(key)>1?offsets.at(key):0u));
    }
}
int main(){
    std::mt19937 rng(170650);
    Plan plan;
    for(int k=0;k<1024;++k){
        std::vector<Block> blocks;
        for(unsigned j=0;j<500u+unsigned(k);++j){
            if(j&&rng()%3)blocks.push_back(blocks[rng()%j]);
            else blocks.push_back({uint32_t((rng()%2048)*32),uint32_t(1+rng()%32)});
        }
        verify(plan,blocks);
    }
    std::vector<Block> worst;
    for(uint32_t i=0;i<60000;++i){worst.push_back({i,1});worst.push_back({i,1});}
    verify(plan,worst);
    check(plan.groups==60000);
    check(!plan.build({})&&!plan.build({{0,32}})&&!plan.build({{1,0},{1,0}}));
    check(!plan.build({{1,33},{1,33}})&&!plan.build(std::vector<Block>(3751,{0,32})));
    for(unsigned n:{32u,33u})verify(plan,std::vector<Block>(n,{1,32}));
    std::cout<<"1024 randomized plans plus capacity and threshold cases passed\n";
}
