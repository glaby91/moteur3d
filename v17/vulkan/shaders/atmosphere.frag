#version 450
layout(location=0) out vec4 result;
layout(set=0,binding=0,std140) uniform Frame {
 vec4 eye,forward,right,up,sun,sky;
 vec4 shadowBase,shadowRight,shadowUp,shadowDirection,shadowDualRight,shadowDualUp;
 vec4 materialProps[256],emission[256],lightPos[64],lightRgb[64],lightCone[64],misc,textureDetail[256];
 vec4 skyZenith,skyHorizon,skyWind,skyViewport,giOrigin,giInvSpan,giInfo;
 vec4 atmosphereInfo,fogPos[4],fogRgb[4],fogCone[4],shadowGlobal,fogSettings;
} f;
layout(set=0,binding=3) uniform sampler2D shadowMap;
#ifdef ZATM_MSAA
layout(input_attachment_index=0,set=0,binding=8) uniform subpassInputMS depthInput;
#else
layout(input_attachment_index=0,set=0,binding=8) uniform subpassInput depthInput;
#endif
float sunVisible(vec3 p){
 if(f.shadowUp.w<2.0)return 0.0;
 vec3 q=p-f.shadowBase.xyz;
 float size=f.shadowUp.w;
 vec2 xy=vec2(dot(q,f.shadowRight.xyz),dot(q,f.shadowUp.xyz))*(size/(2.0*max(.1,f.shadowBase.w)))+vec2(f.shadowDirection.w,size)*.5-.5;
 ivec2 at=ivec2(round(xy));
 if(any(lessThan(at,ivec2(0)))||any(greaterThanEqual(at,ivec2(f.shadowDirection.w,size))))return 0.0;
 return f.shadowRight.w-dot(q,f.shadowDirection.xyz)<=texelFetch(shadowMap,at,0).r*f.shadowDualUp.w+.12?1.0:0.0;
}

// Meme noyau que DX11/LumaTrace : deux couches et grain compact fixe dans le monde.
float grain(vec3 p,float cellSize){
 vec3 g=p/cellSize,v=(fract(g)-.5)/.38;
 float b=clamp(1.0-dot(v,v),0.0,1.0);
 if(b<=0.0)return 0.0;
 uvec3 cell=uvec3(ivec3(floor(g)));
 uint h=(cell.x*73856093u)^(cell.y*19349663u)^(cell.z*83492791u);
 h^=h>>16;h*=0x7feb352du;h^=h>>15;
 return (h&3u)==0u?b*b:0.0;
}
vec3 dustLayer(vec3 ray,float visibleDistance,float distance,float cellSize){
 if(visibleDistance<=distance)return vec3(0);
 float footprint=2.0*distance*f.right.w/f.skyViewport.x;
 float aa=smoothstep(1.0,2.5,.76*cellSize/max(.00001,footprint));
 if(aa<=0.0)return vec3(0);
 vec3 p=f.eye.xyz+ray*distance;
 float g=grain(p,cellSize)*aa*smoothstep(0.0,.25,visibleDistance-distance);
 if(g<=0.0)return vec3(0);
 vec3 illumination=vec3(0);
 if(f.sun.w>.001)illumination+=vec3(1,.9,.75)*(1.5*f.sun.w*sunVisible(p));
 for(int k=0;k<4;++k){
   vec3 delta=f.fogPos[k].xyz-p;float radius=f.fogPos[k].w;
   float d2=dot(delta,delta);
   if(f.fogRgb[k].w>0.0&&radius>0.0&&d2<radius*radius){
     float fade=clamp(1.0-sqrt(d2)/radius,0.0,1.0);
     float beam=f.fogCone[k].w<0.0?1.0:clamp((dot(f.fogCone[k].xyz,-delta/max(sqrt(d2),.0001))-f.fogCone[k].w)*4.0,0.0,1.0);
     illumination+=f.fogRgb[k].rgb*(f.fogRgb[k].w*fade*fade*beam);
   }
 }
 return g*illumination;
}
uint rainHash(uvec2 p){
 uint h=p.x*73856093u ^ p.y*19349663u;
 h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;return h^(h>>16);
}
float rainLayer(vec2 pixel,float visible,float cellSize,float speed,float distance){
 if(visible<=distance)return 0.0;
 vec2 p=pixel*(768.0/f.skyViewport.y);
 p.x+=p.y*.22;p.y-=f.atmosphereInfo.w*speed;p/=cellSize;
 ivec2 cell=ivec2(floor(p));vec2 q=fract(p);
 uint h=rainHash(uvec2(cell));
 float selectDrop=float(h&65535u)/65535.0;
 if(selectDrop>f.atmosphereInfo.z*.72)return 0.0;
 uint detail=rainHash(uvec2(cell)+uvec2(17u,53u));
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
vec3 rainLight(vec3 ray){
 vec3 p=f.eye.xyz+ray*4.0;
 vec3 light=vec3(1.0,1.0,1.0)*(.20+.65*clamp(f.sun.w,0.0,1.0));
 for(int k=0;k<4;++k){
   vec3 delta=f.fogPos[k].xyz-p;float radius=f.fogPos[k].w;
   float d2=dot(delta,delta);
   if(f.fogRgb[k].w>0.0&&radius>0.0&&d2<radius*radius){
     float d=sqrt(max(d2,.000001));
     float fade=clamp(1.0-d/radius,0.0,1.0);
     float beam=f.fogCone[k].w<0.0?1.0:clamp((dot(f.fogCone[k].xyz,-delta/d)-f.fogCone[k].w)*4.0,0.0,1.0);
     light+=f.fogRgb[k].xyz*(f.fogRgb[k].w*fade*fade*beam);
   }
 }
 return clamp(light,vec3(0.0,0.0,0.0),vec3(1.4,1.4,1.4));
}
// Four front-to-back samples of an exponential height medium. RGB is
// premultiplied in-scattering, alpha is the extinction of the scene behind it.
vec4 heightFog(vec3 ray,float visibleDistance){
 if(f.fogSettings.x<=0.0||visibleDistance<=0.0)return vec4(0);
 float distance=min(visibleDistance,240.0),ds=distance*.25;
 float transmission=1.0;vec3 scatter=vec3(0);
 float day=clamp(f.fogSettings.w,0.0,1.0);
 float phase=.18+.32*pow(clamp(dot(ray,f.sun.xyz),0.0,1.0),8.0);
 for(int i=0;i<4;++i){
   vec3 p=f.eye.xyz+ray*((float(i)+.5)*ds);
   float sigma=f.fogSettings.x*exp(clamp(-(p.y-f.fogSettings.y)*f.fogSettings.z,-8.0,2.0))*(1.15-.35*day);
   float alpha=1.0-exp(-sigma*ds);
   vec3 light=mix(vec3(.025,.035,.065),vec3(.38,.48,.62),day);
   float visibleSun=f.shadowUp.w<2.0?1.0:sunVisible(p);
   light+=vec3(1,.9,.75)*(day*phase*visibleSun);
   for(int k=0;k<4;++k){
     vec3 delta=f.fogPos[k].xyz-p;float radius=f.fogPos[k].w,d2=dot(delta,delta);
     if(f.fogRgb[k].w>0.0&&radius>0.0&&d2<radius*radius){
       float d=sqrt(max(d2,.000001)),fade=clamp(1.0-d/radius,0.0,1.0);
       float cone=f.fogCone[k].w<0.0?1.0:clamp((dot(f.fogCone[k].xyz,-delta/d)-f.fogCone[k].w)*4.0,0.0,1.0);
       light+=f.fogRgb[k].rgb*(f.fogRgb[k].w*fade*fade*cone*.35);
     }
   }
   scatter+=transmission*alpha*light;transmission*=1.0-alpha;
 }
 return vec4(scatter,1.0-transmission);
}
void main(){
#ifdef ZATM_MSAA
 float depth=subpassLoad(depthInput,0).r;
#else
 float depth=subpassLoad(depthInput).r;
#endif
 vec2 uv=gl_FragCoord.xy/f.skyViewport.xy;
 vec2 ndc=vec2(2.0*uv.x-1.0,1.0-2.0*uv.y);
 vec3 ray=normalize(f.forward.xyz+f.right.xyz*ndc.x*f.right.w+f.up.xyz*ndc.y*f.right.w/f.forward.w);
 float z=.08*10000.0/max(.08,10000.0-depth*(10000.0-.08));
 float visibleDistance=z/max(.05,dot(ray,f.forward.xyz));
 vec3 dust=vec3(0);
 if(f.atmosphereInfo.x>0.0) dust=dustLayer(ray,visibleDistance,2.5,.06)+dustLayer(ray,visibleDistance,6.5,.14);
 dust=clamp(dust*(f.atmosphereInfo.x*.116),vec3(0),vec3(.00077));
 // Le mode UNORM historique est deja en espace affiche; borne 1% preservee.
 if(f.misc.y<.5)dust*=12.92;
 float rain=0.0;
 if(f.atmosphereInfo.z>0.0){
   rain=rainLayer(gl_FragCoord.xy,visibleDistance,22.0,320.0,2.2)*.075+
        rainLayer(gl_FragCoord.xy,visibleDistance,38.0,205.0,6.0)*.045;
 }
 vec4 fog=heightFog(ray,visibleDistance);
 result=vec4(fog.rgb+dust+(rain>0.0?rainLight(ray)*rain:vec3(0)),fog.a);
}
