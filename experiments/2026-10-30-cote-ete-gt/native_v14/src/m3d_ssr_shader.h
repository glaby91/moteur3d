#pragma once
// Screen-space reflection shader shared with the targeted shader test.
namespace m3d::ssr {
inline constexpr char shader[] = R"SSR(
Texture2D<float4> sceneColor : register(t0);
#ifdef SSR_MSAA
Texture2DMS<float> sceneDepth : register(t1);
Texture2DMS<float4> sceneSurface : register(t2);
#else
Texture2D<float> sceneDepth : register(t1);
Texture2D<float4> sceneSurface : register(t2);
#endif
SamplerState linearClamp : register(s0);
cbuffer SsrConstants : register(b0) {
 float4 projection; // tan half horizontal FOV, aspect, near, far
 float4 dimensions; // width, height, samples, strength
};
struct Vertex { float4 p:SV_POSITION; float2 uv:TEXCOORD0; };
Vertex VS(uint id:SV_VertexID) {
 Vertex v;v.uv=float2(id==2?2.:0.,id==1?2.:0.);
 v.p=float4(v.uv.x*2.-1.,1.-v.uv.y*2.,0.,1.);return v;
}
float depthAt(int2 p) {
 p=clamp(p,int2(0,0),int2(dimensions.xy)-1);
#ifdef SSR_MSAA
 // Select the nearest covered sample at edges. No depth resolve is required.
 float d=1.;
 [loop]for(uint s=0u;s<uint(dimensions.z);++s)d=min(d,sceneDepth.Load(p,s));
 return d;
#else
 return sceneDepth.Load(int3(p,0));
#endif
}
float3 surfaceAt(int2 p) {
 p=clamp(p,int2(0,0),int2(dimensions.xy)-1);
#ifdef SSR_MSAA
 // Match the material to the same nearest depth sample used by depthAt.
 float nearest=1.;uint index=0u;
 [loop]for(uint s=0u;s<uint(dimensions.z);++s){
  float d=sceneDepth.Load(p,s);if(d<nearest){nearest=d;index=s;}
 }
 return sceneSurface.Load(p,index).rgb;
#else
 return sceneSurface.Load(int3(p,0)).rgb;
#endif
}
float viewZ(float d) {
 return projection.z*projection.w/(projection.w-d*(projection.w-projection.z));
}
float3 positionAt(float2 uv,float z) {
 return float3((2.*uv.x-1.)*z*projection.x,(1.-2.*uv.y)*z*projection.x/projection.y,z);
}
float3 pointAt(int2 p,float z) {return positionAt((float2(p)+.5)/dimensions.xy,z);}
float2 project(float3 p) {
 return float2(.5+.5*p.x/(p.z*projection.x),.5-.5*p.y*projection.y/(p.z*projection.x));
}
float4 PS(Vertex v):SV_TARGET {
 float3 base=sceneColor.SampleLevel(linearClamp,v.uv,0).rgb;
 int2 xy=int2(v.p.xy);
 float d=depthAt(xy);
 if(d>=.999999)return float4(base,1);
 float3 surface=surfaceAt(xy);
 // Rough surfaces have no sharp screen-space reflection. Keep the scene
 // material response independent of the screen-space ray intersection.
 float smoothness=1.-smoothstep(.18,.60,surface.x);
 if(surface.z<.5||smoothness<=0.)return float4(base,1);
 float z=viewZ(d);
 float3 p=positionAt(v.uv,z);
 // Pick the neighbour with the smaller depth discontinuity on each axis.
 float zl=viewZ(depthAt(xy-int2(1,0))),zr=viewZ(depthAt(xy+int2(1,0)));
 float zu=viewZ(depthAt(xy-int2(0,1))),zd=viewZ(depthAt(xy+int2(0,1)));
 float3 dx=abs(zr-z)<abs(zl-z)?pointAt(xy+int2(1,0),zr)-p:p-pointAt(xy-int2(1,0),zl);
 float3 dy=abs(zd-z)<abs(zu-z)?pointAt(xy+int2(0,1),zd)-p:p-pointAt(xy-int2(0,1),zu);
 if(max(min(abs(zr-z),abs(zl-z)),min(abs(zd-z),abs(zu-z)))>max(.04,z*.015))
  return float4(base,1);
 float3 crossN=cross(dx,dy);
 float norm2=dot(crossN,crossN);
 if(norm2<1e-12)return float4(base,1);
 float3 n=crossN*rsqrt(norm2),incident=normalize(p);
 if(dot(n,incident)>0)n=-n;
 float fresnel=pow(saturate(1.-dot(-incident,n)),5.);
 float weight=dimensions.w*smoothness*lerp(surface.y,1.,fresnel);
 float3 ray=reflect(incident,n);
 float bias=max(.035,z*.0015);
 float3 start=p+n*bias+ray*bias;
 float maxDist=min(80.,max(4.,z*1.5));
 float previousT=0.,previousDelta=-bias;
 [loop]for(int i=1;i<=20;++i){
  float u=float(i)/20.;float t=maxDist*u*u;
  float3 q=start+ray*t;
  if(q.z<=projection.z)break;
  float2 uv=project(q);
  if(any(uv<=0.)||any(uv>=1.))break;
  float sd=depthAt(int2(uv*dimensions.xy));
  if(sd>=.999999){previousT=t;previousDelta=-bias;continue;}
  float sz=viewZ(sd),delta=q.z-sz;
  if(delta>=0.&&previousDelta<0.&&i>1){
   float lo=previousT,hi=t;
   [unroll]for(int j=0;j<3;++j){
    float mid=(lo+hi)*.5;float3 m=start+ray*mid;float2 mUV=project(m);
    float md=depthAt(int2(mUV*dimensions.xy));
    if(md<.999999&&m.z>=viewZ(md))hi=mid;else lo=mid;
   }
   float3 hit=start+ray*hi;float2 hitUV=project(hit);
   float hz=viewZ(depthAt(int2(hitUV*dimensions.xy)));
   float thickness=max(.06,hz*.012);
   float error=abs(hit.z-hz);
   float edge=min(min(hitUV.x,hitUV.y),min(1.-hitUV.x,1.-hitUV.y));
   float confidence=(1.-smoothstep(thickness*.5,thickness,error))*
     smoothstep(0.,.07,edge)*(1.-smoothstep(maxDist*.65,maxDist,hi));
   if(confidence>0.){
    float3 reflected=sceneColor.SampleLevel(linearClamp,hitUV,0).rgb;
    return float4(lerp(base,reflected,saturate(weight*confidence)),1);
   }
  }
  previousT=t;previousDelta=delta;
 }
 return float4(base,1);
}
)SSR";
}
