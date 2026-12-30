#pragma once

// GENESIS019 candidate. The visibility buffers are cleared before dispatch.
// Keep the original TileHybrid entry unchanged for paired measurements.
namespace m3d::genesis019 {
inline constexpr char tilePrunedHlsl[]=R"G052(
// A single face has no depth competition. Compute its edges once per lane
// and write only covered samples. Arithmetic and edge rules match tileOwned.
void tileSingleFace(uint3 group,uint lane) {
 uint tile=group.y*extra.y+group.x;
 uint2 origin=group.xy*16u;
 Projected p=projected[tileLists[tile*options.z]];
 float3 a=p.a,b=p.b,c=p.c;
 int4 box;if(!bounds(a,b,c,box))return;
 float3 e0=edgeEq(b.xy,c.xy),e1=edgeEq(c.xy,a.xy),e2=edgeEq(a.xy,b.xy);
 float area=eval(e0,a.xy);
 if(!isfinite(area)||abs(area)<1e-7)return;
 if(area<0){e0=-e0;e1=-e1;e2=-e2;area=-area;}
 uint samples=options.x;
 [loop]for(uint i=lane;i<256u*samples;i+=64u){
  uint pix=pow2Quotient(i,samples),sampleIdx=pow2Remainder(i,samples);
  uint2 xy=origin+uint2(pix&15u,pix>>4u);
  if(any(xy>=dims.xy)||any(int2(xy)<box.xy)||any(int2(xy)>box.zw))continue;
  float2 pt=float2(float(xy.x)+.5,float(xy.y)+.5)+sampleOffset(sampleIdx,samples);
  float w0=eval(e0,pt),w1=eval(e1,pt),w2=eval(e2,pt);
  if(!insideEdge(e0,w0)||!insideEdge(e1,w1)||!insideEdge(e2,w2))continue;
  float inv=((w0*a.z+w1*b.z)+w2*c.z)/area;
  if(!isfinite(inv)||inv<=0)continue;
  uint dest=(xy.y*dims.x+xy.x)*samples+sampleIdx;
  depthKeys[dest]=asuint(inv);owners[dest]=p.id+1u;
 }
}

[numthreads(64,1,1)]
void TileHybridPruned(uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
 uint n=tileCounts[group.y*extra.y+group.x];
 bool dense=n>8u&&n<=options.z;
 // The three group barriers remain unconditional for FXC.
 tileShared(group,lane,dense);
 // Empty tiles are already clear. Overflow tiles are handled by repair_.
 if(n==1u)tileSingleFace(group,lane);
 else if(n>1u&&n<=8u&&n<=options.z)tileOwned(group,lane);
}
)G052";
}
