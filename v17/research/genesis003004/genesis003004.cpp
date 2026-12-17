#include <meshoptimizer.h>
#include "MaskedOcclusionCulling.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>
using Tri=std::array<unsigned,3>;
static std::vector<Tri> triangles(const std::vector<unsigned>& a){
 std::vector<Tri> t; for(size_t i=0;i<a.size();i+=3)t.push_back({a[i],a[i+1],a[i+2]});std::sort(t.begin(),t.end());return t;
}
static size_t misses(const std::vector<unsigned>& a,size_t capacity){
 std::vector<unsigned> cache;size_t misses=0;
 for(unsigned x:a){auto it=std::find(cache.begin(),cache.end(),x);if(it==cache.end()){++misses;if(cache.size()==capacity)cache.pop_back();}else cache.erase(it);cache.insert(cache.begin(),x);}return misses;
}
int main(){
 std::mt19937 rng(1729);uint64_t before[3]{},after[3]{},ordered[3]{};double cacheMs=0,mocMs=0;unsigned occ=0,visible=0;
 auto* moc=MaskedOcclusionCulling::Create(MaskedOcclusionCulling::SSE2);if(!moc)return 1;
 moc->SetResolution(256,256);moc->SetNearClipPlane(.08f);
 const unsigned idx[]={0,1,2,0,2,3,0,1,2,0,2,3,0,1,2,0,2,3,0,1,2,0,2,3};
 std::cout<<"MOC implementation="<<moc->GetImplementation()<<std::endl;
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
  // Full opaque square in clip coordinates at w=1. Query well within its
  // interior or strictly in front. No uncertain boundary classified as hidden.
  const float extent=.6f+float(rng()%20)*.01f;
  const float verts[]={-extent,-extent,1, extent,-extent,1, extent,extent,1,-extent,extent,1};
  t0=std::chrono::steady_clock::now();
  moc->ClearBuffer();
  auto render=moc->RenderTriangles(verts,idx,2,nullptr,MaskedOcclusionCulling::BACKFACE_NONE,MaskedOcclusionCulling::CLIP_PLANE_ALL,MaskedOcclusionCulling::VertexLayout(12,4,8));
  const unsigned reversed[]={0,2,1,0,3,2};
  moc->RenderTriangles(verts,reversed,2,nullptr,MaskedOcclusionCulling::BACKFACE_NONE,MaskedOcclusionCulling::CLIP_PLANE_ALL,MaskedOcclusionCulling::VertexLayout(12,4,8));
  const float x=float(int(rng()%41)-20)*.01f;
  auto behind=moc->TestRect(x-.04f,-.04f,x+.04f,.04f,2.f);
  auto front=moc->TestRect(x-.04f,-.04f,x+.04f,.04f,.5f);
  mocMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count();
  if(pass==0){std::vector<float> depths(256*256);moc->ComputePixelDepthBuffer(depths.data(),false);std::cout<<"render="<<render<<" behind="<<behind<<" front="<<front<<" center_depth="<<depths[128*256+128]<<" max_depth="<<*std::max_element(depths.begin(),depths.end())<<std::endl;}
  if(front!=MaskedOcclusionCulling::VISIBLE)return 3;
  ++visible;if(behind==MaskedOcclusionCulling::OCCLUDED)++occ;
 }
 MaskedOcclusionCulling::Destroy(moc);
 
 std::cout<<"cases=10000 meshopt_ms="<<cacheMs<<" moc_ms="<<mocMs<<" hidden="<<occ<<" front_visible="<<visible<<"\n";
 for(unsigned i=0;i<3;++i)std::cout<<"cache="<<(16u<<i)<<" shuffled="<<before[i]<<" optimized="<<after[i]<<" ordered_baseline="<<ordered[i]<<"\n";
 if(!occ)return 4;
}
