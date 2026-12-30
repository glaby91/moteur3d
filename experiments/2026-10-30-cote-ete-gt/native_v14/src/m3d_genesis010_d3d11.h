#pragma once
// GENESIS010: independent opaque Compute visibility and LT2.5 composition.
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include "m3d_directx11_raster_shader.h"
#include "m3d_genesis017_tile_prepared.h"
#include "m3d_genesis019_tile_pruned.h"
namespace m3d::genesis010 {
using Microsoft::WRL::ComPtr;
// Set before device/shader creation; 0 restores the previous GENESIS012 path.
inline bool costProfileEnabled(){const char* p=std::getenv("CSE_WARP_GENESIS013_OPT");return !p||std::strcmp(p,"0")!=0;}
inline std::string costProfilePrefix(){return costProfileEnabled()?"#define GENESIS013_COST_PROFILE 1\n":"";}
inline const char* visibilityHlsl=R"HLSL(
ByteAddressBuffer positions : register(t0);
Buffer<uint> indices : register(t1);
RWBuffer<uint> depthKeys : register(u0);
RWBuffer<uint> owners : register(u1);
cbuffer Params : register(b0) {
 float4 eye; float4 forward; float4 right; float4 up;
 uint4 dims; // width,height,source triangle count,position stride
 uint4 config; // indexed,mode,stageIndex,lanes per triangle
 float4 projection; // tanHalf,aspect,near,far
 uint4 options; // MSAA sample count
};
float3 viewPoint(uint source){
 uint id=config.x!=0?indices[source]:source;
 float3 q=asfloat(positions.Load3(id*dims.w))-eye.xyz;
 return float3(dot(q,right.xyz),dot(q,up.xyz),dot(q,forward.xyz));
}
// Host guarantees that lanes and samples are positive powers of two.
uint pow2Quotient(uint x,uint d){
#ifdef GENESIS013_COST_PROFILE
 return x>>uint(firstbithigh(d));
#else
 return x/d;
#endif
}
uint pow2Remainder(uint x,uint d){
#ifdef GENESIS013_COST_PROFILE
 return x&(d-1u);
#else
 return x%d;
#endif
}
float sideZ(float3 p,float z,bool lower){return lower?p.z-z:z-p.z;}
uint clipZ(float3 inputPoly[6],uint n,float z,bool lower,out float3 outputPoly[6]){
 [unroll] for(uint j=0;j<6;++j)outputPoly[j]=0;
 uint count=0;
 [loop] for(uint i=0;i<n;++i){
  #ifdef GENESIS013_COST_PROFILE
  uint next=i+1u; if(next==n)next=0u;
#else
  uint next=(i+1u)%n;
#endif
  float3 a=inputPoly[i],b=inputPoly[next];float da=sideZ(a,z,lower),db=sideZ(b,z,lower);
  if(da>=0){outputPoly[count]=a;++count;}
  if((da>=0)!=(db>=0)){outputPoly[count]=lerp(a,b,da/(da-db));++count;}
 }
 return count;
}
float3 screen(float3 p){
 float inv=1.0/p.z;
 return float3((.5+.5*p.x*inv/projection.x)*dims.x,
  (.5-.5*p.y*inv*projection.y/projection.x)*dims.y,inv);
}
float3 edgeEq(float2 a,float2 b){return float3(a.y-b.y,b.x-a.x,a.x*b.y-a.y*b.x);}
float eval(float3 e,float2 p){return (e.x*p.x+e.y*p.y)+e.z;}
void constrain(float3 e,float y,inout int lo,inout int hi){
 // Conservative span: expand estimate, then use the exact same edge test.
 // Near-horizontal edges cannot reduce the span safely.
 if(abs(e.x)<1e-5)return;
 #ifdef GENESIS013_COST_PROFILE
 // Approximate reciprocal only for a conservative bound, NEVER for the depth key.
 // Extra guard and no narrowing for extreme/nonfinite values.
 float invE=rcp(e.x),v=-(e.y*y+e.z)*invE-.5;
 float guard=2.+2e-5*(abs(e.y*y)+abs(e.z))*abs(invE);
 if(!isfinite(v)||!isfinite(guard)||abs(v)>1e6||guard>1e6)return;
#else
 float v=-(e.y*y+e.z)/e.x-.5;
 float guard=2.+1e-5*(abs(e.y*y)+abs(e.z))/abs(e.x);
#endif
 if(e.x>0)lo=max(lo,int(clamp(floor(v-guard),-1.,float(dims.x))));
 else hi=min(hi,int(clamp(ceil(v+guard),-1.,float(dims.x))));
}
float2 sampleOffset(uint s,uint n){
 if(n==1u)return float2(0,0);
 if(n==2u)return s==0u?float2(4,4)/16.:float2(-4,-4)/16.;
 if(n==4u){const int2 p[4]={int2(-2,-6),int2(6,-2),int2(-6,2),int2(2,6)};return float2(p[s])/16.;}
 const int2 p[8]={int2(1,-3),int2(-1,3),int2(5,1),int2(-3,-5),int2(-5,5),int2(-7,-1),int2(3,7),int2(7,-7)};
 return float2(p[s])/16.;
}
bool insideEdge(float3 e,float w){return w>0.0||(w==0.0&&(e.x>0.0||(e.x==0.0&&e.y>0.0)));}
void raster(float3 a,float3 b,float3 c,uint id,uint local){
 float3 e0=edgeEq(b.xy,c.xy),e1=edgeEq(c.xy,a.xy),e2=edgeEq(a.xy,b.xy);
 float area=eval(e0,a.xy);
 if(!isfinite(area)||abs(area)<1e-7)return;
 if(area<0){e0=-e0;e1=-e1;e2=-e2;area=-area;}
 float2 mn=min(a.xy,min(b.xy,c.xy)),mx=max(a.xy,max(b.xy,c.xy));
 uint samples=options.x;float margin=samples>1u?.9375:.5,low=1.-margin;
 if(!all(isfinite(mn))||!all(isfinite(mx))||mx.x<low||mx.y<low||mn.x>dims.x-low||mn.y>dims.y-low)return;
 int x0=int(clamp(ceil(mn.x-margin),0.,float(dims.x-1)));
 int x1=int(clamp(floor(mx.x-low),0.,float(dims.x-1)));
 int y0=int(clamp(ceil(mn.y-margin),0.,float(dims.y-1)));
 int y1=int(clamp(floor(mx.y-low),0.,float(dims.y-1)));
 bool useScan=config.y==1u||(config.y==3u&&(x1-x0+1)*(y1-y0+1)>64);
 [loop] for(int y=y0+int(local);y<=y1;y+=int(config.w)){
  int lo=x0,hi=x1;float sy=float(y)+.5;
  // Work per sample line: the Scanline bounds must include actual sample Y/X.
  [loop] for(uint sampleIdx=0;sampleIdx<samples;++sampleIdx){
   float2 offset=sampleOffset(sampleIdx,samples);lo=x0;hi=x1;
   if(useScan){
    // Shift edge intercept for sample X; retain conservative margin.
    float3 f0=e0,f1=e1,f2=e2;
    f0.z+=e0.x*offset.x;f1.z+=e1.x*offset.x;f2.z+=e2.x*offset.x;
    constrain(f0,sy+offset.y,lo,hi);constrain(f1,sy+offset.y,lo,hi);constrain(f2,sy+offset.y,lo,hi);
   }
   [loop] for(int x=lo;x<=hi;++x){
    float2 pt=float2(float(x)+.5,sy)+offset;
    float w0=eval(e0,pt),w1=eval(e1,pt),w2=eval(e2,pt);
    if(!insideEdge(e0,w0)||!insideEdge(e1,w1)||!insideEdge(e2,w2))continue;
    float inv=((w0*a.z+w1*b.z)+w2*c.z)/area;
    if(!isfinite(inv)||inv<=0)continue;
    uint key=asuint(inv),pix=(uint(y)*dims.x+uint(x))*samples+sampleIdx,previous;
    if(config.z==0)InterlockedMax(depthKeys[pix],key,previous);
    // LESS_EQUAL reference: later original triangle wins an exact depth tie.
    else if(depthKeys[pix]==key)InterlockedMax(owners[pix],id+1,previous);
   }
  }
 }
}
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,local=pow2Remainder(lane,lanes);
 uint id=(group.x+group.y*32768u)*(pow2Quotient(64u,lanes))+pow2Quotient(lane,lanes);
 if(id>=dims.z)return;
 float3 p[6],q[6],r[6];
 [unroll] for(uint k=0;k<6;++k)p[k]=0;
 p[0]=viewPoint(id*3);p[1]=viewPoint(id*3+1);p[2]=viewPoint(id*3+2);
 if(!all(isfinite(p[0]))||!all(isfinite(p[1]))||!all(isfinite(p[2])))return;
 #ifdef GENESIS013_COST_PROFILE
 float mn=min(p[0].z,min(p[1].z,p[2].z)),mx=max(p[0].z,max(p[1].z,p[2].z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){raster(screen(p[0]),screen(p[1]),screen(p[2]),id,local);return;}
#endif
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 a=screen(r[0]);
 [loop] for(uint k=1;k+1<n;++k)raster(a,screen(r[k]),screen(r[k+1]),id,local);
}
)HLSL";
struct alignas(16) Params{
 float eye[4]{},forward[4]{},right[4]{},up[4]{};
 uint32_t dims[4]{},config[4]{};
 float projection[4]{};
 uint32_t options[4]{};
};
static_assert(sizeof(Params)==128,"GENESIS010 constant layout");
inline unsigned envMode(){
 const char* p=std::getenv("CSE_WARP_GENESIS010_MODE");
 return p&&std::strcmp(p,"scanline")==0?1u:p&&std::strcmp(p,"pineda")==0?2u:p&&std::strcmp(p,"hybrid")==0?3u:p&&std::strcmp(p,"compact")==0?4u:p&&std::strcmp(p,"tile")==0?5u:p&&std::strcmp(p,"fast")==0?6u:p&&std::strcmp(p,"culled")==0?7u:p&&std::strcmp(p,"compactp")==0?8u:p&&std::strcmp(p,"tilelocal")==0?9u:p&&std::strcmp(p,"group")==0?10u:p&&std::strcmp(p,"tileowned")==0?11u:
 p&&std::strcmp(p,"compactdirect")==0?12u:p&&std::strcmp(p,"compactadaptive")==0?13u:p&&std::strcmp(p,"compactboth")==0?14u:
 p&&std::strcmp(p,"compactspatial")==0?15u:p&&std::strcmp(p,"compactspatialwide")==0?16u:p&&std::strcmp(p,"compactall")==0?17u:
 p&&std::strcmp(p,"compactadapt8")==0?18u:p&&std::strcmp(p,"compactadapt8direct")==0?19u:
 p&&std::strcmp(p,"compactprepared")==0?20u:p&&std::strcmp(p,"compactprepareddirect")==0?21u:
 p&&std::strcmp(p,"compactband")==0?22u:p&&std::strcmp(p,"compactbanddirect")==0?23u:
 p&&std::strcmp(p,"compactadapt2")==0?24u:p&&std::strcmp(p,"compactadapt2direct")==0?25u:
 p&&std::strcmp(p,"compactadapt4")==0?26u:p&&std::strcmp(p,"compactadapt4direct")==0?27u:p&&std::strcmp(p,"tilehybrid")==0?28u:p&&std::strcmp(p,"tilehybridprepared")==0?29u:p&&std::strcmp(p,"tilehybridpruned")==0?30u:0u;
}
inline unsigned envLanes(){
 const char* p=std::getenv("CSE_WARP_GENESIS010_LANES");
 if(p)for(unsigned n:{1u,2u,4u,8u,16u,32u,64u})if(std::to_string(n)==p)return n;
 return 8;
}

struct WorkBlock {uint32_t first,count;};
inline bool directMode(unsigned mode){return mode==12u||mode==14u||mode==17u||mode==19u||mode==21u||mode==23u||mode==25u||mode==27u;}
inline bool adaptiveMode(unsigned mode){return mode==13u||mode==14u||mode==17u||mode==18u||mode==19u||(mode>=24u&&mode<=27u);}
inline bool adaptive8Mode(unsigned mode){return mode==18u||mode==19u;}
// Separate tiny-record queue: clamp to requested maximum lanes, preserve large queue.
inline unsigned adaptiveSmallLanes(unsigned mode){return adaptive8Mode(mode)?8u:(mode==24u||mode==25u)?2u:(mode==26u||mode==27u)?4u:1u;}
inline bool preparedMode(unsigned mode){return mode>=20u&&mode<=23u;}
inline bool bandMode(unsigned mode){return mode==22u||mode==23u;}
inline unsigned spatialWindow(unsigned mode){return mode==16u?4096u:mode==15u||mode==17u?1024u:0u;}
// Camera-local 6-bit Morton key, conservative ordering only (never culling).
inline uint32_t spatialKey(float x,float y,float z,float tanHalf,float aspect){
 if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||!std::isfinite(tanHalf)||!std::isfinite(aspect)||z<=0.f||tanHalf<=0.f)return 4095u;
 float u=.5f+.5f*x/z/tanHalf,v=.5f-.5f*y/z*aspect/tanHalf;
 if(!std::isfinite(u)||!std::isfinite(v))return 4095u;
 unsigned a=unsigned((std::max)(0.f,(std::min)(63.f,u*64.f))),b=unsigned((std::max)(0.f,(std::min)(63.f,v*64.f)));
 uint32_t key=0;for(unsigned i=0;i<6;++i)key|=((a>>i)&1u)<<(2*i),key|=((b>>i)&1u)<<(2*i+1);
 return key;
}
inline void sortLocalized(std::vector<WorkBlock>& blocks,const std::vector<uint32_t>& keys,unsigned window){
 if(!window||keys.size()!=blocks.size())return;
 struct Entry{WorkBlock block;uint32_t key;};std::vector<Entry> scratch;scratch.reserve((std::min)(size_t(window),blocks.size()));
 for(size_t begin=0;begin<blocks.size();begin+=window){
  const size_t end=(std::min)(blocks.size(),begin+window);
  scratch.clear();for(size_t i=begin;i<end;++i)scratch.push_back({blocks[i],keys[i]});
  std::stable_sort(scratch.begin(),scratch.end(),[](const Entry& a,const Entry& b){return a.key<b.key;});
  for(size_t i=begin;i<end;++i)blocks[i]=scratch[i-begin].block;
 }
}
struct alignas(16) Extra {uint32_t groups,tilesX,tilesY,fallbackGroups;};
static_assert(sizeof(WorkBlock)==8&&sizeof(Extra)==16,"GENESIS011 layout");
struct Report {uint32_t projected=0,recordOverflow=0,tileOverflow=0,binEntries=0;};
// Keep each raw string below MSVC's 16 KiB literal limit (C2026).
// Concatenate at runtime: exact shader bytes, including newlines, are unchanged.
inline const char* optimizedHlslPart1=R"G011(
struct Projected {float3 a;float3 b;float3 c;uint id;};
StructuredBuffer<uint2> workBlocks : register(t2);
RWStructuredBuffer<Projected> projected : register(u2);
RWBuffer<uint> tileCounts : register(u3);
RWBuffer<uint> tileLists : register(u4);
RWBuffer<uint> status : register(u5);
RWByteAddressBuffer args : register(u6);
cbuffer More : register(b1){uint4 extra;};
bool bounds(float3 a,float3 b,float3 c,out int4 box){
 float3 e=edgeEq(b.xy,c.xy);float area=eval(e,a.xy);
 float2 mn=min(a.xy,min(b.xy,c.xy)),mx=max(a.xy,max(b.xy,c.xy));
 float margin=options.x>1u?.9375:.5,low=1.-margin;
 box=0;
 if(!isfinite(area)||abs(area)<1e-7||!all(isfinite(mn))||!all(isfinite(mx))||mx.x<low||mx.y<low||mn.x>dims.x-low||mn.y>dims.y-low)return false;
 box=int4(int(clamp(ceil(mn.x-margin),0.,float(dims.x-1))),int(clamp(ceil(mn.y-margin),0.,float(dims.y-1))),
 int(clamp(floor(mx.x-low),0.,float(dims.x-1))),int(clamp(floor(mx.y-low),0.,float(dims.y-1))));
 return box.x<=box.z&&box.y<=box.w;
}
void emit(float3 a,float3 b,float3 c,uint id){
 int4 box;if(!bounds(a,b,c,box))return;
 uint pos;InterlockedAdd(status[0],1u,pos);
 if(pos>=options.w){InterlockedOr(status[1],1u);return;}
 Projected v;v.a=a;v.b=b;v.c=c;v.id=id;projected[pos]=v;
 if(options.y!=2u&&options.y!=3u&&options.y!=8u)return;
 uint2 lo=uint2(box.xy)/16u,hi=uint2(box.zw)/16u;
 [loop] for(uint y=lo.y;y<=hi.y;++y)[loop]for(uint x=lo.x;x<=hi.x;++x){
  uint tile=y*extra.y+x,slot;
  InterlockedAdd(tileCounts[tile],1u,slot);
  if(slot<options.z)tileLists[tile*options.z+slot]=pos;
  else InterlockedOr(status[2],1u);
 }
}
[numthreads(64,1,1)]
void Build(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint g=group.x+group.y*32768u;if(g>=extra.x)return;
 uint2 block=workBlocks[g];if(lane>=block.y)return;
 uint id=block.x+lane;if(id>=dims.z)return;
 float3 a=viewPoint(id*3),b=viewPoint(id*3+1),c=viewPoint(id*3+2);
 if(!all(isfinite(a))||!all(isfinite(b))||!all(isfinite(c)))return;
 float mn=min(a.z,min(b.z,c.z)),mx=max(a.z,max(b.z,c.z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){emit(screen(a),screen(b),screen(c),id);return;}
 float3 p[6],q[6],r[6];[unroll]for(uint i=0;i<6;++i)p[i]=0;
 p[0]=a;p[1]=b;p[2]=c;
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 first=screen(r[0]);[loop]for(uint k=1;k+1<n;++k)emit(first,screen(r[k]),screen(r[k+1]),id);
}
// GENESIS014: coherent front/back queues in the existing bounded record pool.
// GEN017: reserve global queue space once per group, not per triangle.
groupshared Projected adaptiveRecords[256];
groupshared uint adaptiveCount,adaptiveSmallCount,adaptiveLargeCount;
groupshared uint adaptiveSmallBase,adaptiveLargeBase,adaptiveAccepted;
groupshared uint adaptiveClassSlot[256];
void emitAdaptive(float3 a,float3 b,float3 c,uint id){
 int4 box;if(!bounds(a,b,c,box))return;
 uint total;InterlockedAdd(adaptiveCount,1u,total);
 if(total>=256u){InterlockedOr(status[1],1u);return;}
 uint width=uint(box.z-box.x+1),height=uint(box.w-box.y+1);
 // Single lane for tiny footprints; larger triangles retain the selected
 // lanes per triangle. All exact coverage and depth arithmetic is unchanged.
 bool small=options.y==6u?(height<=2u||width*height<=16u):
            options.y==7u?(height<=4u||width*height<=32u):
            options.y==4u?(height<=8u||width*height<=64u):(height<=2u||width*height<=16u);
 uint slot;if(small)InterlockedAdd(adaptiveSmallCount,1u,slot);else InterlockedAdd(adaptiveLargeCount,1u,slot);
 Projected v;v.a=a;v.b=b;v.c=c;v.id=id;
 adaptiveRecords[total]=v;adaptiveClassSlot[total]=slot|(small?0u:0x80000000u);
}
void buildAdaptiveLocal(uint3 group,uint lane){
 uint g=group.x+group.y*32768u;if(g>=extra.x)return;
 uint2 block=workBlocks[g];if(lane>=block.y)return;
 uint id=block.x+lane;if(id>=dims.z)return;
 float3 a=viewPoint(id*3),b=viewPoint(id*3+1),c=viewPoint(id*3+2);
 if(!all(isfinite(a))||!all(isfinite(b))||!all(isfinite(c)))return;
 float mn=min(a.z,min(b.z,c.z)),mx=max(a.z,max(b.z,c.z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){emitAdaptive(screen(a),screen(b),screen(c),id);return;}
 float3 p[6],q[6],r[6];[unroll]for(uint i=0;i<6;++i)p[i]=0;
 p[0]=a;p[1]=b;p[2]=c;
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 first=screen(r[0]);[loop]for(uint k=1;k+1<n;++k)emitAdaptive(first,screen(r[k]),screen(r[k+1]),id);
}
[numthreads(64,1,1)]
void BuildAdaptive(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 if(lane==0u){adaptiveCount=0u;adaptiveSmallCount=0u;adaptiveLargeCount=0u;adaptiveAccepted=0u;}
 GroupMemoryBarrierWithGroupSync();
 buildAdaptiveLocal(group,lane);
 GroupMemoryBarrierWithGroupSync();
 uint n=min(adaptiveCount,256u);
 if(lane==0u && n>0u){
  uint base;InterlockedAdd(status[0],n,base);
  if(adaptiveCount>256u || base>options.w || n>options.w-base)InterlockedOr(status[1],1u);
  else{
   if(adaptiveSmallCount>0u)InterlockedAdd(tileCounts[0],adaptiveSmallCount,adaptiveSmallBase);
   if(adaptiveLargeCount>0u)InterlockedAdd(tileCounts[1],adaptiveLargeCount,adaptiveLargeBase);
   adaptiveAccepted=1u;
  }
 }
 GroupMemoryBarrierWithGroupSync();
 if(adaptiveAccepted!=0u){
  for(uint j=lane;j<n;j+=64u){
   uint tag=adaptiveClassSlot[j],slot=tag&0x7fffffffu;
   uint dest=(tag&0x80000000u)!=0u?options.w-1u-adaptiveLargeBase-slot:adaptiveSmallBase+slot;
   projected[dest]=adaptiveRecords[j];
  }
 }
}
// GENESIS012: group-local compaction; at most one global reservation per group.
groupshared Projected pendingRecords[256];
groupshared uint pendingCount;
groupshared uint pendingBase;
void emitLocal(float3 a,float3 b,float3 c,uint id){
 int4 box;if(!bounds(a,b,c,box))return;
 uint pos;InterlockedAdd(pendingCount,1u,pos);
 if(pos>=256u){InterlockedOr(status[1],1u);return;}
 Projected v;v.a=a;v.b=b;v.c=c;v.id=id;pendingRecords[pos]=v;
}
void buildLocal(uint id){
 if(id>=dims.z)return;
 float3 a=viewPoint(id*3),b=viewPoint(id*3+1),c=viewPoint(id*3+2);
 if(!all(isfinite(a))||!all(isfinite(b))||!all(isfinite(c)))return;
 float mn=min(a.z,min(b.z,c.z)),mx=max(a.z,max(b.z,c.z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){emitLocal(screen(a),screen(b),screen(c),id);return;}
 float3 p[6],q[6],r[6];[unroll]for(uint i=0;i<6;++i)p[i]=0;
 p[0]=a;p[1]=b;p[2]=c;
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 first=screen(r[0]);[loop]for(uint k=1;k+1<n;++k)emitLocal(first,screen(r[k]),screen(r[k+1]),id);
}
[numthreads(64,1,1)]
void BuildGroup(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 if(lane==0u){pendingCount=0u;pendingBase=0u;}
 GroupMemoryBarrierWithGroupSync();
 uint g=group.x+group.y*32768u;
 if(g<extra.x){uint2 block=workBlocks[g];if(lane<block.y)buildLocal(block.x+lane);}
 GroupMemoryBarrierWithGroupSync();
 uint n=min(pendingCount,256u);
 if(lane==0u&&n>0u){
  InterlockedAdd(status[0],n,pendingBase);
  if(pendingBase>options.w || n>options.w-pendingBase)InterlockedOr(status[1],1u);
 }
 GroupMemoryBarrierWithGroupSync();
 for(uint j=lane;j<n;j+=64u){
  uint dest=pendingBase+j;
  if(dest<options.w){
   Projected v=pendingRecords[j];projected[dest]=v;
   // TileHybrid shares group-local projection compaction with BuildGroup.
   // Preserve the contiguous record layout used by overflow repair.
   if(options.y==8u){
    int4 box;if(bounds(v.a,v.b,v.c,box)){
     uint2 lo=uint2(box.xy)/16u,hi=uint2(box.zw)/16u;
     [loop]for(uint y=lo.y;y<=hi.y;++y)[loop]for(uint x=lo.x;x<=hi.x;++x){
      uint tile=y*extra.y+x,slot;
      InterlockedAdd(tileCounts[tile],1u,slot);
      if(slot<options.z)tileLists[tile*options.z+slot]=dest;
      else InterlockedOr(status[2],1u);
     }
    }
   }
  }
 }
}
// GENESIS012: original raster, conservative work catalogue,
// explicit lanes per triangle. No intermediate projected-record buffer.
[numthreads(64,1,1)]
void Culled(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,globalGroup=group.x+group.y*32768u;
 uint g=pow2Quotient(globalGroup,lanes);if(g>=extra.x)return;
 uint2 block=workBlocks[g];uint offset=(pow2Remainder(globalGroup,lanes))*(pow2Quotient(64u,lanes))+pow2Quotient(lane,lanes);
 if(offset>=block.y)return;
 uint id=block.x+offset,local=pow2Remainder(lane,lanes);if(id>=dims.z)return;
)G011";
inline const char* optimizedHlslPart2=R"G011( float3 a=viewPoint(id*3),b=viewPoint(id*3+1),c=viewPoint(id*3+2);
 if(!all(isfinite(a))||!all(isfinite(b))||!all(isfinite(c)))return;
 #ifdef GENESIS013_COST_PROFILE
 float mn=min(a.z,min(b.z,c.z)),mx=max(a.z,max(b.z,c.z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){raster(screen(a),screen(b),screen(c),id,local);return;}
#endif
 uint n;
 // Same clipping arithmetic as the original shader, avoiding changed coverage.
 float3 p[6],q[6],r[6];[unroll]for(uint i=0;i<6;++i)p[i]=0;
 p[0]=a;p[1]=b;p[2]=c;
 n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 first=screen(r[0]);[loop]for(uint k=1;k+1<n;++k)raster(first,screen(r[k]),screen(r[k+1]),id,local);
}
// No intermediate projected buffer: a low-overhead alternative for microtriangles.
[numthreads(64,1,1)]
void Fast(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint g=group.x+group.y*32768u;if(g>=extra.x)return;
 uint2 block=workBlocks[g];if(lane>=block.y)return;
 uint id=block.x+lane;if(id>=dims.z)return;
 float3 a=viewPoint(id*3),b=viewPoint(id*3+1),c=viewPoint(id*3+2);
 if(!all(isfinite(a))||!all(isfinite(b))||!all(isfinite(c)))return;
 float mn=min(a.z,min(b.z,c.z)),mx=max(a.z,max(b.z,c.z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){raster(screen(a),screen(b),screen(c),id,0u);return;}
 float3 p[6],q[6],r[6];[unroll]for(uint i=0;i<6;++i)p[i]=0;
 p[0]=a;p[1]=b;p[2]=c;
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 first=screen(r[0]);[loop]for(uint k=1;k+1<n;++k)raster(first,screen(r[k]),screen(r[k+1]),id,0u);
}
void writeDispatch(uint addr,uint groups){
 args.Store3(addr,uint3(min(groups,32768u),max(1u,(groups+32767u)/32768u),1u));
}
[numthreads(1,1,1)]
void Finish(uint3 tid:SV_DispatchThreadID){
 bool fallback=status[1]!=0u;
 bool tiled=(options.y==2u&&status[2]==0u||options.y==3u||options.y==8u)&&!fallback;
 bool repair=(options.y==3u||options.y==8u)&&status[2]!=0u;
 uint n=min(status[0],options.w),per=pow2Quotient(64u,config.w);
 writeDispatch(0u,!fallback&&(!tiled||repair)?(n+per-1u)/per:0u);
 writeDispatch(12u,fallback?extra.w:0u);
 args.Store3(24u,tiled?uint3(extra.y,extra.z,1u):uint3(0,1,1));
}
[numthreads(1,1,1)]
void FinishAdaptive(uint3 tid:SV_DispatchThreadID){
 bool fallback=status[1]!=0u;
 uint ns=tileCounts[0],nl=tileCounts[1],per=64u/config.w;
 uint smallLanes=options.y==4u?8u:options.y==6u?2u:options.y==7u?4u:1u;
 uint smallPer=64u/min(smallLanes,config.w);
 writeDispatch(0u,fallback?0u:(ns+smallPer-1u)/smallPer);
 writeDispatch(12u,fallback?extra.w:0u);
 writeDispatch(24u,fallback?0u:(nl+per-1u)/per);
 // Bin entries field has no tile meaning for this path: report small records,
 // while status[0] remains total projected records and status[2] stays zero.
 status[3]=ns;
}
[numthreads(64,1,1)]
void CompactSmall(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,local=pow2Remainder(lane,lanes);
 uint id=(group.x+group.y*32768u)*pow2Quotient(64u,lanes)+pow2Quotient(lane,lanes);if(id>=tileCounts[0])return;
 Projected p=projected[id];raster(p.a,p.b,p.c,p.id,local);
}
[numthreads(64,1,1)]
void CompactLarge(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,local=pow2Remainder(lane,lanes);
 uint id=(group.x+group.y*32768u)*pow2Quotient(64u,lanes)+pow2Quotient(lane,lanes);
 if(id>=tileCounts[1])return;
 Projected p=projected[options.w-1u-id];raster(p.a,p.b,p.c,p.id,local);
}
[numthreads(64,1,1)]
void Compact(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,local=pow2Remainder(lane,lanes);
 uint id=(group.x+group.y*32768u)*(pow2Quotient(64u,lanes))+pow2Quotient(lane,lanes);
 if(id>=min(status[0],options.w))return;
 Projected p=projected[id];raster(p.a,p.b,p.c,p.id,local);
}
groupshared uint tileDepth[2048];
groupshared uint tileOwner[2048];
void tileRaster(Projected p,uint2 origin,bool ownerPhase){
 float3 a=p.a,b=p.b,c=p.c,e0=edgeEq(b.xy,c.xy),e1=edgeEq(c.xy,a.xy),e2=edgeEq(a.xy,b.xy);
 float area=eval(e0,a.xy);if(!isfinite(area)||abs(area)<1e-7)return;
 if(area<0){e0=-e0;e1=-e1;e2=-e2;area=-area;}
 int4 box;if(!bounds(a,b,c,box))return;
 int2 lo=max(box.xy,int2(origin)),hi=min(box.zw,int2(origin)+15);
 if(any(lo>hi))return;
 [loop]for(int y=lo.y;y<=hi.y;++y)[loop]for(uint sampleIdx=0;sampleIdx<options.x;++sampleIdx){
  float2 offset=sampleOffset(sampleIdx,options.x);int left=lo.x,rightEdge=hi.x;
  // Same conservative span as GENESIS010, narrowed to the current tile.
  if((box.z-box.x+1)*(box.w-box.y+1)>64){
   float3 f0=e0,f1=e1,f2=e2;
   f0.z+=e0.x*offset.x;f1.z+=e1.x*offset.x;f2.z+=e2.x*offset.x;
   float sy=float(y)+.5+offset.y;
   constrain(f0,sy,left,rightEdge);constrain(f1,sy,left,rightEdge);constrain(f2,sy,left,rightEdge);
  }
  [loop]for(int x=left;x<=rightEdge;++x){
   float2 pt=float2(float(x)+.5,float(y)+.5)+offset;
   float w0=eval(e0,pt),w1=eval(e1,pt),w2=eval(e2,pt);
   if(!insideEdge(e0,w0)||!insideEdge(e1,w1)||!insideEdge(e2,w2))continue;
   float inv=((w0*a.z+w1*b.z)+w2*c.z)/area;
   if(!isfinite(inv)||inv<=0)continue;
   uint key=asuint(inv),pix=((uint(y)-origin.y)*16u+uint(x)-origin.x)*options.x+sampleIdx;
   if(!ownerPhase)InterlockedMax(tileDepth[pix],key);
   else if(tileDepth[pix]==key)InterlockedMax(tileOwner[pix],p.id+1u);
  }
 }
}
void tileShared(uint3 group,uint lane,bool useShared){
 uint tile=group.y*extra.y+group.x,n=tileCounts[tile],samples=options.x;
 uint2 origin=group.xy*16u;
 // Overflowing tiles leave zero for a separate, exact repair dispatch.
 if(!useShared||((options.y==3u||options.y==8u)&&n>options.z))n=0u;
 // FXC requires each synchronization to be unconditional, including hybrid
 // sparse tiles. Only the work is masked; every lane reaches each barrier.
 if(useShared)for(uint i=lane;i<256u*samples;i+=64u){tileDepth[i]=0;tileOwner[i]=0;}
 GroupMemoryBarrierWithGroupSync();
 for(uint j=lane;j<n;j+=64u)tileRaster(projected[tileLists[tile*options.z+j]],origin,false);
 GroupMemoryBarrierWithGroupSync();
 for(uint j=lane;j<n;j+=64u)tileRaster(projected[tileLists[tile*options.z+j]],origin,true);
 GroupMemoryBarrierWithGroupSync();
 if(useShared)for(uint i=lane;i<256u*samples;i+=64u){
  uint pix=pow2Quotient(i,samples);uint2 xy=origin+uint2(pix%16u,pix/16u);
  if(all(xy<dims.xy)){uint dest=(xy.y*dims.x+xy.x)*samples+pow2Remainder(i,samples);depthKeys[dest]=tileDepth[i];owners[dest]=tileOwner[i];}
 }
}
[numthreads(64,1,1)]
void Tile(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){tileShared(group,lane,true);}
// Pixel/sample ownership: read the same tile bin in a coherent order.
// Each sample has exactly one writer, eliminating raster atomics and barriers.
// Dense tiles may be slower; explicit benchmark candidate, not auto-selected.
void tileOwned(uint3 group,uint lane){
 uint tile=group.y*extra.y+group.x,n=tileCounts[tile],samples=options.x;
 uint2 origin=group.xy*16u;
 if(n>options.z)n=0u; // existing exact repair pass handles overflowing tiles
 for(uint i=lane;i<256u*samples;i+=64u){
  uint pix=pow2Quotient(i,samples),sampleIdx=pow2Remainder(i,samples);
  uint2 xy=origin+uint2(pix&15u,pix>>4u);
  if(any(xy>=dims.xy))continue;
  float2 pt=float2(float(xy.x)+.5,float(xy.y)+.5)+sampleOffset(sampleIdx,samples);
  uint best=0u,owner=0u;
  [loop]for(uint j=0;j<n;++j){
   Projected p=projected[tileLists[tile*options.z+j]];
   float3 a=p.a,b=p.b,c=p.c;
   // Pixel-owned path: reject unrelated triangle bounds before edge setup.
   int4 box;if(!bounds(a,b,c,box)||any(int2(xy)<box.xy)||any(int2(xy)>box.zw))continue;
   float3 e0=edgeEq(b.xy,c.xy),e1=edgeEq(c.xy,a.xy),e2=edgeEq(a.xy,b.xy);
   float area=eval(e0,a.xy);if(!isfinite(area)||abs(area)<1e-7)continue;
   if(area<0){e0=-e0;e1=-e1;e2=-e2;area=-area;}
   float w0=eval(e0,pt),w1=eval(e1,pt),w2=eval(e2,pt);
   if(!insideEdge(e0,w0)||!insideEdge(e1,w1)||!insideEdge(e2,w2))continue;
   float inv=((w0*a.z+w1*b.z)+w2*c.z)/area;
   if(!isfinite(inv)||inv<=0)continue;
   uint key=asuint(inv),id=p.id+1u;
   if(key>best){best=key;owner=id;}else if(key==best)owner=max(owner,id);
  }
  uint dest=(xy.y*dims.x+xy.x)*samples+sampleIdx;
  depthKeys[dest]=best;owners[dest]=owner;
 }
}
[numthreads(64,1,1)]
void TileOwned(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){tileOwned(group,lane);}
// Dedicated hybrid entry keeps the original pixel-owned path barrier-free.
// A single dispatch, three unconditional barriers per group; sparse tiles do
// not initialize/read shared memory. Overflow tiles still route to repair.
[numthreads(64,1,1)]
void TileHybrid(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint n=tileCounts[group.y*extra.y+group.x];
 bool dense=n>8u&&n<=options.z;
 tileShared(group,lane,dense);
 if(!dense)tileOwned(group,lane);
}
)G011";
// GENESIS015: setup computed once, reused in depth and owner replay.
// The record stores exact IEEE floats and original owner ID; no depth approximation.
inline const char* preparedHlsl=R"G015(
struct Prepared {float3 e0;float3 e1;float3 e2;float3 z;float area;int4 box;uint id;uint scan;};
StructuredBuffer<uint2> workBlocks : register(t2);
RWStructuredBuffer<Prepared> setupRecords : register(u2);
RWBuffer<uint> status : register(u5);
cbuffer More : register(b1){uint4 extra;};
bool bounds(float3 a,float3 b,float3 c,out int4 box){
 float3 e=edgeEq(b.xy,c.xy);float area=eval(e,a.xy);
 float2 mn=min(a.xy,min(b.xy,c.xy)),mx=max(a.xy,max(b.xy,c.xy));
 float margin=options.x>1u?.9375:.5,low=1.-margin;
 box=0;
 if(!isfinite(area)||abs(area)<1e-7||!all(isfinite(mn))||!all(isfinite(mx))||mx.x<low||mx.y<low||mn.x>dims.x-low||mn.y>dims.y-low)return false;
 box=int4(int(clamp(ceil(mn.x-margin),0.,float(dims.x-1))),int(clamp(ceil(mn.y-margin),0.,float(dims.y-1))),
 int(clamp(floor(mx.x-low),0.,float(dims.x-1))),int(clamp(floor(mx.y-low),0.,float(dims.y-1))));
 return box.x<=box.z&&box.y<=box.w;
}

void emitPrepared(float3 a,float3 b,float3 c,uint id){
 int4 box;if(!bounds(a,b,c,box))return;
 Prepared p;
 p.e0=edgeEq(b.xy,c.xy);p.e1=edgeEq(c.xy,a.xy);p.e2=edgeEq(a.xy,b.xy);
 p.area=eval(p.e0,a.xy);
 if(!isfinite(p.area)||abs(p.area)<1e-7)return;
 if(p.area<0){p.e0=-p.e0;p.e1=-p.e1;p.e2=-p.e2;p.area=-p.area;}
 p.z=float3(a.z,b.z,c.z);p.box=box;p.id=id;
 p.scan=((box.z-box.x+1)*(box.w-box.y+1)>64)?1u:0u;
 // Optional split into disjoint row bands. One reservation for the whole triangle.
 uint height=uint(box.w-box.y+1),band=max(16u,config.w),n=options.y==5u?(height+band-1u)/band:1u;
 uint pos;InterlockedAdd(status[0],n,pos);
 if(pos>=options.w||n>options.w-pos){InterlockedOr(status[1],1u);return;}
 [loop]for(uint j=0;j<n;++j){
  if(options.y==5u){p.box.y=box.y+int(j*band);p.box.w=min(box.w,p.box.y+int(band)-1);}
  setupRecords[pos+j]=p;
 }
}
[numthreads(64,1,1)]
void BuildPrepared(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint g=group.x+group.y*32768u;if(g>=extra.x)return;
 uint2 block=workBlocks[g];if(lane>=block.y)return;
 uint id=block.x+lane;if(id>=dims.z)return;
 float3 a=viewPoint(id*3),b=viewPoint(id*3+1),c=viewPoint(id*3+2);
 if(!all(isfinite(a))||!all(isfinite(b))||!all(isfinite(c)))return;
 float mn=min(a.z,min(b.z,c.z)),mx=max(a.z,max(b.z,c.z));
 if(mx<projection.z||mn>projection.w)return;
 if(mn>=projection.z&&mx<=projection.w){emitPrepared(screen(a),screen(b),screen(c),id);return;}
 float3 p[6],q[6],r[6];[unroll]for(uint i=0;i<6;++i)p[i]=0;
 p[0]=a;p[1]=b;p[2]=c;
 uint n=clipZ(p,3,projection.z,true,q);if(n<3)return;
 n=clipZ(q,n,projection.w,false,r);if(n<3)return;
 float3 first=screen(r[0]);[loop]for(uint k=1;k+1<n;++k)emitPrepared(first,screen(r[k]),screen(r[k+1]),id);
}

void replay(Prepared p,uint local){
 float3 e0=p.e0,e1=p.e1,e2=p.e2;
 float area=p.area;uint id=p.id,samples=options.x;
 int x0=p.box.x,y0=p.box.y,x1=p.box.z,y1=p.box.w;
 bool useScan=p.scan!=0u;
 bool depthPass=config.z==0u;
 // GEN017: reject empty lane ranges before sample replay (ZGPU006 candidate).
 if(x0>x1 || y0+int(local)>y1)return;
 [loop] for(int y=y0+int(local);y<=y1;y+=int(config.w)){
  int lo=x0,hi=x1;float sy=float(y)+.5;
  uint rowBase=uint(y)*dims.x*samples;
  // Work per sample line: the Scanline bounds must include actual sample Y/X.
  [loop] for(uint sampleIdx=0;sampleIdx<samples;++sampleIdx){
   float2 offset=sampleOffset(sampleIdx,samples);lo=x0;hi=x1;
   if(useScan){
    // Shift edge intercept for sample X; retain conservative margin.
    float3 f0=e0,f1=e1,f2=e2;
    f0.z+=e0.x*offset.x;f1.z+=e1.x*offset.x;f2.z+=e2.x*offset.x;
    constrain(f0,sy+offset.y,lo,hi);constrain(f1,sy+offset.y,lo,hi);constrain(f2,sy+offset.y,lo,hi);
   }
   [loop] for(int x=lo;x<=hi;++x){
    float2 pt=float2(float(x)+.5,sy)+offset;
    float w0=eval(e0,pt),w1=eval(e1,pt),w2=eval(e2,pt);
    if(!insideEdge(e0,w0)||!insideEdge(e1,w1)||!insideEdge(e2,w2))continue;
    float inv=((w0*p.z.x+w1*p.z.y)+w2*p.z.z)/area;
    if(!isfinite(inv)||inv<=0)continue;
    uint key=asuint(inv),pix=rowBase+uint(x)*samples+sampleIdx;
    if(depthPass)InterlockedMax(depthKeys[pix],key);
    // Depth is immutable in the owner dispatch. No atomic is needed for
    // a nonmatching depth; keep the exact original triangle tie rule.
    else if(depthKeys[pix]==key)InterlockedMax(owners[pix],id+1);
   }
  }
 }
}
[numthreads(64,1,1)]
void ReplayPrepared(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint lanes=config.w,local=pow2Remainder(lane,lanes);
 uint id=(group.x+group.y*32768u)*pow2Quotient(64u,lanes)+pow2Quotient(lane,lanes);
 if(id>=min(status[0],options.w))return;
 replay(setupRecords[id],local);
}
)G015";
struct ProfileMarkers{
 ID3D11Query* q[5]{};
 void mark(ID3D11DeviceContext* c,unsigned i)const{if(q[i])c->End(q[i]);}
};
class Optimized {
 ComPtr<ID3D11Device> device_;
 ComPtr<ID3D11ComputeShader> build_,finish_,compact_,preparedBuild_,preparedReplay_,adaptiveBuild_,adaptiveFinish_,compactSmall_,compactLarge_,tile_,tileOwned_,tileHybrid_,tilePrepared_,tilePruned_,fast_,culled_,group_,repair_;
 ComPtr<ID3D11Buffer> extra_,blocks_,records_,counts_,lists_,status_,args_;
 ComPtr<ID3D11ShaderResourceView> blockView_;
 ComPtr<ID3D11UnorderedAccessView> recordUav_,countUav_,listUav_,statusUav_,argsUav_;
 uint32_t blockCap_=0,recordCap_=0,recordStride_=0,tileCap_=0,listCap_=0;
 static bool makeUav(ID3D11Device* d,uint32_t count,uint32_t stride,bool structured,ComPtr<ID3D11Buffer>& b,ComPtr<ID3D11UnorderedAccessView>& u){
  b.Reset();u.Reset();D3D11_BUFFER_DESC desc{};desc.ByteWidth=count*stride;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
  if(structured){desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.StructureByteStride=stride;}
  if(FAILED(d->CreateBuffer(&desc,nullptr,&b)))return false;
  D3D11_UNORDERED_ACCESS_VIEW_DESC view{};view.Format=structured?DXGI_FORMAT_UNKNOWN:DXGI_FORMAT_R32_UINT;view.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;view.Buffer.NumElements=count;
  return SUCCEEDED(d->CreateUnorderedAccessView(b.Get(),&view,&u));
 }
 bool ensure(ID3D11Device* d,uint32_t blocks,uint32_t records,uint32_t stride,uint32_t tiles,uint32_t lists,std::wstring& error){
  if(device_.Get()!=d){*this=Optimized{};device_=d;}
  if(!build_||!finish_||!compact_||!preparedBuild_||!preparedReplay_||!adaptiveBuild_||!adaptiveFinish_||!compactSmall_||!compactLarge_||!tile_||!tileOwned_||!tileHybrid_||!tilePrepared_||!fast_||!culled_||!group_||!repair_||!extra_||!statusUav_||!argsUav_){
   build_.Reset();finish_.Reset();compact_.Reset();preparedBuild_.Reset();preparedReplay_.Reset();adaptiveBuild_.Reset();adaptiveFinish_.Reset();compactSmall_.Reset();compactLarge_.Reset();tile_.Reset();tileOwned_.Reset();tileHybrid_.Reset();tilePrepared_.Reset();tilePruned_.Reset();fast_.Reset();culled_.Reset();group_.Reset();repair_.Reset();extra_.Reset();status_.Reset();statusUav_.Reset();args_.Reset();argsUav_.Reset();
   std::string source=costProfilePrefix()+visibilityHlsl+optimizedHlslPart1+optimizedHlslPart2+m3d::genesis017::tilePreparedHlsl;
   const std::string preparedSource=costProfilePrefix()+visibilityHlsl+preparedHlsl;
   std::string repairSource=source;
   const std::string decl="RWBuffer<uint> owners : register(u1);";
   const auto at=repairSource.find(decl);
   const std::string tileDecl="RWBuffer<uint> tileCounts : register(u3);";
   const auto td=repairSource.find(tileDecl);
   if(at==std::string::npos||td==std::string::npos){error=L"GENESIS012 repair source layout";return false;}
   repairSource.erase(td,tileDecl.size());
   repairSource.insert(at+decl.size(),"\n"+tileDecl);
   const std::string loop="   [loop] for(int x=lo;x<=hi;++x){";
   const auto lp=repairSource.find(loop);
   if(lp==std::string::npos){error=L"GENESIS012 repair loop layout";return false;}
   repairSource.insert(lp+loop.size(),"\n    if(tileCounts[(uint(y)/16u)*((dims.x+15u)/16u)+uint(x)/16u]<=options.z)continue;");
   auto compile=[&](const char* entry,ComPtr<ID3D11ComputeShader>& shader,bool repair=false){
    const auto& src=repair?repairSource:((std::strcmp(entry,"BuildPrepared")==0||std::strcmp(entry,"ReplayPrepared")==0)?preparedSource:source);
    ComPtr<ID3DBlob> code,diag;HRESULT hr=D3DCompile(src.data(),src.size(),"GENESIS012",nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&diag);
    if(FAILED(hr)){if(diag)std::fprintf(stderr,"%s\n",(const char*)diag->GetBufferPointer());return false;}
    return SUCCEEDED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader));
   };
   if(!compile("Build",build_)||!compile("Finish",finish_)||!compile("Compact",compact_)||!compile("BuildPrepared",preparedBuild_)||!compile("ReplayPrepared",preparedReplay_)||!compile("BuildAdaptive",adaptiveBuild_)||!compile("FinishAdaptive",adaptiveFinish_)||!compile("CompactSmall",compactSmall_)||!compile("CompactLarge",compactLarge_)||!compile("Tile",tile_)||!compile("TileOwned",tileOwned_)||!compile("TileHybrid",tileHybrid_)||!compile("TileHybridPrepared",tilePrepared_)||!compile("Fast",fast_)||!compile("Culled",culled_)||!compile("BuildGroup",group_)||!compile("Compact",repair_,true)){error=L"GENESIS011 shader creation failed";return false;}
   D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof(Extra);cb.Usage=D3D11_USAGE_DEFAULT;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
   if(FAILED(d->CreateBuffer(&cb,nullptr,&extra_))||!makeUav(d,4,4,false,status_,statusUav_)){error=L"GENESIS011 status allocation failed";return false;}
   D3D11_BUFFER_DESC ad{};ad.ByteWidth=36;ad.Usage=D3D11_USAGE_DEFAULT;ad.BindFlags=D3D11_BIND_UNORDERED_ACCESS;ad.MiscFlags=D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS|D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
   D3D11_UNORDERED_ACCESS_VIEW_DESC av{};av.Format=DXGI_FORMAT_R32_TYPELESS;av.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;av.Buffer.NumElements=9;av.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
   if(FAILED(d->CreateBuffer(&ad,nullptr,&args_))||FAILED(d->CreateUnorderedAccessView(args_.Get(),&av,&argsUav_))){error=L"GENESIS011 indirect args allocation failed";return false;}
  }
  if(blockCap_<blocks||!blockView_){
   blockCap_=0;blocks_.Reset();blockView_.Reset();D3D11_BUFFER_DESC b{};b.ByteWidth=(std::max)(blocks,1u)*8u;b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=8;
   D3D11_SHADER_RESOURCE_VIEW_DESC view{};view.Format=DXGI_FORMAT_UNKNOWN;view.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;view.Buffer.NumElements=(std::max)(blocks,1u);
   if(FAILED(d->CreateBuffer(&b,nullptr,&blocks_))||FAILED(d->CreateShaderResourceView(blocks_.Get(),&view,&blockView_))){error=L"GENESIS011 work catalogue failed";return false;}
   blockCap_=(std::max)(blocks,1u);
  }
  if(recordCap_!=records||recordStride_!=stride||!recordUav_){if(!makeUav(d,records,stride,true,records_,recordUav_)){error=L"GENESIS011 projection allocation failed";return false;}recordCap_=records;recordStride_=stride;}
  if(tileCap_!=tiles||!countUav_){if(!makeUav(d,tiles,4,false,counts_,countUav_)){error=L"GENESIS011 tile allocation failed";return false;}tileCap_=tiles;}
  if(listCap_!=lists||!listUav_){if(!makeUav(d,lists,4,false,lists_,listUav_)){error=L"GENESIS011 tile-list allocation failed";return false;}listCap_=lists;}
  return true;
 }
 bool ensurePruned(ID3D11Device* d,std::wstring& error){
  if(tilePruned_)return true;
  const std::string source=costProfilePrefix()+visibilityHlsl+optimizedHlslPart1+
    optimizedHlslPart2+m3d::genesis019::tilePrunedHlsl;
  ComPtr<ID3DBlob> code,diag;
  const HRESULT hr=D3DCompile(source.data(),source.size(),"GENESIS019",nullptr,nullptr,
    "TileHybridPruned","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&diag);
  if(FAILED(hr)){
   if(diag)std::fprintf(stderr,"%s\n",(const char*)diag->GetBufferPointer());
   error=L"GENESIS019 visibility shader compilation failed";return false;
  }
  if(FAILED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&tilePruned_))){
   error=L"GENESIS019 visibility shader creation failed";return false;
  }
  return true;
 }
 public:
 ID3D11Buffer* statusBuffer()const{return status_.Get();}
 bool run(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11ShaderResourceView* vertices,ID3D11ShaderResourceView* indices,Params p,
  ID3D11Buffer* cb,ID3D11ComputeShader* fallback,ID3D11UnorderedAccessView* depth,ID3D11UnorderedAccessView* owner,
  const std::vector<WorkBlock>& blocks,std::wstring& error,const ProfileMarkers* profile=nullptr){
  const uint32_t mode=p.config[1];const uint32_t tx=(p.dims[0]+15)/16,ty=(p.dims[1]+15)/16,tiles=tx*ty;
  // Persistent bounded pools; never reserve a record for every scene triangle.
  uint32_t records=(mode==6u||mode==7u)?1u:(std::max)(1u,(std::min)(p.dims[2]*2u,1048576u));
  const bool tiled=mode==5u||mode==9u||mode==11u||mode==28u||mode==29u||mode==30u,adaptive=adaptiveMode(mode),prepared=preparedMode(mode);
  uint32_t cap=tiled?(std::max)(1u,(std::min)(4096u,8388608u/tiles)):1u;
  // Explicit tiny-pool regression injection; never used by the normal bench.
  if(p.options[2])cap=(std::min)(cap,p.options[2]);
  if(p.options[3])records=(std::min)(records,p.options[3]);
  if(!ensure(d,uint32_t(blocks.size()),records,prepared?76u:40u,tiled?tiles:adaptive?2u:1u,tiled?tiles*cap:1u,error))return false;
  if(mode==30u&&!ensurePruned(d,error))return false;
  if(!blocks.empty()){D3D11_BOX box{0,0,0,UINT(blocks.size()*8u),1,1};c->UpdateSubresource(blocks_.Get(),0,&box,blocks.data(),0,0);}
  const unsigned fallbackLanes=p.config[3];const unsigned per=64/fallbackLanes;
  Extra e{uint32_t(blocks.size()),tx,ty,(p.dims[2]+per-1)/per};
  const unsigned lanes=(mode>=7u)?fallbackLanes:1u;
  p.options[1]=bandMode(mode)?5u:adaptive8Mode(mode)?4u:adaptiveSmallLanes(mode)==2u?6u:adaptiveSmallLanes(mode)==4u?7u:(mode==28u||mode==29u||mode==30u)?8u:(mode==9u||mode==11u)?3u:mode==5u?2u:1u;p.options[2]=cap;p.options[3]=records;p.config[1]=3u;p.config[3]=lanes;p.config[2]=0u;
  c->UpdateSubresource(extra_.Get(),0,nullptr,&e,0,0);c->UpdateSubresource(cb,0,nullptr,&p,0,0);
  UINT zero[4]{};c->ClearUnorderedAccessViewUint(statusUav_.Get(),zero);c->ClearUnorderedAccessViewUint(countUav_.Get(),zero);
  ID3D11Buffer* cbs[]={cb,extra_.Get()};ID3D11ShaderResourceView* srvs[]={vertices,indices,blockView_.Get()};
  ID3D11UnorderedAccessView* views[]={depth,owner,recordUav_.Get(),countUav_.Get(),listUav_.Get(),statusUav_.Get(),argsUav_.Get()};
  ID3D11UnorderedAccessView* none[7]{};
  auto bind=[&](ID3D11ComputeShader* shader,bool argWrite){c->CSSetShader(shader,nullptr,0);c->CSSetUnorderedAccessViews(0,argWrite?7u:6u,views,nullptr);};
  auto unbind=[&](){c->CSSetUnorderedAccessViews(0,7,none,nullptr);};
  c->CSSetConstantBuffers(0,2,cbs);c->CSSetShaderResources(0,3,srvs);
  if(mode==6u||mode==7u){
   const UINT groups=e.groups*(mode==7u?lanes:1u);
   if(groups)for(UINT phase=0;phase<2;++phase){
    p.config[2]=phase;c->UpdateSubresource(cb,0,nullptr,&p,0,0);
    c->CSSetShader(mode==7u?culled_.Get():fast_.Get(),nullptr,0);c->CSSetUnorderedAccessViews(0,2,views,nullptr);
    c->Dispatch((std::min)(groups,32768u),(groups+32767u)/32768u,1);unbind();
   }
   ID3D11ShaderResourceView* ns[3]{};ID3D11Buffer* nc[2]{};c->CSSetShaderResources(0,3,ns);c->CSSetConstantBuffers(0,2,nc);c->CSSetShader(nullptr,nullptr,0);
   return true;
  }
  if(profile)profile->mark(c,0);
  if(e.groups){bind(prepared?preparedBuild_.Get():adaptive?adaptiveBuild_.Get():(mode==10u||mode==28u||mode==29u||mode==30u)?group_.Get():build_.Get(),false);c->Dispatch((std::min)(e.groups,32768u),(e.groups+32767u)/32768u,1);unbind();}
  if(profile)profile->mark(c,1);
  bind(adaptive?adaptiveFinish_.Get():finish_.Get(),true);c->Dispatch(1,1,1);unbind();
  if(profile)profile->mark(c,2);
  if(tiled){bind(mode==30u?tilePruned_.Get():mode==29u?tilePrepared_.Get():mode==28u?tileHybrid_.Get():mode==11u?tileOwned_.Get():tile_.Get(),false);c->DispatchIndirect(args_.Get(),24);unbind();}
  for(UINT phase=0;phase<2;++phase){
   p.config[2]=phase;
   if(adaptive){
    // Both queues must complete the depth pass before either owner pass.
    p.config[3]=(std::min)(adaptiveSmallLanes(mode),lanes);c->UpdateSubresource(cb,0,nullptr,&p,0,0);
    bind(compactSmall_.Get(),false);c->DispatchIndirect(args_.Get(),0);unbind();
    p.config[3]=lanes;c->UpdateSubresource(cb,0,nullptr,&p,0,0);
    bind(compactLarge_.Get(),false);c->DispatchIndirect(args_.Get(),24);unbind();
   }else{
    p.config[3]=lanes;c->UpdateSubresource(cb,0,nullptr,&p,0,0);
    bind(prepared?preparedReplay_.Get():(mode==9u||mode==11u||mode==28u||mode==29u||mode==30u)?repair_.Get():compact_.Get(),false);c->DispatchIndirect(args_.Get(),0);unbind();
   }
   if(profile)profile->mark(c,3u+phase);
  }
  for(UINT phase=0;phase<2;++phase){
   p.config[2]=phase;p.config[3]=fallbackLanes;c->UpdateSubresource(cb,0,nullptr,&p,0,0);
   c->CSSetShader(fallback,nullptr,0);c->CSSetUnorderedAccessViews(0,2,views,nullptr);c->DispatchIndirect(args_.Get(),12);unbind();
  }
  ID3D11ShaderResourceView* ns[3]{};ID3D11Buffer* nc[2]{};c->CSSetShaderResources(0,3,ns);c->CSSetConstantBuffers(0,2,nc);c->CSSetShader(nullptr,nullptr,0);
  return true;
 }
};

// Build exactly once per immutable input pair. Cache only XYZ in original
// primitive/corner order; shading continues reading the original attributes.
class DirectPositions {
 ComPtr<ID3D11ShaderResourceView> source_,index_,view_;
 ComPtr<ID3D11Buffer> buffer_,constants_;
 ComPtr<ID3D11ComputeShader> shader_;
 uint32_t count_=0,stride_=0;
 static bool immutable(ID3D11ShaderResourceView* srv){
  if(!srv)return true;
  ComPtr<ID3D11Resource> res;srv->GetResource(&res);ComPtr<ID3D11Buffer> b;
  if(!res||FAILED(res.As(&b)))return false;
  D3D11_BUFFER_DESC desc{};b->GetDesc(&desc);return desc.Usage==D3D11_USAGE_IMMUTABLE;
 }
public:
 void clear(){source_.Reset();index_.Reset();view_.Reset();buffer_.Reset();count_=stride_=0;}
 ID3D11ShaderResourceView* view()const{return view_.Get();}
 bool prepare(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11ShaderResourceView* src,ID3D11ShaderResourceView* index,Params p,std::wstring& error){
  const uint32_t count=p.dims[2]*3u,stride=p.dims[3];
  if(view_&&source_.Get()==src&&index_.Get()==index&&count_==count&&stride_==stride)return true;
  clear();
  if(!immutable(src)||!immutable(index)){error=L"GENESIS014 direct cache requires immutable inputs";return false;}
  if(!shader_){
   static const char code[]=R"HLSL(
ByteAddressBuffer sourcePositions:register(t0);
Buffer<uint> sourceIndices:register(t1);
RWByteAddressBuffer directPositions:register(u0);
cbuffer CopyParams:register(b0){uint4 info;};
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint i=(group.x+group.y*32768u)*64u+lane;
 if(i>=info.x)return;
 uint vertex=info.z!=0u?sourceIndices[i]:i;
 directPositions.Store3(i*12u,sourcePositions.Load3(vertex*info.y));
}
)HLSL";
   ComPtr<ID3DBlob> blob,diag;
   auto hr=D3DCompile(code,sizeof(code)-1,"GENESIS014-direct",nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&diag);
   if(FAILED(hr)){if(diag)std::fprintf(stderr,"%s\n",(const char*)diag->GetBufferPointer());error=L"GENESIS014 direct copy shader failed";return false;}
   D3D11_BUFFER_DESC cb{};cb.Usage=D3D11_USAGE_DEFAULT;cb.ByteWidth=16;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
   if(FAILED(d->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&shader_))||FAILED(d->CreateBuffer(&cb,nullptr,&constants_))){shader_.Reset();constants_.Reset();error=L"GENESIS014 direct copy setup failed";return false;}
  }
  D3D11_BUFFER_DESC bd{};bd.ByteWidth=count*12u;bd.Usage=D3D11_USAGE_DEFAULT;
  bd.BindFlags=D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE;bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
  if(FAILED(d->CreateBuffer(&bd,nullptr,&buffer_))){error=L"GENESIS014 optional direct position allocation failed";return false;}
  D3D11_UNORDERED_ACCESS_VIEW_DESC uv{};uv.Format=DXGI_FORMAT_R32_TYPELESS;uv.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;uv.Buffer.NumElements=count*3u;uv.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
  D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R32_TYPELESS;sv.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;sv.BufferEx.NumElements=count*3u;sv.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
  ComPtr<ID3D11UnorderedAccessView> out;
  if(FAILED(d->CreateUnorderedAccessView(buffer_.Get(),&uv,&out))||FAILED(d->CreateShaderResourceView(buffer_.Get(),&sv,&view_))){
   clear();error=L"GENESIS014 direct position view failed";return false;
  }
  uint32_t info[4]={count,stride,index?1u:0u,0u};c->UpdateSubresource(constants_.Get(),0,nullptr,info,0,0);
  ID3D11ShaderResourceView* views[]={src,index};ID3D11UnorderedAccessView* u=out.Get();ID3D11Buffer* cb=constants_.Get();
  c->CSSetShader(shader_.Get(),nullptr,0);c->CSSetShaderResources(0,2,views);c->CSSetUnorderedAccessViews(0,1,&u,nullptr);c->CSSetConstantBuffers(0,1,&cb);
  const unsigned groups=(count+63u)/64u;c->Dispatch((std::min)(groups,32768u),(groups+32767u)/32768u,1);
  ID3D11ShaderResourceView* ns[2]{};u=nullptr;cb=nullptr;
  c->CSSetUnorderedAccessViews(0,1,&u,nullptr);c->CSSetShaderResources(0,2,ns);c->CSSetConstantBuffers(0,1,&cb);c->CSSetShader(nullptr,nullptr,0);
  source_=src;index_=index;count_=count;stride_=stride;
  std::fprintf(stderr,"GENESIS014_DIRECT_READY triangles=%u bytes=%u indexed=%u stride=%u\n",p.dims[2],bd.ByteWidth,index?1u:0u,stride);
  return true;
 }
};
class Visibility {
 ComPtr<ID3D11Device> device_;
 ComPtr<ID3D11ComputeShader> shader_;
 ComPtr<ID3D11Buffer> constants_,depth_,owner_;
 ComPtr<ID3D11UnorderedAccessView> depthUav_,ownerUav_;
 ComPtr<ID3D11ShaderResourceView> depthSrv_,ownerSrv_;
 uint32_t pixels_=0;
 bool logged_=false;
 Optimized optimized_;
 DirectPositions direct_;
 bool ensure(ID3D11Device* d,uint32_t pixels,std::wstring& error){
  if(device_.Get()!=d){*this=Visibility{};device_=d;}
  if(!shader_){
   ComPtr<ID3DBlob> code,diag;
   const auto source=costProfilePrefix()+visibilityHlsl;
   HRESULT hr=D3DCompile(source.data(),source.size(),"GENESIS013",nullptr,nullptr,"main","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&diag);
   if(FAILED(hr)){if(diag)std::fprintf(stderr,"%s\n",(const char*)diag->GetBufferPointer());error=L"GENESIS010 shader compilation failed";return false;}
   if(FAILED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader_))){error=L"GENESIS010 shader creation failed";return false;}
   D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(Params);b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
   if(FAILED(d->CreateBuffer(&b,nullptr,&constants_))){shader_.Reset();error=L"GENESIS010 constants failed";return false;}
  }
  if(pixels_==pixels&&depthUav_&&ownerUav_&&depthSrv_&&ownerSrv_)return true;
  pixels_=0;depthUav_.Reset();ownerUav_.Reset();depthSrv_.Reset();ownerSrv_.Reset();depth_.Reset();owner_.Reset();
  D3D11_BUFFER_DESC b{};b.ByteWidth=pixels*4;b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE;
  D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.Format=DXGI_FORMAT_R32_UINT;u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=pixels;
  if(FAILED(d->CreateBuffer(&b,nullptr,&depth_))||FAILED(d->CreateBuffer(&b,nullptr,&owner_))||
    FAILED(d->CreateUnorderedAccessView(depth_.Get(),&u,&depthUav_))||FAILED(d->CreateUnorderedAccessView(owner_.Get(),&u,&ownerUav_))){error=L"GENESIS010 visibility buffer allocation failed";return false;}
  D3D11_SHADER_RESOURCE_VIEW_DESC sv{};sv.Format=DXGI_FORMAT_R32_UINT;sv.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;sv.Buffer.NumElements=pixels;
  if(FAILED(d->CreateShaderResourceView(depth_.Get(),&sv,&depthSrv_))||FAILED(d->CreateShaderResourceView(owner_.Get(),&sv,&ownerSrv_))){error=L"GENESIS010 visibility SRV failed";return false;}
  pixels_=pixels;return true;
 }
public:
 void invalidateGeometry(){direct_.clear();}
 ID3D11Buffer* statusBuffer()const{return optimized_.statusBuffer();}
 ID3D11ShaderResourceView* depthView()const{return depthSrv_.Get();}
 ID3D11ShaderResourceView* ownerView()const{return ownerSrv_.Get();}
 bool read(ID3D11DeviceContext* c,std::vector<uint32_t>& depth,std::vector<uint32_t>& owner){
  if(!pixels_||!device_||!depth_||!owner_)return false;
  D3D11_BUFFER_DESC b{};b.ByteWidth=pixels_*4;b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> stage;if(FAILED(device_->CreateBuffer(&b,nullptr,&stage)))return false;
  auto get=[&](ID3D11Buffer* src,std::vector<uint32_t>& out){
   out.resize(pixels_);c->CopyResource(stage.Get(),src);D3D11_MAPPED_SUBRESOURCE m{};
   if(FAILED(c->Map(stage.Get(),0,D3D11_MAP_READ,0,&m)))return false;
   std::memcpy(out.data(),m.pData,pixels_*4);c->Unmap(stage.Get(),0);return true;
  };return get(depth_.Get(),depth)&&get(owner_.Get(),owner);
 }
 bool run(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11ShaderResourceView* vertices,ID3D11ShaderResourceView* indices,Params p,std::wstring& error,bool capture=false,const std::vector<WorkBlock>* blocks=nullptr,const ProfileMarkers* profile=nullptr){
  uint64_t pixels=uint64_t(p.dims[0])*p.dims[1]*p.options[0];
  if(!d||!c||!vertices||!p.dims[0]||!p.dims[1]||pixels>32ull*1024*1024||(p.options[0]!=1&&p.options[0]!=2&&p.options[0]!=4&&p.options[0]!=8)||!p.dims[2]||p.dims[2]>4000000||
    (p.dims[3]!=12&&p.dims[3]!=36)||p.config[0]!=(indices?1u:0u)||p.config[1]<1||p.config[1]>30||(p.config[1]>=4&&!blocks)||
    !p.config[3]||p.config[3]>64||(p.config[3]&(p.config[3]-1))){error=L"GENESIS010 invalid geometry/viewport";return false;}
  if(!ensure(d,uint32_t(pixels),error))return false;
  if(directMode(p.config[1])){
   if(indices||p.dims[3]!=12u){
    if(!direct_.prepare(d,c,vertices,indices,p,error))return false;
    vertices=direct_.view();indices=nullptr;p.config[0]=0u;p.dims[3]=12u;
   }else direct_.clear();
  }else direct_.clear();
  UINT zero[4]{},empty[4]={0xffffffffu,0xffffffffu,0xffffffffu,0xffffffffu};
  c->ClearUnorderedAccessViewUint(depthUav_.Get(),zero);c->ClearUnorderedAccessViewUint(ownerUav_.Get(),zero);
  if(p.config[1]>=4)return optimized_.run(d,c,vertices,indices,p,constants_.Get(),shader_.Get(),depthUav_.Get(),ownerUav_.Get(),*blocks,error,profile);
  ID3D11ShaderResourceView* srv[]={vertices,indices};ID3D11UnorderedAccessView* uav[]={depthUav_.Get(),ownerUav_.Get()};auto cb=constants_.Get();
  c->CSSetShader(shader_.Get(),nullptr,0);c->CSSetConstantBuffers(0,1,&cb);c->CSSetShaderResources(0,2,srv);
  UINT per=64/p.config[3],groups=(p.dims[2]+per-1)/per;
  for(UINT phase=0;phase<2;++phase){
   p.config[2]=phase;c->UpdateSubresource(constants_.Get(),0,nullptr,&p,0,0);
   c->CSSetUnorderedAccessViews(0,2,uav,nullptr);c->Dispatch((std::min)(groups,32768u),(groups+32767)/32768,1);
   ID3D11UnorderedAccessView* none[2]{};c->CSSetUnorderedAccessViews(0,2,none,nullptr);
  }
  ID3D11ShaderResourceView* ns[2]{};c->CSSetShaderResources(0,2,ns);c->CSSetShader(nullptr,nullptr,0);
  ID3D11Buffer* nc=nullptr;c->CSSetConstantBuffers(0,1,&nc);
  if(capture&&!logged_){
   std::vector<uint32_t> dep,ids;if(!read(c,dep,ids)){error=L"GENESIS010 capture failed";return false;}
   uint64_t hash=14695981039346656037ull,visible=0,invalid=0;
   for(size_t i=0;i<dep.size();++i){hash=(hash^dep[i])*1099511628211ull;hash=(hash^ids[i])*1099511628211ull;visible+=ids[i]!=0u;invalid+=(dep[i]!=0)!=(ids[i]!=0u);}
   if(invalid){error=L"GENESIS010 depth/owner mismatch";return false;}
   const char* path=std::getenv("CSE_WARP_GENESIS010_DUMP");
   if(path&&*path){std::ofstream file(std::string(path)+".ppm",std::ios::binary);file<<"P6\n"<<p.dims[0]<<" "<<p.dims[1]<<"\n255\n";
    for(uint32_t id:ids){uint32_t color=id*2654435761u;char rgb[3]={char(color>>16),char(color>>8),char(color)};if(id==0u)rgb[0]=rgb[1]=rgb[2]=0;file.write(rgb,3);}if(!file){error=L"GENESIS010 dump write failed";return false;}}
   std::fprintf(stderr,"GENESIS010_ACTIVE mode=%u lanes=%u triangles=%u width=%u height=%u visible=%llu hash=%016llx\n",p.config[1],p.config[3],p.dims[2],p.dims[0],p.dims[1],(unsigned long long)visible,(unsigned long long)hash);std::fflush(stderr);logged_=true;
  }
  return true;
 }
};
struct alignas(16) ComposeParams {uint32_t width,height,samples,vertices;uint32_t indexed,split,triangles,pad;};
static_assert(sizeof(ComposeParams)==32,"GENESIS010 compose constants");
inline std::string shadeSource(){
 using namespace m3d::dx11::shaders::raster;
 std::string s;
 const char* disableShaderOpt=std::getenv("M3D_V17_DISABLE_SHADER_OPT");
 const char* disableLightCull=std::getenv("M3D_V17_DISABLE_LIGHT_AABB_CULL");
 const char* lightCullEnv=std::getenv("M3D_V17_EXPERIMENT_LIGHT_AABB_CULL");
 if(!disableShaderOpt||std::strcmp(disableShaderOpt,"1")!=0)s+="#define M3D_V17_OPTIMIZE_PIXELS 1\n";
 if((!disableLightCull||std::strcmp(disableLightCull,"1")!=0)&&(!lightCullEnv||std::strcmp(lightCullEnv,"0")!=0))s+="#define M3D_V17_LIGHT_AABB_CULL 1\n";
 const char* mode=std::getenv("CSE_WARP_LT2_SHADER_002");
 if(mode&&(std::strcmp(mode,"1")==0||std::strcmp(mode,"3")==0))s+="#define CSE_LT2_TEXTURE_002 1\n";
 if(mode&&(std::strcmp(mode,"2")==0||std::strcmp(mode,"3")==0))s+="#define CSE_LT2_LIGHT_002 1\n";
 const char* m=std::getenv("CSE_WARP_LT25_MAIN_012");if(m&&std::strcmp(m,"1")==0)s+="#define CSE_LT25_MAIN_012 1\n";
 const char* g=std::getenv("CSE_WARP_LT25_PCF_013");if(g&&std::strcmp(g,"1")==0)s+="#define CSE_LT25_PCF_013 1\n";
 s+=std::string(kShader)+kShadow005Continuation+kEscargotGpuShader+kShaderAfterEscargot+kShaderPart2;
 // Same material, shadow, local-light, LT radiance and display functions.
 // Compute has no implicit derivatives and no pixel-stage discard.
 // Raster shading now lives in shadeMain. Preserve its complete material
 // evaluation while supplying explicit derivatives to the compute entry.
 const std::string signature="float4 shadeMain(VSOut i,bool hybridRoute,out float3 hdr,out float opticalUsed) {";
 const auto start=s.find(signature);
 const auto end=s.find("\nfloat4 PSMain(VSOut i):SV_TARGET",start);
 const std::string derivatives="    float2 artworkDdx=ddx(i.uv),artworkDdy=ddy(i.uv);\n    float3 dpdx=ddx(i.world),dpdy=ddy(i.world);";
 if(start==std::string::npos||end==std::string::npos||end<=start)return {};
 std::string shade=s.substr(start,end-start);
 const auto deriv=shade.find(derivatives);
 if(deriv==std::string::npos)return {};
 shade.replace(deriv,derivatives.size(),"");
 shade.replace(0,signature.size(),
     "float4 GenesisShade(VSOut i,float2 artworkDdx,float2 artworkDdy,float3 dpdx,float3 dpdy){\n"
     "    bool hybridRoute=false;float3 hdr=0;float opticalUsed=0;");
 s=s.substr(0,start)+shade;
 for(size_t p=0;(p=s.find("discard;",p))!=std::string::npos;)s.replace(p,8,"return;");
 return s+R"GENESIS(
Buffer<uint> genesisOwner : register(t41);
Buffer<uint> genesisDepth : register(t42);
ByteAddressBuffer genesisVertices : register(t43);
Buffer<uint> genesisIndices : register(t44);
RWTexture2D<float4> genesisOutput : register(u0);
cbuffer GenesisCompose : register(b1){uint4 gc;uint4 gg;}
struct GVertex{float3 world;float3 n;float2 uv;uint mat;uint primitive;uint receiver;};
GVertex gv(uint id){
 GVertex v=(GVertex)0;uint a=gg.y!=0u?gc.w*12u+id*20u:id*36u+12u;
 v.world=asfloat(genesisVertices.Load3(id*(gg.y!=0u?12u:36u)));
 uint bits=genesisVertices.Load(a);
 v.n=normalize(float3(bits&1023u,(bits>>10u)&1023u,(bits>>20u)&1023u)*(2.0/1023.0)-1.0);
 v.uv=asfloat(genesisVertices.Load2(a+4u));uint m=genesisVertices.Load(a+12u);
 v.mat=gg.y!=0u?m&255u:m;v.primitive=genesisVertices.Load(a+16u);v.receiver=gg.y!=0u?m>>8u:genesisVertices.Load(a+20u);return v;
}
float3 ray(float2 p){float2 ndc=p/float2(gc.xy)*2.-1.;return forward+right*(ndc.x*tanHalf)-up*(ndc.y*tanHalf/aspect);}
float3 pointAt(float2 p,float3 a,float3 n,float inv){
 float3 d=ray(p);float den=dot(n,d);float t=abs(den)>1e-12?dot(n,a-eye)/den:1./max(inv,1e-10);
 return eye+d*t;
}
float3 weights(float3 p,float3 a,float3 b,float3 c){
 float3 e=b-a,f=c-a,q=p-a;float aa=dot(e,e),ab=dot(e,f),bb=dot(f,f),den=aa*bb-ab*ab;
 if(abs(den)<1e-20)return float3(1,0,0);
 float v=(bb*dot(q,e)-ab*dot(q,f))/den,w=(aa*dot(q,f)-ab*dot(q,e))/den;return float3(1-v-w,v,w);
}
float2 texAt(float3 w,GVertex a,GVertex b,GVertex c){return a.uv*w.x+b.uv*w.y+c.uv*w.z;}
float3 shadeOwner(uint id,float inv,uint2 pixel){
 uint base=(id-1u)*3u;
 uint ia=gg.x!=0u?genesisIndices[base]:base,ib=gg.x!=0u?genesisIndices[base+1]:base+1,ic=gg.x!=0u?genesisIndices[base+2]:base+2;
 if(max(ia,max(ib,ic))>=gc.w)return skyColor;
 GVertex a=gv(ia),b=gv(ib),c=gv(ic);float3 plane=cross(b.world-a.world,c.world-a.world);
 float2 p=float2(pixel)+.5;float3 world=pointAt(p,a.world,plane,inv);
 float3 bary=weights(world,a.world,b.world,c.world);
 // Match the normal pixel-stage 2x2 quad derivatives, including helper pixels.
 float2 px=p,py=p;px.x=float(pixel.x&~1u)+.5;py.y=float(pixel.y&~1u)+.5;
 float3 x0=pointAt(px,a.world,plane,inv),x1=pointAt(px+float2(1,0),a.world,plane,inv);
 float3 y0=pointAt(py,a.world,plane,inv),y1=pointAt(py+float2(0,1),a.world,plane,inv);
 float2 dx=texAt(weights(x1,a.world,b.world,c.world),a,b,c)-texAt(weights(x0,a.world,b.world,c.world),a,b,c);
 float2 dy=texAt(weights(y1,a.world,b.world,c.world),a,b,c)-texAt(weights(y0,a.world,b.world,c.world),a,b,c);
 VSIn raw=(VSIn)0;raw.p=world;raw.n=a.n*bary.x+b.n*bary.y+c.n*bary.z;raw.uv=texAt(bary,a,b,c);raw.mat=a.mat;raw.primitiveId=a.primitive;raw.receiverId=a.receiver;
 VSOut i=VSMain(raw);i.p=float4(p,0,1);
 return GenesisShade(i,dx,dy,x1-x0,y1-y0).rgb;
}
float3 toSrgb(float3 c){c=saturate(c);return lerp(12.92*c,1.055*pow(c,1./2.4)-.055,step(.0031308,c));}
[numthreads(8,8,1)]
void GenesisComposeMain(uint3 dispatch:SV_DispatchThreadID){
 if(any(dispatch.xy>=gc.xy))return;
 uint pos=(dispatch.y*gc.x+dispatch.x)*gc.z;float3 sum=0,lastColor=0;uint last=0xffffffffu;
 [loop]for(uint s=0;s<gc.z;++s){
  uint id=genesisOwner[pos+s];float3 col=skyColor;
  if(id>0u&&id<=gg.z){
   if(id==last)col=lastColor;
   else {col=shadeOwner(id,asfloat(genesisDepth[pos+s]),dispatch.xy);last=id;lastColor=col;}
  }
  sum+=col;
 }
 genesisOutput[dispatch.xy]=float4(toSrgb(sum/float(gc.z)),1.0);
}
)GENESIS";
}
class Composer{
 ComPtr<ID3D11Device> device_;
 ComPtr<ID3D11ComputeShader> shader_;
 ComPtr<ID3D11Buffer> cb_;
 ComPtr<ID3D11Texture2D> texture_;
 ComPtr<ID3D11UnorderedAccessView> uav_;
 uint32_t w_=0,h_=0;
public:
 ID3D11Texture2D* texture()const{return texture_.Get();}
 bool run(ID3D11Device* d,ID3D11DeviceContext* c,const ComposeParams& p,ID3D11Buffer* frame,ID3D11ShaderResourceView* const* resources,ID3D11SamplerState* const* samplers,std::wstring& error){
  if(device_.Get()!=d){*this=Composer{};device_=d;}
  if(!shader_){
   const auto source=shadeSource();if(source.empty()){error=L"GENESIS010 shared shading source changed";return false;}
   ComPtr<ID3DBlob> code,diag;
   auto hr=D3DCompile(source.data(),source.size(),"GENESIS010Compose",nullptr,nullptr,"GenesisComposeMain","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&code,&diag);
   if(FAILED(hr)){if(diag)std::fprintf(stderr,"%s\n",(const char*)diag->GetBufferPointer());error=L"GENESIS010 lighting shader compilation failed";return false;}
   if(FAILED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shader_))){error=L"GENESIS010 lighting shader creation failed";return false;}
   D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(ComposeParams);b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
   if(FAILED(d->CreateBuffer(&b,nullptr,&cb_))){shader_.Reset();error=L"GENESIS010 compose constants failed";return false;}
  }
  if(w_!=p.width||h_!=p.height||!uav_){
   texture_.Reset();uav_.Reset();D3D11_TEXTURE2D_DESC t{};t.Width=p.width;t.Height=p.height;t.MipLevels=1;t.ArraySize=1;t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_DEFAULT;t.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
   if(FAILED(d->CreateTexture2D(&t,nullptr,&texture_))||FAILED(d->CreateUnorderedAccessView(texture_.Get(),nullptr,&uav_))){error=L"GENESIS010 compute output allocation failed";return false;}
   w_=p.width;h_=p.height;
  }
  c->UpdateSubresource(cb_.Get(),0,nullptr,&p,0,0);ID3D11Buffer* b[]={frame,cb_.Get()};auto u=uav_.Get();
  c->CSSetShader(shader_.Get(),nullptr,0);c->CSSetConstantBuffers(0,2,b);c->CSSetShaderResources(0,45,resources);c->CSSetSamplers(0,2,samplers);c->CSSetUnorderedAccessViews(0,1,&u,nullptr);
  c->Dispatch((p.width+7)/8,(p.height+7)/8,1);
  ID3D11UnorderedAccessView* nu=nullptr;ID3D11ShaderResourceView* ns[45]{};ID3D11Buffer* nb[2]{};
  c->CSSetUnorderedAccessViews(0,1,&nu,nullptr);c->CSSetShaderResources(0,45,ns);c->CSSetConstantBuffers(0,2,nb);c->CSSetShader(nullptr,nullptr,0);
  return true;
 }
};
} // namespace m3d::genesis010

