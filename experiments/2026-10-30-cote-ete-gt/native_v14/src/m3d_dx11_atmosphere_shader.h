#pragma once
namespace m3d::dx11::shaders::atmosphere {
inline constexpr char code[]=R"(
cbuffer Fog : register(b2) {
 float4 eye,forward,right,up,sun,shadowBase,shadowRight,shadowUp;
 float4 dimensions,settings;
 float4 lightPos[4],lightRgb[4],lightCone[4];
 float4 rainSettings,fogSettings;
};
#ifdef ZATM_MSAA
Texture2DMS<float> depthTex : register(t0);
float rawDepth(int2 p){return depthTex.Load(p,0);}
#else
Texture2D<float> depthTex : register(t0);
float rawDepth(int2 p){return depthTex.Load(int3(p,0));}
#endif
Texture2D<float> shadowTex : register(t1);
float4 VS(uint id:SV_VertexID):SV_Position{
 return float4(id==2?3:-1,id==1?3:-1,0,1);
}
float zAt(int2 p){
 float d=rawDepth(clamp(p,int2(0,0),int2(dimensions.xy)-1));
 return .08*10000/max(.08,10000-d*(10000-.08));
}
float sunVisible(float3 p){
 if(settings.w<2)return 0;
 float3 q=p-shadowBase.xyz;
 float2 xy=float2(dot(q,shadowRight.xyz),dot(q,shadowUp.xyz))*(settings.w/(2*max(.1,shadowBase.w)))+float2(sun.w,settings.w)*.5-.5;
 int2 at=int2(round(xy));
 if(any(at<0)||any(at>=int2(sun.w,settings.w)))return 0;
 return shadowRight.w-dot(q,sun.xyz)<=shadowTex.Load(int3(at,0))*shadowUp.w+.12?1:0;
}

// Bruit compact dans l'espace monde : nul au bord de chaque cellule.
// Le hash ne change jamais avec le temps ni avec les pixels de l'ecran.
float grain(float3 p,float cellSize){
 float3 g=p/cellSize;
 float3 v=(frac(g)-.5)/.38;
 float b=saturate(1-dot(v,v));
 if(b<=0)return 0;
 uint3 cell=asuint(int3(floor(g)));
 uint h=(cell.x*73856093u)^(cell.y*19349663u)^(cell.z*83492791u);
 h^=h>>16;h*=0x7feb352du;h^=h>>15;
 return (h&3u)==0u?b*b:0;
}
float3 dustLayer(float3 ray,float visibleDistance,float distance,float cellSize){
 if(visibleDistance<=distance)return 0;
 float footprint=2*distance*right.w/dimensions.x;
 float aa=smoothstep(1,2.5,.76*cellSize/max(.00001,footprint));
 if(aa<=0)return 0;
 float3 p=eye.xyz+ray*distance;
 float g=grain(p,cellSize)*aa*smoothstep(0,.25,visibleDistance-distance);
 [branch] if(g<=0)return 0;
 float3 illumination=0;
 [branch] if(settings.y>.001)illumination+=float3(1,.9,.75)*(1.5*settings.y*sunVisible(p));
 [unroll]for(int k=0;k<4;++k){
   float3 delta=lightPos[k].xyz-p;float radius=lightPos[k].w;
   float d2=dot(delta,delta);
   [branch]if(lightRgb[k].w>0&&radius>0&&d2<radius*radius){
     float fade=saturate(1-sqrt(d2)/radius);
     float beam=lightCone[k].w<0.0?1.0:saturate((dot(lightCone[k].xyz,-delta/max(sqrt(d2),.0001))-lightCone[k].w)*4.0);
     illumination+=lightRgb[k].rgb*(lightRgb[k].w*fade*fade*beam);
   }
 }
 return g*illumination;
}
uint rainHash(uint2 p){
 uint h=p.x*73856093u ^ p.y*19349663u;
 h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;return h^(h>>16);
}
float rainLayer(float2 pixel,float visible,float cellSize,float speed,float distance){
 if(visible<=distance)return 0.0;
 float2 p=pixel*(768.0/dimensions.y);
 p.x+=p.y*.22;p.y-=rainSettings.y*speed;p/=cellSize;
 int2 cell=int2(floor(p));float2 q=frac(p);
 uint h=rainHash(asuint(cell));
 float selectDrop=float(h&65535u)/65535.0;
 if(selectDrop>rainSettings.x*.72)return 0.0;
 uint detail=rainHash(asuint(cell)+uint2(17u,53u));
 float rx=float((h>>16)&65535u)/65535.0;
 float ry=float(detail&65535u)/65535.0;
 float shape=float((detail>>16)&65535u)/65535.0;
 float cy=.33+.34*ry;
 float halfLength=.12+.19*shape;
 float along=(q.y-cy)/halfLength;
 if(abs(along)>=1.0)return 0.0;
 float across=abs(q.x-(.18+.64*rx)-(q.y-cy)*(.08*(ry-.5)));
 float width=(.65+.55*ry)/cellSize;
 width*=.72+.28*(along*.5+.5);
 float edge=1.0-smoothstep(0.0,width,across);
 float taper=1.0-along*along;
 return edge*taper*taper*(.5+.5*shape)*smoothstep(distance,distance+.35,visible);
}
float3 rainLight(float3 ray){
 float3 p=eye.xyz+ray*4.0;
 float3 light=float3(1.0,1.0,1.0)*(.20+.65*clamp(settings.y,0.0,1.0));
 for(int k=0;k<4;++k){
   float3 delta=lightPos[k].xyz-p;float radius=lightPos[k].w;
   float d2=dot(delta,delta);
   if(lightRgb[k].w>0.0&&radius>0.0&&d2<radius*radius){
     float d=sqrt(max(d2,.000001));
     float fade=clamp(1.0-d/radius,0.0,1.0);
     float beam=lightCone[k].w<0.0?1.0:clamp((dot(lightCone[k].xyz,-delta/d)-lightCone[k].w)*4.0,0.0,1.0);
     light+=lightRgb[k].xyz*(lightRgb[k].w*fade*fade*beam);
   }
 }
 return clamp(light,float3(0.0,0.0,0.0),float3(1.4,1.4,1.4));
}
// Four front-to-back samples of an exponential height medium. RGB is
// premultiplied in-scattering, alpha is the extinction of the scene behind it.
float4 heightFog(float3 ray,float visibleDistance){
 if(fogSettings.x<=0 || visibleDistance<=0)return 0;
 float distance=min(visibleDistance,240.0), ds=distance*.25;
 float transmission=1;float3 scatter=0;
 float day=saturate(fogSettings.w);
 float phase=.18+.32*pow(saturate(dot(ray,sun.xyz)),8);
 [unroll]for(int i=0;i<4;++i){
   float3 p=eye.xyz+ray*((i+.5)*ds);
   float sigma=fogSettings.x*exp(clamp(-(p.y-fogSettings.y)*fogSettings.z,-8.0,2.0))*(1.15-.35*day);
   float alpha=1-exp(-sigma*ds);
   float3 light=lerp(float3(.025,.035,.065),float3(.38,.48,.62),day);
   float visibleSun=settings.w<2?1:sunVisible(p);
   light+=float3(1,.9,.75)*(day*phase*visibleSun);
   [unroll]for(int k=0;k<4;++k){
     float3 delta=lightPos[k].xyz-p;float radius=lightPos[k].w;
     float d2=dot(delta,delta);
     if(lightRgb[k].w>0 && radius>0 && d2<radius*radius){
       float d=sqrt(max(d2,.000001)), fade=saturate(1-d/radius);
       float cone=lightCone[k].w<0?1:saturate((dot(lightCone[k].xyz,-delta/d)-lightCone[k].w)*4);
       light+=lightRgb[k].rgb*(lightRgb[k].w*fade*fade*cone*.35);
     }
   }
   scatter+=transmission*alpha*light;
   transmission*=1-alpha;
 }
 return float4(scatter,1-transmission);
}
float4 CompositePS(float4 position:SV_Position):SV_Target{
 float2 uv=position.xy/dimensions.xy;
 float2 ndc=float2(2*uv.x-1,1-2*uv.y);
 float3 ray=normalize(forward.xyz+right.xyz*ndc.x*right.w+up.xyz*ndc.y*right.w/forward.w);
 float visibleDistance=zAt(int2(position.xy))/max(.05,dot(ray,forward.xyz));
 float3 dust=0;
 if(settings.x>0) dust=dustLayer(ray,visibleDistance,2.5,.06)+dustLayer(ray,visibleDistance,6.5,.14);
 dust=clamp(dust*(settings.x*.116),0,.00077);
 float rain=0;
 if(rainSettings.x>0){
   rain=rainLayer(position.xy,visibleDistance,22,320,2.2)*.075+
        rainLayer(position.xy,visibleDistance,38,205,6.0)*.045;
 }
 float4 fog=heightFog(ray,visibleDistance);
 return float4(fog.rgb+dust+(rain>0.0?rainLight(ray)*rain:float3(0,0,0)),fog.a);
}
)";
}
