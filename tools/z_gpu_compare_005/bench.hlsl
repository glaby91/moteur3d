// Portable visibility laboratory: same HLSL on DX11 and Vulkan.
// Core GENESIS arithmetic (projected oriented edges, scan bound, atomic depth and owner).
#ifdef SPIRV
#define B(n) [[vk::binding(n,0)]]
#else
#define B(n)
#endif
B(0) cbuffer Params : register(b0) { uint4 dims; float4 proj; };
B(1) StructuredBuffer<float4> pos : register(t0);
struct Record { float4 ab; float3 cz; uint id; }; // 32 B: synthetic equal-Z triangles; recalculate edges in replay
B(2) RWStructuredBuffer<Record> records : register(u0);
B(3) RWTexture2D<uint> depths : register(u1);
B(4) RWTexture2D<uint> owners : register(u2);
B(5) Texture2D<uint> depthRead : register(t1);
B(6) Texture2D<uint> ownerRead : register(t2);
B(7) RWTexture2D<uint> outputImage : register(u3);
B(8) RWStructuredBuffer<uint> visibleCount : register(u4);
B(9) RWByteAddressBuffer indirectArgs : register(u5);
B(10) StructuredBuffer<uint> originalIds : register(t3);
float4 vertex(float4 t,uint corner){
 float2 q=t.xy+(corner==0?float2(0,0):corner==1?float2(t.w,.13):float2(.11,t.w));
 return float4((2.*q.x/dims.x-1.)*t.z*proj.z,(1.-2.*q.y/dims.y)*t.z*proj.z/proj.w,t.z,1);
}
float4 clipPoint(float4 p){return float4(p.x/proj.z,p.y*proj.w/proj.z,proj.x,p.z);}
struct VSOut {float4 p:SV_Position; nointerpolation uint id:TEXCOORD0;};
VSOut VSMain(uint id:SV_VertexID){
 VSOut o;o.p=clipPoint(vertex(pos[id/3],id%3));
#ifdef SPIRV
 o.p.y=-o.p.y;
#endif
 o.id=id/3+1;return o;
}
VSOut VSFiltered(uint id:SV_VertexID){
 VSOut o;o.p=clipPoint(vertex(pos[id/3],id%3));
#ifdef SPIRV
 o.p.y=-o.p.y;
#endif
 o.id=originalIds[id/3];return o;
}
VSOut VSInstanced(uint vertexId:SV_VertexID,uint instanceId:SV_InstanceID){
 VSOut o;o.p=clipPoint(vertex(pos[instanceId],vertexId));
#ifdef SPIRV
 o.p.y=-o.p.y;
#endif
 o.id=instanceId+1;return o;
}
VSOut VSFilteredInstanced(uint vertexId:SV_VertexID,uint instanceId:SV_InstanceID){
 VSOut o;o.p=clipPoint(vertex(pos[instanceId],vertexId));
#ifdef SPIRV
 o.p.y=-o.p.y;
#endif
 o.id=originalIds[instanceId];return o;
}
struct PSOut {uint z:SV_Target0;uint id:SV_Target1;};
[earlydepthstencil] PSOut PSMain(VSOut i){PSOut o;o.z=asuint(i.p.z);o.id=i.id;return o;}
float3 screen(float4 v){
 float4 p=clipPoint(v);float inv=1.0/p.w;
 return float3((.5+.5*p.x*inv)*dims.x,(.5-.5*p.y*inv)*dims.y,p.z*inv);
}
float3 edge(float2 a,float2 b){return float3(a.y-b.y,b.x-a.x,a.x*b.y-a.y*b.x);}
float eval(float3 e,float2 p){return (e.x*p.x+e.y*p.y)+e.z;}
bool inside(float3 e,float v){return v>0||(v==0&&(e.x>0||(e.x==0&&e.y>0)));}
void constrain(float3 e,float y,inout int lo,inout int hi){
 if(abs(e.x)<1e-5)return;
 float v=-(e.y*y+e.z)/e.x-.5;
 float guard=2.+1e-5*(abs(e.y*y)+abs(e.z))/abs(e.x);
 if(!isfinite(v)||!isfinite(guard)||abs(v)>1e6||guard>1e6)return;
 if(e.x>0)lo=max(lo,int(clamp(floor(v-guard),-1.,float(dims.x))));
 else hi=min(hi,int(clamp(ceil(v+guard),-1.,float(dims.x))));
}
bool makeRecord(uint id,out Record r){
 r=(Record)0;if(id>=dims.z)return false;
 float4 source=pos[id];float3 a=screen(vertex(source,0)),b=screen(vertex(source,1)),c=screen(vertex(source,2));
 float2 mn=min(a.xy,min(b.xy,c.xy)),mx=max(a.xy,max(b.xy,c.xy));
 bool on=mx.x>=.5&&mx.y>=.5&&mn.x<=dims.x-.5&&mn.y<=dims.y-.5;
 if(on){r.ab=float4(a.xy,b.xy);r.cz=float3(c.xy,a.z);r.id=id+1;}
 return on;
}
void prepare(uint3 g,uint lane,bool compact){
 uint id=(g.x+g.y*32768)*64+lane;if(id>=dims.z)return;Record r;bool on=makeRecord(id,r);
 if(compact){if(on){uint i;InterlockedAdd(visibleCount[0],1,i);if(i<dims.z)records[i]=r;}}
 else records[id]=r;
}
[numthreads(64,1,1)] void Prepare(uint3 g:SV_GroupID,uint l:SV_GroupIndex){prepare(g,l,false);}
[numthreads(64,1,1)] void PrepareCompact(uint3 g:SV_GroupID,uint l:SV_GroupIndex){prepare(g,l,true);}
// Aggregate global atomic reservations at workgroup granularity. One
// reservation for up to 64 projected records; tail lanes join all barriers.
groupshared uint groupCount;
groupshared uint groupBase;
[numthreads(64,1,1)] void PrepareCompactGroup(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
 if(lane==0){groupCount=0;groupBase=0;}
 GroupMemoryBarrierWithGroupSync();
 uint id=(g.x+g.y*32768)*64+lane,slot=0;Record r;bool on=makeRecord(id,r);
 if(on)InterlockedAdd(groupCount,1,slot);
 GroupMemoryBarrierWithGroupSync();
 if(lane==0&&groupCount!=0){uint base;InterlockedAdd(visibleCount[0],groupCount,base);groupBase=base;}
 GroupMemoryBarrierWithGroupSync();
 if(on&&groupBase+slot<dims.z)records[groupBase+slot]=r;
}
[numthreads(1,1,1)] void Finish(uint3 tid:SV_DispatchThreadID){
 uint n=min(visibleCount[0],dims.z),groups=(n*dims.w+63u)/64u;
 indirectArgs.Store3(0,uint3(min(groups,32768u),(groups+32767u)/32768u,1));
}
void replay(uint3 g,uint lane,bool owner,bool compact){
 uint flat=(g.x+g.y*32768)*64+lane,id=flat/dims.w,local=flat&(dims.w-1);if(id>=(compact?min(visibleCount[0],dims.z):dims.z))return;Record r=records[id];if(r.cz.z<=0)return;
 float2 v0=r.ab.xy,v1=r.ab.zw,v2=r.cz.xy;float3 e0=edge(v1,v2),e1=edge(v2,v0),e2=edge(v0,v1);
 float area=eval(e0,v0);if(!isfinite(area)||abs(area)<1e-7)return;
 if(area<0){e0=-e0;e1=-e1;e2=-e2;area=-area;}
 float2 mn=min(v0,min(v1,v2)),mx=max(v0,max(v1,v2));
 int4 box=int4(int(clamp(ceil(mn.x-.5),0.,float(dims.x-1))),int(clamp(ceil(mn.y-.5),0.,float(dims.y-1))),int(clamp(floor(mx.x-.5),0.,float(dims.x-1))),int(clamp(floor(mx.y-.5),0.,float(dims.y-1))));
 if(box.x>box.z || box.y+int(local)>box.w)return;
 uint key=asuint(r.cz.z);
 bool scan=(box.z-box.x+1)*(box.w-box.y+1)>64;
 [loop]for(int y=box.y+int(local);y<=box.w;y+=int(dims.w)){
  int lo=box.x,hi=box.z;float sy=y+.5;
  if(scan){constrain(e0,sy,lo,hi);constrain(e1,sy,lo,hi);constrain(e2,sy,lo,hi);}
  [loop]for(int x=lo;x<=hi;++x){
   if(owner && depths[int2(x,y)]!=key)continue;
   float2 p=float2(x+.5,sy);float a=eval(e0,p),b=eval(e1,p),c=eval(e2,p);
   if(!inside(e0,a)||!inside(e1,b)||!inside(e2,c))continue;
   uint old;
   if(!owner)InterlockedMax(depths[int2(x,y)],key,old);
   else InterlockedMax(owners[int2(x,y)],r.id,old);
  }
 }
}
[numthreads(64,1,1)] void Depth(uint3 g:SV_GroupID,uint l:SV_GroupIndex){replay(g,l,false,false);}
[numthreads(64,1,1)] void Owner(uint3 g:SV_GroupID,uint l:SV_GroupIndex){replay(g,l,true,false);}
[numthreads(64,1,1)] void DepthCompact(uint3 g:SV_GroupID,uint l:SV_GroupIndex){replay(g,l,false,true);}
[numthreads(64,1,1)] void OwnerCompact(uint3 g:SV_GroupID,uint l:SV_GroupIndex){replay(g,l,true,true);}
[numthreads(8,8,1)] void Shade(uint3 tid:SV_DispatchThreadID){
 if(tid.x>=dims.x||tid.y>=dims.y)return;uint id=ownerRead[tid.xy],z=depthRead[tid.xy];
 // Deliberately cheap deterministic output; same resolve in both backends, not LumaTrace.
 outputImage[tid.xy]=id==0?0:((id*2654435761u)^z)|0xff000000u;
}
