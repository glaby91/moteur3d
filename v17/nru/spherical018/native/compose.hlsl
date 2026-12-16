// NPM: immutable page arena, per-tile descriptor list, no triangles.
ByteAddressBuffer Pages : register(t0);
struct Draw { uint colorOffset; uint depthOffset; uint width; uint height; int left; int top; uint diameter; uint id; float z; float radius; uint pad0; uint pad1; };
StructuredBuffer<Draw> Draws : register(t1);
StructuredBuffer<uint2> Tiles : register(t2);
StructuredBuffer<uint> Indices : register(t3);
RWStructuredBuffer<uint> Output : register(u0);
cbuffer Config : register(b0) { uint W; uint H; uint TilesX; uint Count; };
bool samplePage(Draw d,uint2 p,out uint c,out float z) {
 c=0;z=0;
 int2 q=int2(p)-int2(d.left,d.top);
 if(any(q<0))return false;
 uint x,y;
 if(d.pad0==1){if(q.x>=int(d.width)||q.y>=int(d.height))return false;x=uint(q.x);y=uint(q.y);}
 else {if(any(q>=int(d.diameter)))return false;x=min(d.width-1,((2*uint(q.x)+1)*d.width)/(2*d.diameter));y=min(d.height-1,((2*uint(q.y)+1)*d.height)/(2*d.diameter));}
 uint offset=4*(y*d.width+x);
 c=Pages.Load(d.colorOffset+offset);z=d.z+asfloat(Pages.Load(d.depthOffset+offset))*d.radius;
 return (c>>24)!=0;
}
[numthreads(8,8,1)]
void main(uint3 p:SV_DispatchThreadID) {
 if(p.x>=W||p.y>=H)return;
 uint2 tile=Tiles[(p.y/8)*TilesX+p.x/8];
 float best=3.402823e38;uint owner=0;uint color=0;
 for(uint k=0;k<tile.y;k++){
  Draw d=Draws[Indices[tile.x+k]];uint c;float z;
  if(samplePage(d,p.xy,c,z)&&(c>>24)==255&&(z<best||(z==best&&d.id>=owner))){best=z;owner=d.id;color=c&0xffffff;}
 }
 // Select translucent fragments far-to-near, exact order for proxy depth.
 float prev=3.402823e38;uint prevId=0;bool first=true;
 for(uint iteration=0;iteration<tile.y;iteration++){
  float farZ=-3.402823e38;uint farId=0xffffffff;uint chosen=0;bool found=false;
  for(uint k=0;k<tile.y;k++){
   Draw d=Draws[Indices[tile.x+k]];uint c;float z;
   if(!samplePage(d,p.xy,c,z))continue;
   uint a=c>>24;if(a==255||z>best||(z==best&&d.id<owner))continue;
   if(!first&&(z>prev||(z==prev&&d.id<=prevId)))continue;
   if(!found||z>farZ||(z==farZ&&d.id<farId)){found=true;farZ=z;farId=d.id;chosen=c;}
  }
  if(!found)break;
  uint a=chosen>>24;uint rgb=0;
  [unroll]for(uint shift=0;shift<24;shift+=8){
   uint v=(((color>>shift)&255)*(255-a)+((chosen>>shift)&255)*a+127)/255;
   rgb|=v<<shift;
  }
  color=rgb;prev=farZ;prevId=farId;first=false;
 }
 Output[p.y*W+p.x]=color|0xff000000;
}
