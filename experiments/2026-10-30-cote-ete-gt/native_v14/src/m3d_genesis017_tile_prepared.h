#pragma once

// GEN17 experiment. The sparse tile path computes edge equations once per
// triangle per group. Coverage, depth interpolation and tie breaking match
// TileOwned. Dense tiles retain the existing shared-atomic implementation.
namespace m3d::genesis017 {
inline constexpr char tilePreparedHlsl[] = R"G017(
struct SparseTileFace {
 float3 e0,e1,e2,z;
 float area;
 int4 box;
 uint id,valid;
};
groupshared SparseTileFace sparseFaces[8];

SparseTileFace prepareSparseFace(Projected p) {
 SparseTileFace f=(SparseTileFace)0;
 if(!bounds(p.a,p.b,p.c,f.box))return f;
 f.e0=edgeEq(p.b.xy,p.c.xy);
 f.e1=edgeEq(p.c.xy,p.a.xy);
 f.e2=edgeEq(p.a.xy,p.b.xy);
 f.area=eval(f.e0,p.a.xy);
 if(!isfinite(f.area)||abs(f.area)<1e-7)return f;
 if(f.area<0){f.e0=-f.e0;f.e1=-f.e1;f.e2=-f.e2;f.area=-f.area;}
 f.z=float3(p.a.z,p.b.z,p.c.z);f.id=p.id+1u;f.valid=1u;
 return f;
}

void replaySparsePrepared(uint2 origin,uint n,uint lane,uint samples) {
 for(uint i=lane;i<256u*samples;i+=64u){
  uint pix=pow2Quotient(i,samples),sampleIdx=pow2Remainder(i,samples);
  uint2 xy=origin+uint2(pix&15u,pix>>4u);
  if(any(xy>=dims.xy))continue;
  float2 pt=float2(float(xy.x)+.5,float(xy.y)+.5)+sampleOffset(sampleIdx,samples);
  uint best=0u,owner=0u;
  [loop]for(uint j=0u;j<n;++j){
   SparseTileFace f=sparseFaces[j];
   if(f.valid==0u||any(int2(xy)<f.box.xy)||any(int2(xy)>f.box.zw))continue;
   float w0=eval(f.e0,pt),w1=eval(f.e1,pt),w2=eval(f.e2,pt);
   if(!insideEdge(f.e0,w0)||!insideEdge(f.e1,w1)||!insideEdge(f.e2,w2))continue;
   float inv=((w0*f.z.x+w1*f.z.y)+w2*f.z.z)/f.area;
   if(!isfinite(inv)||inv<=0)continue;
   uint key=asuint(inv);
   if(key>best){best=key;owner=f.id;}else if(key==best)owner=max(owner,f.id);
  }
  uint dest=(xy.y*dims.x+xy.x)*samples+sampleIdx;
  depthKeys[dest]=best;owners[dest]=owner;
 }
}

[numthreads(64,1,1)]
void TileHybridPrepared(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
 uint tile=group.y*extra.y+group.x,n=tileCounts[tile],samples=options.x;
 uint2 origin=group.xy*16u;
 bool dense=n>8u&&n<=options.z;
 bool sparse=n<=8u&&n<=options.z;
 // All lanes reach the three barriers, including empty and overflow tiles.
 if(dense){
  for(uint i=lane;i<256u*samples;i+=64u){tileDepth[i]=0;tileOwner[i]=0;}
 }else if(sparse&&lane<n){
  sparseFaces[lane]=prepareSparseFace(projected[tileLists[tile*options.z+lane]]);
 }
 GroupMemoryBarrierWithGroupSync();
 if(dense)for(uint j=lane;j<n;j+=64u)tileRaster(projected[tileLists[tile*options.z+j]],origin,false);
 GroupMemoryBarrierWithGroupSync();
 if(dense)for(uint j=lane;j<n;j+=64u)tileRaster(projected[tileLists[tile*options.z+j]],origin,true);
 GroupMemoryBarrierWithGroupSync();
 if(dense){
  for(uint i=lane;i<256u*samples;i+=64u){
   uint pix=pow2Quotient(i,samples);uint2 xy=origin+uint2(pix&15u,pix>>4u);
   if(all(xy<dims.xy)){uint dest=(xy.y*dims.x+xy.x)*samples+pow2Remainder(i,samples);
    depthKeys[dest]=tileDepth[i];owners[dest]=tileOwner[i];}
  }
 }else if(sparse&&n>0u)replaySparsePrepared(origin,n,lane,samples);
 // Overflow tiles are filled by the existing repair dispatch.
}
)G017";
}
