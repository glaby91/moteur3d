#include "../backends/scene_refit.h"
#include "old_scene_refit.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow005.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_shadow_upload_rows.h"
#include <chrono>
#include <numeric>
#include <random>
#include <cstdio>
using namespace m3d;
using Clock=std::chrono::steady_clock;
volatile double sink=0;
template<class F> double timing(F f,int n){
  std::array<double,5> samples{};
  for(auto& ms:samples){auto start=Clock::now();for(int i=0;i<n;++i)f(i);
    ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/n;}
  std::sort(samples.begin(),samples.end());return samples[2];
}
int main(){
  unsigned n=65536,internal=(n-1)/3;Scene a;a.obj.resize(n);a.order.resize(n);a.node.resize(2*n-1);a.root=0;
  std::iota(a.order.begin(),a.order.end(),0u);
  std::mt19937 rng(12);std::shuffle(a.order.begin(),a.order.end(),rng);
  for(unsigned i=0;i<n;++i){a.obj[i].mn={float(i),0,0};a.obj[i].mx={float(i)+1,1,1};}
  for(unsigned i=0;i<n-1;++i){a.node[i].left=2*i+1;a.node[i].right=2*i+2;}
  for(unsigned i=0;i<n;++i){a.node[n-1+i].start=i;a.node[n-1+i].count=1;}
  LumaTraceBvh4 w;w.nodes.resize(internal+n);w.primitiveCount=n;
  for(unsigned i=0;i<internal;++i){auto& x=w.nodes[i];x.childCount=4;x.child0=4*i+1;x.child1=4*i+2;x.child2=4*i+3;x.child3=4*i+4;}
  for(unsigned i=0;i<n;++i){w.nodes[internal+i].firstPrimitive=i;w.nodes[internal+i].primitiveCount=1;}
  auto b=a;auto v=w;cse::warp::v18backends::SceneRefitIndex fast;cse::warp::ref_reference::SceneRefitIndex old;
  if(!fast.initialize(a,w)||!old.initialize(b,v))return 1;
  for(int count:{1,64,1024,16384,65536}){
    std::vector<std::pair<int,int>> r{{0,count}};int rep=count<100?500:count<2000?50:5;
    double baseline=timing([&](int){old.refit(b,v,r);sink+=b.node[0].mx.x;},rep);
    double updated=timing([&](int){fast.refit(a,w,r);sink+=a.node[0].mx.x;},rep);
    std::printf("refit %6d triangles  old %.3f ms  new %.3f ms\n",count,baseline,updated);
  }
  ShadowMap sh;sh.size=1024;sh.width=1024;sh.depthRange=100;sh.globalPitch=1;
  sh.d.resize(1024*1024,25.f);sh.globalDepth.resize(512*512,50.f);
  auto previous=sh.d;previous.insert(previous.end(),sh.globalDepth.begin(),sh.globalDepth.end());
  std::vector<uint16_t> out(1024*4);
  double full=timing([&](int){auto packed=zshadow005::packDepth(sh,true);sink+=packed.compact[0];},30);
  double partial=timing([&](int i){
    sh.d[512*1024+15]=25.f+float(i&1);
    auto p=shadow_upload::plan(1024,zshadow005::packedHeight(sh),sh.d,sh.globalDepth,previous);
    if(p.mode==shadow_upload::Mode::Partial)for(size_t j=0;j<p.count;++j){
      auto r=p.rows[j];out.resize(size_t(r.last-r.first)*1024);
      shadow_upload::writeRows(out.data(),1024,r,sh.d,sh.globalDepth,uint16_t(65535),[&](float x){return zshadow005::quantize(x,sh.depthRange);});
    }
    shadow_upload::rememberRows(1024,sh.d,sh.globalDepth,previous,p);sink+=out[0];
  },30);
  std::printf("shadow 1024x1024 + global 512x512: full pack %.3f ms, plan+partial pack+cache %.3f ms\n",full,partial);
}
