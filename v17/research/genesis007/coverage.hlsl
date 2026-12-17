// Fixed-point sample-center coverage; positive winding, inclusive edges.
// Common setup is supplied once by host; no material or depth approximation.
struct Tri { int4 a; int4 b; int4 c; int4 box; };
StructuredBuffer<Tri> triangles : register(t0);
RWStructuredBuffer<uint> counts : register(u0);
cbuffer Params : register(b0) { uint count; uint mode; uint pad0; uint pad1; };
int edge(int4 e,int x,int y){return e.x*x+e.y*y+e.z;}
bool covered(Tri t,int x,int y){return edge(t.a,x,y)>=0&&edge(t.b,x,y)>=0&&edge(t.c,x,y)>=0;}
int floorDiv(int n,int d){int q=n/d;return q-((n%d)<0?1:0);}
int ceilDiv(int n,int d){int q=n/d;return q+((n%d)>0?1:0);}
void clipEdge(int4 e,int y,inout int lo,inout int hi){
 int k=e.y*y+e.z;
 if(e.x>0)lo=max(lo,ceilDiv(-k,e.x));
 else if(e.x<0)hi=min(hi,floorDiv(k,-e.x));
 else if(k<0)hi=lo-1;
}
groupshared uint partial[64];
[numthreads(64,1,1)]
void main(uint3 group:SV_GroupID,uint lane:SV_GroupIndex){
 uint id=group.x+group.y*32768u;if(id>=count)return;
 Tri t=triangles[id];uint sum=0;
 int width=max(0,t.box.z-t.box.x+1),height=max(0,t.box.w-t.box.y+1);
 if(mode==0){ // independent Pineda pixel tests
  for(uint i=lane;i<uint(width*height);i+=64){int x=t.box.x+int(i%width),y=t.box.y+int(i/width);sum+=covered(t,x,y)?1:0;}
 }else if(mode==1){ // scanline exact integer span
  for(int y=t.box.y+int(lane);y<=t.box.w;y+=64){int lo=t.box.x,hi=t.box.z;clipEdge(t.a,y,lo,hi);clipEdge(t.b,y,lo,hi);clipEdge(t.c,y,lo,hi);sum+=uint(max(0,hi-lo+1));}
 }else{ // incremental Pineda on independent rows
  for(int y=t.box.y+int(lane);y<=t.box.w;y+=64){int a=edge(t.a,t.box.x,y),b=edge(t.b,t.box.x,y),c=edge(t.c,t.box.x,y);
   for(int x=t.box.x;x<=t.box.z;++x){sum+=(a>=0&&b>=0&&c>=0)?1:0;a+=t.a.x;b+=t.b.x;c+=t.c.x;}
  }
 }
 partial[lane]=sum;GroupMemoryBarrierWithGroupSync();
 for(uint s=32;s>0;s>>=1){if(lane<s)partial[lane]+=partial[lane+s];GroupMemoryBarrierWithGroupSync();}
 if(lane==0)counts[id]=partial[0];
}