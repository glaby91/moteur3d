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
Texture2DArray<float4> localProbes : register(t3);
Texture2D<float4> previousReflection : register(t4);
Texture2D<float4> previousSurface : register(t5);
SamplerState linearClamp : register(s0);
cbuffer SsrConstants : register(b0) {
 float4 projection; // tan half horizontal FOV, aspect, near, far
 float4 dimensions; // width, height, samples, strength
 float4 probeEye;     // world position, probe count
 float4 probeForward; // camera basis, SSR enabled
 float4 probeRight;   // camera basis, history valid
 float4 probeUp;
 float4 probeCenter[3];
 float4 probeExtent[3];
 float4 previousEye;
 float4 previousForward;
 float4 previousRight;
 float4 previousUp;
 float4 previousProjection;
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
 // The input color is resolved across samples. If any covered sample
 // already contains an optical reflection, suppress the post reflection for
 // the whole pixel. Otherwise a neighbouring mirror sample could receive SSR.
 float nearest=1.;float3 surface=0;
 [loop]for(uint s=0u;s<uint(dimensions.z);++s){
  float d=sceneDepth.Load(p,s);
  if(d>=.999999)continue;
  float3 candidate=sceneSurface.Load(p,s).rgb;
  if(candidate.z<.5)return float3(0,0,0);
  if(d<nearest){nearest=d;surface=candidate;}
 }
 return surface;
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
// Match the six face orientations used by probes::faceDirection.
float3 sampleCube(float3 d,uint probe) {
 float3 a=abs(d);float2 uv;uint face;
 if(a.x>=a.y&&a.x>=a.z) {
  if(d.x>=0){face=0;uv=float2(-d.z,-d.y)/max(a.x,1e-6);}
  else {face=1;uv=float2(d.z,-d.y)/max(a.x,1e-6);}
 } else if(a.y>=a.z) {
  if(d.y>=0){face=2;uv=float2(d.x,d.z)/max(a.y,1e-6);}
  else {face=3;uv=float2(d.x,-d.z)/max(a.y,1e-6);}
 } else {
  if(d.z>=0){face=4;uv=float2(d.x,-d.y)/max(a.z,1e-6);}
  else {face=5;uv=float2(-d.x,-d.y)/max(a.z,1e-6);}
 }
 // Keep bilinear filtering within the face.
 return localProbes.SampleLevel(linearClamp,float3(saturate(uv*.5+.5),probe*6+face),0).rgb;
}
float3 worldVector(float3 p) {
 return probeRight.xyz*p.x+probeUp.xyz*p.y+probeForward.xyz*p.z;
}
float4 probeReflection(float3 p,float3 ray) {
 float3 wp=probeEye.xyz+worldVector(p),wr=normalize(worldVector(ray));
 float3 sum=0;float total=0;
 [unroll]for(uint k=0;k<3;++k) {
  if(k>=uint(probeEye.w))break;
  float3 ext=max(probeExtent[k].xyz,.01),local=wp-probeCenter[k].xyz;
  float3 q=abs(local)/ext;
  float influence=1.-smoothstep(.75,1.,max(q.x,max(q.y,q.z)));
  if(influence<=0.)continue;
  float3 safe=float3(abs(wr.x)<1e-5?1e-5:wr.x,abs(wr.y)<1e-5?1e-5:wr.y,abs(wr.z)<1e-5?1e-5:wr.z);
  float3 boundary=float3(safe.x>0?ext.x:-ext.x,safe.y>0?ext.y:-ext.y,safe.z>0?ext.z:-ext.z);
  float3 distances=(boundary-local)/safe;
  float t=max(0.,min(distances.x,min(distances.y,distances.z)));
  float3 projected=local+wr*t;
  sum+=sampleCube(projected,k)*influence;total+=influence;
 }
 return float4(sum/max(total,1e-5),saturate(total));
}
// Reconstruct the same geometric frame for tracing and temporal validation.
bool reflectionFrame(Vertex v,out float3 p,out float3 n,out float3 surface,out float z) {
 p=0;n=0;surface=0;z=0.;
 int2 xy=int2(v.p.xy);
 float d=depthAt(xy);
 if(d>=.999999)return false;
 surface=surfaceAt(xy);
 if(surface.z<.5||surface.x>=.60)return false;
 z=viewZ(d);p=positionAt(v.uv,z);
 float zl=viewZ(depthAt(xy-int2(1,0))),zr=viewZ(depthAt(xy+int2(1,0)));
 float zu=viewZ(depthAt(xy-int2(0,1))),zd=viewZ(depthAt(xy+int2(0,1)));
 if(max(min(abs(zr-z),abs(zl-z)),min(abs(zd-z),abs(zu-z)))>max(.04,z*.015))return false;
 float3 dx=abs(zr-z)<abs(zl-z)?pointAt(xy+int2(1,0),zr)-p:p-pointAt(xy-int2(1,0),zl);
 float3 dy=abs(zd-z)<abs(zu-z)?pointAt(xy+int2(0,1),zd)-p:p-pointAt(xy-int2(0,1),zu);
 float3 crossN=cross(dx,dy);float norm2=dot(crossN,crossN);
 if(norm2<1e-12)return false;
 n=crossN*rsqrt(norm2);
 if(dot(n,p)>0.)n=-n;
 return true;
}
float3 traceReflection(Vertex v,out float4 metadata,out float z,out float4 diagnostic) {
 diagnostic=0;
 float3 base=sceneColor.SampleLevel(linearClamp,v.uv,0).rgb;
 metadata=float4(0,0,0,-1);
 float3 p,n,surface;
 if(!reflectionFrame(v,p,n,surface,z))return base;
 metadata=float4(normalize(worldVector(n)),surface.x);
 float smoothness=1.-smoothstep(.18,.60,surface.x);
 float3 incident=normalize(p);
 float fresnel=pow(saturate(1.-dot(-incident,n)),5.);
 float weight=saturate(dimensions.w*smoothness*lerp(surface.y,1.,fresnel));
 if(weight<.001)return base;
 diagnostic.x=1.;
 float3 ray=reflect(incident,n);
 float4 probe=0;
 // The probe fills only the fraction not covered by a reliable screen hit.
 // Both contributions are weighted against the original surface once.
 float3 hitColor=base;float confidence=0.;
 if(probeForward.w>=.5) {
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
    confidence=(1.-smoothstep(thickness*.5,thickness,error))*
      smoothstep(0.,.07,edge)*(1.-smoothstep(maxDist*.65,maxDist,hi));
    if(confidence>0.){
     hitColor=sceneColor.SampleLevel(linearClamp,hitUV,0).rgb;
     break;
    }
   }
   previousT=t;previousDelta=delta;
  }
 }
 if(confidence<.999&&probeEye.w>.5)probe=probeReflection(p,ray);
 // Count only accepted screen hits and probes that contribute to this pixel.
 diagnostic.y=confidence*weight>.001?1.:0.;
 diagnostic.z=probe.a*(1.-confidence)*weight>.001?1.:0.;
 return base+(probe.rgb-base)*((1.-confidence)*weight*probe.a)+
             (hitColor-base)*(confidence*weight);
}
float4 PS(Vertex v):SV_TARGET {
 float4 metadata,diagnostic;float z;
 return float4(traceReflection(v,metadata,z,diagnostic),1);
}
struct TemporalOutput {
 float4 color:SV_Target0;
 float4 history:SV_Target1;
 float4 surface:SV_Target2;
};
TemporalOutput temporalReflection(Vertex v,out float4 diagnostic) {
 TemporalOutput o;
 float3 base=sceneColor.SampleLevel(linearClamp,v.uv,0).rgb;
 float4 metadata;float z;
 float3 contribution=traceReflection(v,metadata,z,diagnostic)-base;
 if(probeRight.w>.5&&diagnostic.x>.5&&z>0.&&metadata.w>=0.) {
  float3 p=positionAt(v.uv,z);
  float3 world=probeEye.xyz+worldVector(p);
  float3 relative=world-previousEye.xyz;
  float3 oldView=float3(dot(relative,previousRight.xyz),dot(relative,previousUp.xyz),
                        dot(relative,previousForward.xyz));
  if(oldView.z>previousProjection.z) {
   float2 uv=float2(.5+.5*oldView.x/(oldView.z*previousProjection.x),
                    .5-.5*oldView.y*previousProjection.y/(oldView.z*previousProjection.x));
   if(all(uv>0.)&&all(uv<1.)) {
    int2 oldXY=clamp(int2(uv*dimensions.xy),int2(0,0),int2(dimensions.xy)-1);
    float4 old=previousReflection.Load(int3(oldXY,0));
    float4 oldSurface=previousSurface.Load(int3(oldXY,0));
    if(oldSurface.w>=0.&&abs(old.a-oldView.z)<max(.03,oldView.z*.015)&&
       dot(oldSurface.xyz,metadata.xyz)>.95&&abs(oldSurface.w-metadata.w)<.05) {
     float3 bounded=clamp(old.rgb,contribution-.10,contribution+.10);
     contribution=lerp(contribution,bounded,.60);
     diagnostic.w=1.;
    }
   }
  }
 }
 o.color=float4(max(base+contribution,0),1);
 o.history=float4(contribution,z);
 o.surface=metadata;
 return o;
}
TemporalOutput PSTemporal(Vertex v) {
 float4 diagnostic;return temporalReflection(v,diagnostic);
}
struct DiagnosticOutput {
 float4 color:SV_Target0;
 float4 history:SV_Target1;
 float4 surface:SV_Target2;
 float4 diagnostic:SV_Target3;
};
DiagnosticOutput PSOpticalDiagnostics(Vertex v) {
 DiagnosticOutput o;float4 diagnostic;
 TemporalOutput t=temporalReflection(v,diagnostic);
 o.color=t.color;o.history=t.history;o.surface=t.surface;o.diagnostic=diagnostic;
 return o;
}
)SSR";
}
