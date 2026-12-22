#include "m3d_genesis002.h"
#include "m3d_lt2_geometry001.h"
#include "m3d_lt2_experimental004.h"
#include <random>
#include <iostream>
#include <cassert>
struct V {float x,y,z;};
struct B {unsigned first=0,count=0;V mn{},mx{};};
int main(){
 using namespace m3d::lt2;
 std::mt19937 rng(1729);
 unsigned long long cases=0,checks=0;
 for(unsigned pass=0;pass<10000;++pass){
  std::vector<B> source;const unsigned n=3*(1+rng()%512);
  for(unsigned i=0;i<n;++i){float x=float(int(rng()%300)-150);V p{x,float(rng()%50),float(rng()%100)};source.push_back({i,1,p,p});}
  std::vector<B> chunks;geometry001::build(chunks,source.size(),3*m3d::genesis002::batch(64,source.size()),[&](size_t i){return source[i];});
  std::vector<experimental004::HierarchyGroup<B>> groups;experimental004::prepareHierarchy(chunks,groups);
  std::vector<uint8_t> a,b;
  const float cut=float(int(rng()%300)-150);
  auto tight=[&](const B& q){return q.mx.x>=cut;};
  auto ref=[&](size_t i){return tight(chunks[i]);};
  experimental004::visibility(chunks,a,2,ref,tight);
  experimental004::visibility(chunks,b,6,ref,tight,&groups);
  if(a!=b)return 1;
  for(size_t i=0;i<chunks.size();++i){auto q=chunks[i];if(q.first%3||q.count%3)return 2;
   for(size_t j=q.first;j<size_t(q.first)+q.count;++j){if(source[j].mn.x>=cut&&!b[i])return 3;++checks;}}
  ++cases;
 }
 std::cout<<"cases="<<cases<<" vertex_checks="<<checks<<" errors=0\n";
}
