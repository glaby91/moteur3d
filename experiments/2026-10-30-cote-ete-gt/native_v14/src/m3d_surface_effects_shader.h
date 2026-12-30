#pragma once
namespace m3d::surfacefx {
inline constexpr char shader[]=R"FX(
Texture2D<float4> colorImage:register(t0);
#ifdef FX_MSAA
Texture2DMS<float> depthImage:register(t1);
#else
Texture2D<float> depthImage:register(t1);
#endif
Texture2D<float4> hdrImage:register(t2);
Texture2D<float4> bloomImage:register(t3);
Texture2D<float4> aoImage:register(t4);
#ifdef FX_MSAA
Texture2DMS<float4> surfaceImage:register(t5);
#else
Texture2D<float4> surfaceImage:register(t5);
#endif
SamplerState linearClamp:register(s0);
cbuffer FxConstants:register(b0) {
 float4 projection; // tan half horizontal FOV, aspect, near, far
 float4 dimensions; // width, height, samples, AO enabled
 float4 controls;   // bloom enabled, blur direction x/y, unused
};
struct Vertex {float4 p:SV_POSITION;float2 uv:TEXCOORD0;};
Vertex VS(uint id:SV_VertexID) {
 Vertex v;v.uv=float2(id==2?2.:0.,id==1?2.:0.);
 v.p=float4(v.uv.x*2.-1.,1.-v.uv.y*2.,0,1);return v;
}
float depthAt(int2 p) {
 p=clamp(p,int2(0,0),int2(dimensions.xy)-1);
#ifdef FX_MSAA
 float d=1.;
 [loop]for(uint s=0;s<uint(dimensions.z);++s)d=min(d,depthImage.Load(p,s));
 return d;
#else
 return depthImage.Load(int3(p,0));
#endif
}
float ambientAt(int2 p) {
 p=clamp(p,int2(0,0),int2(dimensions.xy)-1);
#ifdef FX_MSAA
 float nearest=1.;uint index=0u;
 [loop]for(uint s=0u;s<uint(dimensions.z);++s){
  float d=depthImage.Load(p,s);if(d<nearest){nearest=d;index=s;}
 }
 return surfaceImage.Load(p,index).a;
#else
 return surfaceImage.Load(int3(p,0)).a;
#endif
}
float viewZ(float d){return projection.z*projection.w/(projection.w-d*(projection.w-projection.z));}
float3 pointAt(int2 p,float z) {
 float2 uv=(float2(p)+.5)/dimensions.xy;
 return float3((2.*uv.x-1.)*z*projection.x,(1.-2.*uv.y)*z*projection.x/projection.y,z);
}
float occlusion(int2 p) {
 float d=depthAt(p);if(d>=.999999)return 1.;
 float z=viewZ(d);
 float zl=viewZ(depthAt(p-int2(1,0))),zr=viewZ(depthAt(p+int2(1,0)));
 float zu=viewZ(depthAt(p-int2(0,1))),zd=viewZ(depthAt(p+int2(0,1)));
 if(max(min(abs(zl-z),abs(zr-z)),min(abs(zu-z),abs(zd-z)))>max(.04,z*.015))return 1.;
 float3 center=pointAt(p,z);
 float3 dx=abs(zr-z)<abs(zl-z)?pointAt(p+int2(1,0),zr)-center:center-pointAt(p-int2(1,0),zl);
 float3 dy=abs(zd-z)<abs(zu-z)?pointAt(p+int2(0,1),zd)-center:center-pointAt(p-int2(0,1),zu);
 float3 n=cross(dx,dy);float n2=dot(n,n);if(n2<1e-12)return 1.;
 n*=rsqrt(n2);if(dot(n,center)>0)n=-n;
 const int2 offsets[8]={int2(2,0),int2(-2,0),int2(0,2),int2(0,-2),
  int2(4,4),int2(-4,4),int2(4,-4),int2(-4,-4)};
 float occ=0.;
 [unroll]for(int i=0;i<8;++i) {
  int2 q=p+offsets[i];float sd=depthAt(q);if(sd>=.999999)continue;
  float3 delta=pointAt(q,viewZ(sd))-center;
  float len=length(delta);
  if(len>1e-4)occ+=saturate(dot(n,delta/len)-.08)*(1.-smoothstep(.15,.65,len));
 }
 return 1.-min(.42,occ*.16);
}
float3 highlight(float3 c) {
 float l=dot(max(c,0),float3(.2126,.7152,.0722));
 return max(c,0)*max(l-1.,0.)/max(l,1e-5);
}
float4 PSAo(Vertex v):SV_Target {
 int2 p=clamp(int2(v.uv*dimensions.xy),int2(0,0),int2(dimensions.xy)-1);
 float d=depthAt(p);
 return float4(occlusion(p),d>=.999999?0.:viewZ(d),0,1);
}
float4 PSBright(Vertex v):SV_Target {
 float2 d=.5/dimensions.xy;
 float3 c=highlight(hdrImage.SampleLevel(linearClamp,v.uv+float2(-d.x,-d.y),0).rgb)+
  highlight(hdrImage.SampleLevel(linearClamp,v.uv+float2(d.x,-d.y),0).rgb)+
  highlight(hdrImage.SampleLevel(linearClamp,v.uv+float2(-d.x,d.y),0).rgb)+
  highlight(hdrImage.SampleLevel(linearClamp,v.uv+d,0).rgb);
 return float4(c*.25,1);
}
float4 PSBlur(Vertex v):SV_Target {
 float2 d=controls.yz;
 float3 c=hdrImage.SampleLevel(linearClamp,v.uv,0).rgb*.227027;
 c+=(hdrImage.SampleLevel(linearClamp,v.uv+d*1.384615,0).rgb+
     hdrImage.SampleLevel(linearClamp,v.uv-d*1.384615,0).rgb)*.316216;
 c+=(hdrImage.SampleLevel(linearClamp,v.uv+d*3.230769,0).rgb+
     hdrImage.SampleLevel(linearClamp,v.uv-d*3.230769,0).rgb)*.070270;
 return float4(c,1);
}
float4 PSComposite(Vertex v):SV_Target {
 float3 c=colorImage.SampleLevel(linearClamp,v.uv,0).rgb;
 if(dimensions.w>.5) {
  float d=depthAt(int2(v.p.xy));
  if(d<.999999) {
   float z=viewZ(d);
   uint aw,ah;aoImage.GetDimensions(aw,ah);
   float2 pos=v.uv*float2(aw,ah)-.5,fracPos=frac(pos);
   int2 origin=int2(floor(pos));float total=0.,sum=0.;
   [unroll]for(int y=0;y<2;++y)[unroll]for(int x=0;x<2;++x) {
    int2 q=clamp(origin+int2(x,y),int2(0,0),int2(aw,ah)-1);
    float2 a=aoImage.Load(int3(q,0)).rg;
    float2 bilinear=lerp(1.-fracPos,fracPos,float2(x,y));
    float w=bilinear.x*bilinear.y*(a.y>0.?1.-smoothstep(.02+z*.01,.06+z*.03,abs(a.y-z)):0.);
    sum+=a.x*w;total+=w;
   }
   float ao=total>1e-4?sum/total:1.;
   c*=lerp(1.,ao,saturate(ambientAt(int2(v.p.xy))));
  }
 }
 if(controls.x>.5)c+=bloomImage.SampleLevel(linearClamp,v.uv,0).rgb*.18;
 return float4(c,1);
}
)FX";
}
