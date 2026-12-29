#pragma once
#include <cstdlib>
#include <cstring>
#include <string>
namespace m3d::lumatrace_detail {
// MSVC limits the length of a single string literal. Keep the HLSL bytes
// unchanged while assembling the source from separate literals.
inline constexpr char kComputeShaderPart1[] = R"HLSL(
// Exact integer coordinate mapping. For arbitrary divisors, compute quotient
// once and use subtraction; for powers of two, use shift/mask.
uint2 ltDivRem(uint x,uint d){
#ifdef GENESIS013_COST_PROFILE
 if((d&(d-1u))==0u)return uint2(x>>uint(firstbithigh(d)),x&(d-1u));
 uint q=x/d;return uint2(q,x-q*d);
#else
 return uint2(x/d,x%d);
#endif
}
struct Vertex { float3 p; uint normalPacked; float2 uv; uint material; uint primitiveId; };
struct Node { float3 lo; uint c0; float3 hi; uint c1; uint c2,c3,first,count,children,pad; };
float snorm10(uint bits){return (float)(bits&1023u)*(2.0/1023.0)-1.0;}
float3 decodeNormal(uint packed){return normalize(float3(snorm10(packed),snorm10(packed>>10),snorm10(packed>>20)));}
float3 safeNormal(float3 n,float3 fallback){
 float q=dot(n,n);return q>1.e-12&&isfinite(q)?n*rsqrt(q):fallback;
}
ByteAddressBuffer V : register(t0);
cbuffer Params : register(b0) {
 uint4 Counts;
 float4 Lights[256];
 float4 Colors[256];
 uint4 ProbeDims;
 float4 ProbeOrigin;
 float4 ProbeSpan;
 float4 SunDirection;
 float4 SunColor;
 uint4 PreservedLayers[64];
 uint4 GeometryLayout;
 uint4 AdaptiveZero[128];
 uint4 SurfaceControls; // charts, jobs, visibility cells, reserved
 float4 Cones[256];
};

Buffer<uint> VertexIndices : register(t7);
struct SharedRayTriangle {float3 a,b,c;};
StructuredBuffer<SharedRayTriangle> SharedRayGeometry : register(t15);
// Lower three bits retain existing flags; upper bits contain split vertex count.
uint positionAddress(uint id){return id*((GeometryLayout.x>>3u)!=0u?12u:36u);}
float3 loadPosition(uint sourceIndex){uint id=(GeometryLayout.x&1u)!=0u?VertexIndices[sourceIndex]:sourceIndex;return asfloat(V.Load3(positionAddress(id)));}
Vertex loadVertex(uint sourceIndex){
 uint id=(GeometryLayout.x&1u)!=0u?VertexIndices[sourceIndex]:sourceIndex;
 uint count=GeometryLayout.x>>3u;
 uint pa=positionAddress(id),aa=count!=0u?count*12u+id*20u:pa+12u;
 Vertex v;v.p=asfloat(V.Load3(pa));v.normalPacked=V.Load(aa);v.uv=asfloat(V.Load2(aa+4u));
 uint material=V.Load(aa+12u);v.material=count!=0u?(material&255u):material;v.primitiveId=V.Load(aa+16u);return v;
}
StructuredBuffer<uint> Order : register(t1);
StructuredBuffer<Node> Bvh : register(t2);
StructuredBuffer<float4> DirectRadiance : register(t3);
Texture2DArray<float4> Albedo : register(t4);
Texture2DArray<float4> PreservedAlbedo : register(t5);
SamplerState WrapSampler : register(s0);
RWStructuredBuffer<float4> Radiance : register(u0);
RWTexture3D<float4> ProbeOutput : register(u1);
RWTexture3D<float4> CoarseProbeOutput : register(u2);
Texture3D<float4> CoarseProbeTexture : register(t6);
static const float kPi=3.14159265359;
static const uint kProbeCoarseRayCount=2;
static const uint kProbeRefineRayCount=4;
static const uint kProbeTotalRayCount=kProbeCoarseRayCount+kProbeRefineRayCount;
bool bounds(Node n,float3 o,float3 invD,float maxT,out float nearT){
 float3 a=(n.lo-o)*invD,b=(n.hi-o)*invD,lo=min(a,b),hi=max(a,b);
 nearT=max(max(lo.x,lo.y),max(lo.z,0));return min(min(hi.x,hi.y),min(hi.z,maxT))>=nearT;}
bool triangleHit(uint id,uint slot,float3 o,float3 d,float maxT,out float hitT,out float hitU,out float hitV){
 float3 a,b,c;
 [branch]if((GeometryLayout.x&2u)!=0u){SharedRayTriangle t=SharedRayGeometry[slot];a=t.a;b=t.b;c=t.c;}
 else{a=loadPosition(id*3u);b=loadPosition(id*3u+1u);c=loadPosition(id*3u+2u);}
 float3 e1=b-a,e2=c-a,p=cross(d,e2);
 float det=dot(e1,p);if(abs(det)<1.e-8){hitT=0;hitU=0;hitV=0;return false;}float inv=rcp(det);float3 t=o-a;
 hitU=dot(t,p)*inv;if(hitU<0||hitU>1){hitT=0;hitV=0;return false;}float3 q=cross(t,e1);hitV=dot(d,q)*inv;
 if(hitV<0||hitU+hitV>1){hitT=0;return false;}hitT=dot(e2,q)*inv;return hitT>.015&&hitT<maxT;}
#ifdef CSE_LT_RAY_INSTANCES
// Static world triangles and shared local meshes use separate trees.
// Instance rays retain their original parameter under an affine transform.
struct StaticPrimitive {uint id,slot;};
struct RayTriangle {float3 a,b,c;uint id;};
struct RayInstance {float4 r0,r1,r2;uint base,root;float determinant;uint pad;};
StructuredBuffer<Node> StaticBvh : register(t16);
StructuredBuffer<StaticPrimitive> StaticOrder : register(t17);
StructuredBuffer<Node> InstanceBvh : register(t18);
StructuredBuffer<RayInstance> Instances : register(t19);
StructuredBuffer<Node> MeshBvh : register(t20);
StructuredBuffer<RayTriangle> MeshTriangles : register(t21);
bool rayBounds(Node n,float3 o,float3 d,float limit){
 float nearT=0,farT=limit;
 [unroll]for(uint a=0;a<3;++a){
  if(abs(d[a])<1.e-20){if(o[a]<n.lo[a]||o[a]>n.hi[a])return false;}
  else {float x=(n.lo[a]-o[a])/d[a],y=(n.hi[a]-o[a])/d[a];
        nearT=max(nearT,min(x,y));farT=min(farT,max(x,y));if(farT<nearT)return false;}
 }
 return true;
}
bool localHit(RayTriangle tri,float3 o,float3 d,float detScale,float maxT,
              out float t,out float u,out float v){
 float3 e1=tri.b-tri.a,e2=tri.c-tri.a,p=cross(d,e2);
 float det=dot(e1,p);t=u=v=0;
 // Match the world-space determinant test, including nonuniform scales.
 if(abs(det)*detScale<1.e-8)return false;
 float inv=rcp(det);float3 q0=o-tri.a;u=dot(q0,p)*inv;
 if(u<0||u>1)return false;
 float3 q=cross(q0,e1);v=dot(d,q)*inv;if(v<0||u+v>1)return false;
 t=dot(e2,q)*inv;return t>.015&&t<maxT;
}
bool traceMesh(RayInstance inst,float3 o,float3 d,uint source,bool anyHit,
               inout uint hitId,inout float hitT,inout float hitU,inout float hitV){
 float4 op=float4(o,1),dp=float4(d,0);
 float3 ro=float3(dot(inst.r0,op),dot(inst.r1,op),dot(inst.r2,op));
 float3 rd=float3(dot(inst.r0,dp),dot(inst.r1,dp),dot(inst.r2,dp));
 uint stack[64];uint top=1;stack[0]=inst.root;
 [loop]while(top){
  Node n=MeshBvh[stack[--top]];if(!rayBounds(n,ro,rd,hitT))continue;
  if(n.count){[loop]for(uint j=0;j<n.count;++j){
   RayTriangle tri=MeshTriangles[n.first+j];uint id=inst.base+tri.id;
   float t,u,v;if(id==source||id>=Counts.x||!localHit(tri,ro,rd,inst.determinant,hitT,t,u,v))continue;
   if(!anyHit&&t<=.20)continue;
   hitId=id;hitT=t;hitU=u;hitV=v;if(anyHit)return true;
  }}else if(n.children){
   uint kids[4]={n.c0,n.c1,n.c2,n.c3};
   [loop]for(uint k=0;k<n.children&&top<60;++k)stack[top++]=kids[k];
  }
 }
 return hitId!=0xffffffffu;
}
bool traceInstanced(float3 o,float3 d,float maxT,uint source,bool anyHit,
                    out uint hitId,out float hitT,out float hitU,out float hitV){
 hitId=0xffffffffu;hitT=maxT;hitU=hitV=0;
 uint stack[64];uint top=1;stack[0]=0;
 [loop]while(top){
  Node n=StaticBvh[stack[--top]];
  if((n.count==0&&n.children==0)||!rayBounds(n,o,d,hitT))continue;
  if(n.count){[loop]for(uint j=0;j<n.count;++j){
   StaticPrimitive prim=StaticOrder[n.first+j];float t,u,v;
   if(prim.id==source||prim.id>=Counts.x||!triangleHit(prim.id,prim.slot,o,d,hitT,t,u,v))continue;
   if(!anyHit&&t<=.20)continue;
   hitId=prim.id;hitT=t;hitU=u;hitV=v;if(anyHit)return true;
  }}else{
   uint kids[4]={n.c0,n.c1,n.c2,n.c3};
   [loop]for(uint k=0;k<n.children&&top<60;++k)stack[top++]=kids[k];
  }
 }
 top=1;stack[0]=0;
 [loop]while(top){
  Node n=InstanceBvh[stack[--top]];if(!rayBounds(n,o,d,hitT))continue;
  if(n.count){[loop]for(uint j=0;j<n.count;++j){
   bool found=traceMesh(Instances[n.first+j],o,d,source,anyHit,hitId,hitT,hitU,hitV);
   if(anyHit&&found)return true;
  }}else{
   uint kids[4]={n.c0,n.c1,n.c2,n.c3};
   [loop]for(uint k=0;k<n.children&&top<60;++k)stack[top++]=kids[k];
  }
 }
 return hitId!=0xffffffffu;
}
#endif
bool traceClosest(float3 o,float3 d,float maxT,uint source,out uint hitId,out float hitT,out float hitU,out float hitV){
#ifdef CSE_LT_RAY_INSTANCES
 if((GeometryLayout.x&4u)!=0u)return traceInstanced(o,d,maxT,source,false,hitId,hitT,hitU,hitV);
#endif
 float3 sd=float3(abs(d.x)<1.e-8?1.e-8:d.x,abs(d.y)<1.e-8?1.e-8:d.y,abs(d.z)<1.e-8?1.e-8:d.z);float3 invD=rcp(sd);
 uint stack[64];uint top=1;stack[0]=0;hitId=0xffffffff;hitT=maxT;hitU=0;hitV=0;
 [loop]while(top){Node n=Bvh[stack[--top]];float nt;if(!bounds(n,o,invD,hitT,nt))continue;
  if(n.count){[loop]for(uint j=0;j<n.count;++j){uint id=Order[n.first+j];float t,u,v;
   if(id!=0xffffffff&&id!=source&&id<Counts.x&&triangleHit(id,n.first+j,o,d,hitT,t,u,v)&&t>.20){hitId=id;hitT=t;hitU=u;hitV=v;}}}
  else{uint kids[4]={n.c0,n.c1,n.c2,n.c3};[loop]for(uint k=0;k<n.children&&top<60;++k)stack[top++]=kids[k];}}
 return hitId!=0xffffffff;}
bool occluded(float3 o,float3 d,float maxT,uint source){
#ifdef CSE_LT_RAY_INSTANCES
 if((GeometryLayout.x&4u)!=0u){uint id;float t,u,v;return traceInstanced(o,d,maxT,source,true,id,t,u,v);}
#endif
 float3 sd=float3(abs(d.x)<1.e-8?1.e-8:d.x,abs(d.y)<1.e-8?1.e-8:d.y,abs(d.z)<1.e-8?1.e-8:d.z);float3 invD=rcp(sd);
 uint stack[64];uint top=1;stack[0]=0;
 [loop]while(top){Node n=Bvh[stack[--top]];float nt;if(!bounds(n,o,invD,maxT,nt))continue;
  if(n.count){[loop]for(uint j=0;j<n.count;++j){uint id=Order[n.first+j];float t,u,v;
   if(id!=0xffffffff&&id!=source&&id<Counts.x&&triangleHit(id,n.first+j,o,d,maxT,t,u,v))return true;}}
  else{uint kids[4]={n.c0,n.c1,n.c2,n.c3};[loop]for(uint k=0;k<n.children&&top<60;++k)stack[top++]=kids[k];}}
 return false;}
float beamFactor(float4 cone,float3 fromLight){return cone.w<0.0?1.0:saturate((dot(cone.xyz,fromLight)-cone.w)*4.0);}
float3 light(uint source,float3 p,float3 n,float4 l,float4 c,float4 cone){
 if(c.a==0.0||all(c.rgb==0.0))return 0;
 float3 dv=l.xyz-p;float radius=max(l.w,.05);float d2=dot(dv,dv);
 // Conservative broad rejection before sqrt/BVH; retain original exact test.
 if(d2>radius*radius*1.000001)return 0;
 float d=length(dv);if(d<1.e-4||d>=radius)return 0;
 float3 dir=dv/d;float beam=beamFactor(cone,-dir);float ndl=saturate(dot(n,dir));if(beam<=0||ndl<=0||occluded(p+n*.018,dir,max(.001,d-.035),source))return 0;
 float edge=saturate(1-d/radius);return c.rgb*(c.a*edge*edge*ndl*.27*beam);}
// Each group has eight uint words. Enumerate set bits in original
// ascending light order. Non-indexed mode is the exact full-list fallback.
StructuredBuffer<uint> GroupLightIndex : register(t9);
float3 localLightsAt(uint id,float3 p,float3 n){
 float3 sum=0;uint count=min(Counts.w,256u);
 [branch]if(GeometryLayout.w!=0u){
  uint baseWord=(id>>8u)*8u;
  [loop]for(uint word=0;word<(count+31u)/32u;++word){
   uint bits=GroupLightIndex[baseWord+word];
   [loop]while(bits!=0u){
    uint i=word*32u+(uint)firstbitlow(bits);
    bits=bits&(bits-1u);
    if(i<count)sum+=light(id,p,n,Lights[i],Colors[i],Cones[i]);
)HLSL";
inline constexpr char kComputeShaderPart2[] = R"HLSL(   }
  }
 }else{
  [loop]for(uint i=0;i<count;++i)sum+=light(id,p,n,Lights[i],Colors[i],Cones[i]);
 }
 return sum;
}
float3 sunlight(uint source,float3 p,float3 n){
 if(SunColor.a<=0)return 0;float3 dir=SunDirection.xyz;float q=dot(dir,dir);if(q<1.e-8)return 0;dir*=rsqrt(q);
 float ndl=saturate(dot(n,dir));if(ndl<=0||occluded(p+n*.018,dir,1.e20,source))return 0;return SunColor.rgb*(SunColor.a*ndl);}
float3 normalAtHit(uint id,float u,float v,float3 rayDirection,out float2 uv,out uint material){
 Vertex a=loadVertex(id*3u),b=loadVertex(id*3u+1u),c=loadVertex(id*3u+2u);
 uv=a.uv*(1-u-v)+b.uv*u+c.uv*v;material=min(a.material,255u);
 float3 na=decodeNormal(a.normalPacked);
 float3 n=safeNormal(na*(1-u-v)+decodeNormal(b.normalPacked)*u+decodeNormal(c.normalPacked)*v,safeNormal(cross(b.p-a.p,c.p-a.p),na));
 return dot(n,rayDirection)>0?-n:n;}
float3 albedoAtHit(float2 uv,uint material){
 uint layer=PreservedLayers[material>>2][material&3u];
 float3 color=layer==0xffffffffu?Albedo.SampleLevel(WrapSampler,float3(uv,(float)material),0).rgb:
     PreservedAlbedo.SampleLevel(WrapSampler,float3(uv,(float)layer),0).rgb;
 return saturate(color);}
float3 directAtHit(uint id,float3 p,float3 n){
 return sunlight(id,p,n)+localLightsAt(id,p,n);}
// V15: shared light field, with a separate bounded visibility grid for each
// chart/light. The atlas is a Texture2DArray, never a per-triangle interpolant.
struct SurfaceChart {float4 originK,u,v,normal,crop;uint4 range;};
struct SurfaceJob {float4 crop;uint4 info;};
StructuredBuffer<uint> SurfaceMap : register(t10);
uint surfaceChartId(uint id){return (SurfaceMap[id>>1u]>>((id&1u)*16u))&65535u;}
StructuredBuffer<SurfaceChart> SurfaceCharts : register(t11);
StructuredBuffer<SurfaceJob> SurfaceJobs : register(t12);
StructuredBuffer<float> SurfaceVisibility : register(t13);
Texture2DArray<float4> SurfaceAtlas : register(t14);
RWStructuredBuffer<float> SurfaceVisibilityOut : register(u4);
RWTexture2DArray<float4> SurfaceAtlasOut : register(u5);
float3 surfacePoint(SurfaceChart c,float2 uv){return c.originK.xyz+c.u.xyz*uv.x+c.v.xyz*uv.y;}
float2 surfaceUV(SurfaceChart c,float3 p){float3 d=p-c.originK.xyz;return float2(dot(d,c.u.xyz),dot(d,c.v.xyz));}
float3 surfaceEnergy(float3 p,float3 n,uint l){
 float3 dv=Lights[l].xyz-p;float r=max(.05,Lights[l].w);float d2=dot(dv,dv);
 if(d2>=r*r||d2<1.e-8)return 0;
 float d=sqrt(d2),edge=saturate(1-d/r);
 return Colors[l].rgb*(Colors[l].a*edge*edge*saturate(dot(n,dv/d))*.27*beamFactor(Cones[l],-dv/d));
}
[numthreads(64,1,1)] void CSBuildSurfaceVisibility(uint3 tid:SV_DispatchThreadID){
 if(tid.y>=SurfaceControls.y)return;
 SurfaceJob j=SurfaceJobs[tid.y];uint n=j.info.z;
 if(n==0||n>33||tid.x>=n*n||j.info.y>=SurfaceControls.x||j.info.x>=Counts.w)return;
 uint offset=j.info.w;if(offset>=SurfaceControls.z||tid.x>=SurfaceControls.z-offset)return;
 uint slot=offset+tid.x;
 SurfaceChart c=SurfaceCharts[j.info.y];float2 uv;
 if(n==1)uv=clamp(surfaceUV(c,Lights[j.info.x].xyz),j.crop.xy,j.crop.zw);
 else {
#ifdef GENESIS013_COST_PROFILE
  uint2 qr=ltDivRem(tid.x,n);
  uv=lerp(j.crop.xy,j.crop.zw,(float2(qr.y,qr.x)+.5)/float(n));
#else
  uv=lerp(j.crop.xy,j.crop.zw,(float2(tid.x%n,tid.x/n)+.5)/float(n));
#endif
 }
 float3 p=surfacePoint(c,uv),dv=Lights[j.info.x].xyz-p;float d=length(dv);
 float visible=0;
 if(d>=1.e-4&&dot(c.normal.xyz,dv)>0)
  visible=occluded(p+c.normal.xyz*.018,dv/d,max(.001,d-.035),0xffffffffu)?0.0:1.0;
 SurfaceVisibilityOut[slot]=visible;
}
float surfaceVis(SurfaceJob j,float2 uv){
 uint n=j.info.z;if(n==0)return 1;
 if(n>33||j.info.w>SurfaceControls.z)return 0;
 if(n*n>SurfaceControls.z-j.info.w)return 0;
 if(n==1)return SurfaceVisibility[j.info.w];
 float2 f=clamp((uv-j.crop.xy)/max(j.crop.zw-j.crop.xy,1.e-8)*float(n)-.5,0.0,float(n-1));
 uint2 a=(uint2)floor(f),b=min(a+1,n-1);float2 w=frac(f);uint i=j.info.w;
 float r0=lerp(SurfaceVisibility[i+a.y*n+a.x],SurfaceVisibility[i+a.y*n+b.x],w.x);
 float r1=lerp(SurfaceVisibility[i+b.y*n+a.x],SurfaceVisibility[i+b.y*n+b.x],w.x);
 return lerp(r0,r1,w.y);
}
[numthreads(64,1,1)] void CSBuildSurfaceAtlas(uint3 tid:SV_DispatchThreadID){
 if(tid.y>=SurfaceControls.w||tid.x>=1089u)return;
 uint chartId=SurfaceCharts[tid.y].range.z;if(chartId>=SurfaceControls.x)return;
 SurfaceChart c=SurfaceCharts[chartId];uint2 xy=uint2(tid.x%33u,tid.x/33u);uint k=(uint)c.originK.w;
 // Both existing atlas readers reject k<2 before sampling this slice.
 // An active slice still receives its complete original 33x33 update.
 if(c.originK.w==0.0 && c.range.y==0u)return;
 float3 sum=0;
 if(k>=2&&k<=33&&all(xy<k)&&c.range.x<=SurfaceControls.y&&c.range.y<=SurfaceControls.y-c.range.x){
  float2 uv=lerp(c.crop.xy,c.crop.zw,float2(xy)/float(k-1));
  float3 p=surfacePoint(c,uv);
  [loop]for(uint q=0;q<c.range.y;++q){
   SurfaceJob j=SurfaceJobs[c.range.x+q];
   if(j.info.x<Counts.w)sum+=surfaceEnergy(p,c.normal.xyz,j.info.x)*surfaceVis(j,uv);
  }
 }
 SurfaceAtlasOut[uint3(xy,chartId)]=float4(all(isfinite(sum))?max(sum,0):0,1);
}
float3 surfaceAtHit(uint id,float3 p){
 if(id>=Counts.x)return 0;
 [branch]if(SurfaceControls.x>0&&id<Counts.x){
  uint m=surfaceChartId(id);
  if(m>0&&m<=SurfaceControls.x){
   SurfaceChart c=SurfaceCharts[m-1];float k=c.originK.w;
   if(k<2||k>33||!isfinite(k))return 0;
   float2 uv=surfaceUV(c,p);
   if(any(uv<c.crop.xy)||any(uv>c.crop.zw))return 0;
   uv=saturate((uv-c.crop.xy)/max(c.crop.zw-c.crop.xy,1.e-8));
   return SurfaceAtlas.SampleLevel(WrapSampler,float3((uv*(k-1)+.5)/33.0,float(m-1)),0).rgb;
  }
 }
 return DirectRadiance[id].rgb;
}
void shadeTriangle(uint id){if(id>=Counts.x)return;
 [branch]if(SurfaceControls.x>0){uint m=surfaceChartId(id);if(m>0&&m<=SurfaceControls.x){Radiance[id]=float4(0,0,0,1);return;}}
 if(GeometryLayout.y!=0u){uint group=id>>8;uint word=group>>5;
  if((AdaptiveZero[word>>2][word&3u]&(1u<<(group&31u)))!=0u){Radiance[id]=float4(0,0,0,1);return;}}
 Vertex a=loadVertex(id*3u),b=loadVertex(id*3u+1u),c=loadVertex(id*3u+2u);float3 p=(a.p+b.p+c.p)/3;
 float3 na=decodeNormal(a.normalPacked);
 float3 n=safeNormal(na+decodeNormal(b.normalPacked)+decodeNormal(c.normalPacked),safeNormal(cross(b.p-a.p,c.p-a.p),na));float3 sum=0;
 sum=localLightsAt(id,p,n);Radiance[id]=float4(sum,1);}
[numthreads(64,1,1)] void CSShadeTriangles(uint3 tid:SV_DispatchThreadID){shadeTriangle(tid.x);}
#ifdef CSE_LT_RAY_INSTANCES
StructuredBuffer<uint> ChangedLightGroups : register(t22);
StructuredBuffer<uint> ChangedProbes : register(t23);
[numthreads(64,1,1)] void CSShadeGroups(uint3 tid:SV_DispatchThreadID){
 shadeTriangle(ChangedLightGroups[tid.y]*256u+tid.x);
}
#endif
// Dedicated registers: t3 remains DirectRadiance for GI.
StructuredBuffer<uint2> ExtendedWork : register(t8);
RWStructuredBuffer<float4> ExtendedRadiance : register(u3);
[numthreads(64,1,1)] void CSShadeSelectedPoints(uint3 tid:SV_DispatchThreadID){
 if(tid.x>=GeometryLayout.z)return;
 uint workCount,workStride,radCount,radStride;
 ExtendedWork.GetDimensions(workCount,workStride);ExtendedRadiance.GetDimensions(radCount,radStride);
 if(tid.x>=workCount)return;
 uint2 item=ExtendedWork[tid.x];uint id=item.x>>2u,corner=item.x&3u;
 if(id>=Counts.x||corner>=3u||item.y>=radCount)return;
 if(GeometryLayout.y!=0u){uint group=id>>8,word=group>>5;
  if((AdaptiveZero[word>>2][word&3u]&(1u<<(group&31u)))!=0u){ExtendedRadiance[item.y]=float4(0,0,0,1);return;}}
 Vertex a=loadVertex(id*3u+corner);float3 n=decodeNormal(a.normalPacked),sum=0;
 sum=localLightsAt(id,a.p,n);
 ExtendedRadiance[item.y]=float4(all(isfinite(sum))?sum:float3(0,0,0),1);
}
void buildProbe(uint id){
 uint nx=ProbeDims.x,ny=ProbeDims.y,nz=ProbeDims.z;if(id>=nx*ny*nz)return;
 #ifdef GENESIS013_COST_PROFILE
 uint2 qx=ltDivRem(id,nx),qy=ltDivRem(qx.x,ny);
 uint3 cell=uint3(qx.y,qy.y,qy.x);
#else
 uint3 cell=uint3(id%nx,(id/nx)%ny,id/(nx*ny));
#endif
 float3 uv=(float3(cell)+.5)/float3(nx,ny,nz);
 const bool refine=ProbeDims.w!=0;
 float4 coarse=0;
 if(refine){coarse=CoarseProbeTexture.Load(int4(cell,0));if(coarse.a<=0.0){ProbeOutput[cell]=0;return;}}
 float3 origin=ProbeOrigin.xyz+uv*ProbeSpan.xyz;float3 sum=0;uint hits=0;
 float rotation=(float)(id*747796405u+2891336453u)*2.3283064365386963e-10;
 const uint sampleCount=refine?kProbeRefineRayCount:kProbeCoarseRayCount;
 [unroll]for(uint s=0;s<sampleCount;++s){
  // Interleave coarse and refinement samples across the same deterministic
  // six-direction set so the first pass covers both hemispheres.
  uint sampleIndex=refine?(s==0?0u:s==1?2u:s==2?3u:5u):(s==0?1u:4u);
  float y=1-2*((sampleIndex+.5)/kProbeTotalRayCount);
  float r=sqrt(max(0,1-y*y));float phi=2*kPi*frac(rotation+sampleIndex*.61803398875);
  float3 d=float3(cos(phi)*r,y,sin(phi)*r);uint hit;float t,u,v;
  if(!traceClosest(origin,d,1.e20,0xffffffff,hit,t,u,v))continue;
  float2 hitUV;uint hitMaterial;float3 p=origin+d*t,n=normalAtHit(hit,u,v,d,hitUV,hitMaterial);float facing=saturate(dot(n,-d));if(facing<=0)continue;
  // The raster shader lights surfaces with ambient fill, lamps and sun.
  // Record the hit surface's outgoing energy and its receiver zone.
  float3 irradiance=surfaceAtHit(hit,p)+sunlight(hit,p,n)+float3(.24,.24,.24);
  if(max(irradiance.x,max(irradiance.y,irradiance.z))<=1.e-5)continue;
  sum+=albedoAtHit(hitUV,hitMaterial)*irradiance*facing;++hits;
 }
 if(!refine){
  // Coarse estimate; alpha stores the lit-hit fraction for the refinement gate.
  CoarseProbeOutput[cell]=float4(sum*(4.0/kProbeCoarseRayCount),
                                  (float)hits/kProbeCoarseRayCount);
 }else{
  // Restore the coarse sum from its normalized estimate, add the local samples,
  // then write one combined estimate for all six directions.
  float coarseHits=coarse.a*(float)kProbeCoarseRayCount;
  float coarseWeight=(float)kProbeCoarseRayCount*.25;
  float3 total=coarse.rgb*coarseWeight+sum;
  ProbeOutput[cell]=float4(total*(4.0/kProbeTotalRayCount),
                           (coarseHits+(float)hits)/(float)kProbeTotalRayCount);
 }
}
[numthreads(64,1,1)] void CSBuildProbeVolume(uint3 tid:SV_DispatchThreadID){buildProbe(tid.x);}
#ifdef CSE_LT_RAY_INSTANCES
[numthreads(64,1,1)] void CSBuildDirtyProbes(uint3 tid:SV_DispatchThreadID){
 if(tid.x<GeometryLayout.z)buildProbe(ChangedProbes[tid.x]);
}
#endif
)HLSL";
inline const std::string& computeShaderSource(bool rayInstances=false){
 static const std::string original=std::string(kComputeShaderPart1)+kComputeShaderPart2;
 static const std::string optimized=std::string("#define GENESIS013_COST_PROFILE 1\n")+original;
 static const std::string originalInstances=std::string("#define CSE_LT_RAY_INSTANCES 1\n")+original;
 static const std::string optimizedInstances=std::string("#define CSE_LT_RAY_INSTANCES 1\n")+optimized;
 const char* p=std::getenv("CSE_WARP_GENESIS013_OPT");
 return p&&std::strcmp(p,"0")==0?(rayInstances?originalInstances:original):(rayInstances?optimizedInstances:optimized);
}

}

