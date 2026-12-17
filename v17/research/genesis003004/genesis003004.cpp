#include <meshoptimizer.h>
#include "MaskedOcclusionCulling.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>
#include <string>
using Tri=std::array<unsigned,3>;
static std::vector<Tri> triangles(const std::vector<unsigned>& a){
 std::vector<Tri> t; for(size_t i=0;i<a.size();i+=3)t.push_back({a[i],a[i+1],a[i+2]});std::sort(t.begin(),t.end());return t;
}
static size_t misses(const std::vector<unsigned>& a,size_t capacity){
 std::vector<unsigned> cache;size_t misses=0;
 for(unsigned x:a){auto it=std::find(cache.begin(),cache.end(),x);if(it==cache.end()){++misses;if(cache.size()==capacity)cache.pop_back();}else cache.erase(it);cache.insert(cache.begin(),x);}return misses;
}
int main(int argc,char** argv){
 std::string mode=argc>1?argv[1]:"cache";
 std::mt19937 rng(1729);
 if(mode=="cache"){
 uint64_t before[3]{},after[3]{},ordered[3]{};double cacheMs=0;
 for(unsigned pass=0;pass<10000;++pass){
  unsigned n=8+rng()%17;std::vector<Tri> ts;
  for(unsigned y=0;y<n-1;++y)for(unsigned x=0;x<n-1;++x){unsigned a=y*n+x;ts.push_back({a,a+1,a+n});ts.push_back({a+1,a+n+1,a+n});}
  std::vector<unsigned> original,shuffled,optimized;
  for(auto t:ts)original.insert(original.end(),t.begin(),t.end());
  std::shuffle(ts.begin(),ts.end(),rng);
  for(auto t:ts)shuffled.insert(shuffled.end(),t.begin(),t.end());
  optimized.resize(shuffled.size());
  auto t0=std::chrono::steady_clock::now();
  meshopt_optimizeVertexCache(optimized.data(),shuffled.data(),shuffled.size(),n*n);
  cacheMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
  if(triangles(shuffled)!=triangles(optimized))return 2;
  for(unsigned i=0;i<3;++i){size_t cap=16u<<i;before[i]+=misses(shuffled,cap);after[i]+=misses(optimized,cap);ordered[i]+=misses(original,cap);}
 }
 std::cout<<"cases=10000 meshopt_ms="<<cacheMs<<"\n";
 for(unsigned i=0;i<3;++i)std::cout<<"cache="<<(16u<<i)<<" shuffled="<<before[i]<<" optimized="<<after[i]<<" ordered_baseline="<<ordered[i]<<"\n";
 return 0;
 }
 auto requested=mode=="sse2"?MaskedOcclusionCulling::SSE2:mode=="sse41"?MaskedOcclusionCulling::SSE41:MaskedOcclusionCulling::AVX2;
 auto* moc=MaskedOcclusionCulling::Create(requested);if(!moc)return 1;
 std::cout<<"MOC requested="<<requested<<" implementation="<<moc->GetImplementation()<<std::endl;
 if(moc->GetImplementation()!=requested){MaskedOcclusionCulling::Destroy(moc);return 5;}
 moc->SetResolution(256,256);moc->SetNearClipPlane(.08f);
 const unsigned idx[]={0,1,2,0,2,3,0,1,2,0,2,3,0,1,2,0,2,3,0,1,2,0,2,3};
 double ms=0;unsigned occ=0,frontOk=0,outsideOk=0,emptyOk=0;
 for(unsigned pass=0;pass<10000;++pass){
  float e=.6f+float(rng()%20)*.01f,x=float(int(rng()%41)-20)*.01f;
  alignas(32) const float verts[]={-e,-e,0,1,e,-e,0,1,e,e,0,1,-e,e,0,1};
  auto t0=std::chrono::steady_clock::now();
  moc->ClearBuffer();
  auto empty=moc->TestRect(x-.04f,-.04f,x+.04f,.04f,2.f);
  auto render=moc->RenderTriangles(verts,idx,2,nullptr,MaskedOcclusionCulling::BACKFACE_NONE);
  auto behind=moc->TestRect(x-.04f,-.04f,x+.04f,.04f,2.f);
  auto front=moc->TestRect(x-.04f,-.04f,x+.04f,.04f,.5f);
  auto outside=moc->TestRect(.90f,.90f,.98f,.98f,2.f);
  ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
  if(!pass){std::vector<float> depths(256*256);moc->ComputePixelDepthBuffer(depths.data(),false);std::cout<<"render="<<render<<" behind="<<behind<<" front="<<front<<" center_depth="<<depths[128*256+128]<<" max_depth="<<*std::max_element(depths.begin(),depths.end())<<std::endl;}
  occ+=behind==MaskedOcclusionCulling::OCCLUDED;frontOk+=front==MaskedOcclusionCulling::VISIBLE;outsideOk+=outside==MaskedOcclusionCulling::VISIBLE;emptyOk+=empty==MaskedOcclusionCulling::VISIBLE;
 }
 MaskedOcclusionCulling::Destroy(moc);
 std::cout<<"cases=10000 mode="<<mode<<" moc_ms="<<ms<<" hidden="<<occ<<" front_visible="<<frontOk<<" outside_visible="<<outsideOk<<" empty_visible="<<emptyOk<<std::endl;
 return occ==10000&&frontOk==10000&&outsideOk==10000&&emptyOk==10000?0:4;
}
