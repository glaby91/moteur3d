#version 450
layout(location=0) in vec2 uv;
layout(location=1) in vec3 normal;
layout(location=2) in vec3 world;
layout(location=3) flat in uint material;
layout(location=0) out vec4 result;
layout(set=0,binding=0,std140) uniform Frame {
 vec4 eye,forward,right,up,sun,sky;
 vec4 shadowBase,shadowRight,shadowUp,shadowDirection,shadowDualRight,shadowDualUp;
 vec4 materialProps[256], emission[256];
 vec4 lightPos[64],lightRgb[64],lightCone[64];
 vec4 misc;
 vec4 textureDetail[256];
 vec4 skyZenith,skyHorizon,skyWind,skyViewport;
 vec4 giOrigin,giInvSpan,giInfo;
 vec4 atmosphereInfo,fogPos[4],fogRgb[4],fogCone[4];
 vec4 shadowGlobal;
} f;
layout(set=0,binding=10,std430) readonly buffer RasterParity {
 vec4 diffuse[256],specular[256],glow[256];
 vec4 lightPos[256],lightRgb[256],lightCone[256];
 vec4 controls;
 float reflectionF0[256],authoredF0[256];
 uvec4 audit;
 uint grid[];
} p;

#ifdef CSE_Z_ESCARGOT_SPIRV
layout(location=4) flat in uint receiverId;
layout(set=1,binding=3) uniform sampler2D escargotLayer0;
layout(set=1,binding=4) uniform sampler2D escargotLayer1;
layout(set=1,binding=5) uniform sampler2D escargotLayer2;
layout(set=1,binding=6) uniform sampler2D escargotLayer3;
layout(set=1,binding=7,std430) readonly buffer EscargotReceiverMap { uint slots[]; } escargotReceiverMap;
layout(set=1,binding=8,std430) readonly buffer EscargotReceiverData { vec4 values[]; } escargotReceiverData;
vec4 sampleEscargot(vec3 worldPosition) {
 if(receiverId==0u || receiverId>=uint(escargotReceiverMap.slots.length())) return vec4(0.0);
 uint mapped=escargotReceiverMap.slots[receiverId];
 if(mapped==0u || mapped>4u) return vec4(0.0);
 uint slot=mapped-1u;
 vec4 plane=escargotReceiverData.values[slot*3u];
 vec4 viewport=escargotReceiverData.values[slot*3u+1u];
 vec2 uvScale=escargotReceiverData.values[slot*3u+2u].xy;
 if(abs(dot(worldPosition,plane.xyz)-plane.w)>0.003 ||
    viewport.x<=0.0 || viewport.y<=0.0 ||
    any(lessThanEqual(uvScale,vec2(0.0)))) return vec4(0.0);
 // Match DX11: sample the receiver's layer at this fragment's full-frame
 // pixel coordinate, scaled to the active optical viewport.
 vec2 opticalUv=(gl_FragCoord.xy/viewport.xy)*uvScale;
 vec2 texel=0.5/vec2(textureSize(escargotLayer0,0));
 opticalUv=clamp(opticalUv,texel,max(texel,uvScale-texel));
 if(slot==0u) return textureLod(escargotLayer0,opticalUv,0.0);
 if(slot==1u) return textureLod(escargotLayer1,opticalUv,0.0);
 if(slot==2u) return textureLod(escargotLayer2,opticalUv,0.0);
 return textureLod(escargotLayer3,opticalUv,0.0);
}
// DX11 uses dielectric F0 for glass and metallic F0 for opaque mirrors.
vec4 composeEscargot(vec3 base, vec3 worldPosition, vec3 surfaceNormal,float opacity,int m,float rough) {
 vec4 reflected=sampleEscargot(worldPosition);
 if(reflected.a<=0.00001)return vec4(base,opacity);
 float cosine=clamp(abs(dot(normalize(surfaceNormal),normalize(f.eye.xyz-worldPosition))),0.0,1.0);
 float grazing=pow(1.0-cosine,5.0);
 float authored=clamp(p.authoredF0[m],0.0,1.0);
 float dielectric=max(clamp(p.reflectionF0[m],0.0,1.0),authored);
 float metal=clamp(f.materialProps[m].x,0.0,1.0);
 float f0=max(dielectric,metal*.85);
 // Keep source alpha as a coverage mask; combine glass without losing reflection
 // when its authored transmission is high.
 float coverage=clamp(reflected.a,0.0,1.0);
 if(opacity<.999 && !((metal>=.8||authored>=.8)&&opacity>=.9&&rough<=.15)){
   float fresnel=(dielectric+(1.0-dielectric)*grazing)*coverage;
   float combined=fresnel+(1.0-fresnel)*opacity;
   return vec4((reflected.rgb*fresnel+base*opacity*(1.0-fresnel))/max(combined,.00001),combined);
 }
 return vec4(mix(base,reflected.rgb,(f0+(1.0-f0)*grazing)*coverage),opacity);
}
vec4 composeEscargotWater(vec3 base,vec3 worldPosition,float waterOpacity,float fresnelWater) {
 vec4 reflected=sampleEscargot(worldPosition);
 if(reflected.a<=0.00001) return vec4(base,waterOpacity);
 // DX11 Object 008 projected layers report full receiver coverage, including
 // the scene-clear color behind the captured geometry.
 const float coverage=1.0;
 float reflectionWeight=clamp(.22+.62*fresnelWater,0.0,1.0)*coverage;
 vec3 reflectedColor=mix(base,reflected.rgb,reflectionWeight);
 float reflectedOpacity=mix(waterOpacity,.62,clamp(fresnelWater*1.45,0.0,1.0)*coverage);
 return vec4(reflectedColor,reflectedOpacity);
}
#endif
layout(set=0,binding=1) uniform sampler2DArray albedo;
layout(set=0,binding=2) uniform sampler2DArray normalRough;
layout(set=0,binding=3) uniform sampler2D shadowMap;
layout(set=0,binding=9) uniform sampler2D shadowEdgeAtlas;
float zShadow005Depth(ivec2 tap){return texelFetch(shadowMap,tap,0).r*f.shadowDualUp.w;}
float zShadow005Bias(){return f.shadowDualUp.w>1.0?f.shadowDualUp.w/131070.0:0.0;}

layout(set=0,binding=4) uniform sampler2DArray preservedAlbedo;
layout(set=0,binding=5) uniform sampler2DArray preservedNormalRough;
layout(set=0,binding=6) uniform sampler3D giCurrent;
layout(set=0,binding=7) uniform sampler3D giNext;
const float pi=3.14159265;
// Conservative shared CPU-grid layout. Preserve source order and use the full
// reference loop for malformed, distant or dense cells.
bool lightRange(vec3 worldPosition,uint lightCount,out uint first,out uint count){
 first=0u;count=lightCount;
 const uint payload=4103u;
 if(p.audit.y<payload||p.audit.y>uint(p.grid.length())||
    any(isnan(worldPosition))||any(isinf(worldPosition))||any(greaterThan(abs(worldPosition),vec3(1.e6))))return false;
 vec3 inv=uintBitsToFloat(uvec3(p.grid[3],p.grid[4],p.grid[5]));
 vec3 q=floor(worldPosition*inv);
 if(any(isnan(q))||any(isinf(q))||any(greaterThan(abs(q),vec3(8000016.0))))return false;
 ivec3 cell=ivec3(q)-ivec3(p.grid[0],p.grid[1],p.grid[2]);
 if(any(lessThan(cell,ivec3(0)))||any(greaterThanEqual(cell,ivec3(16))))return false;
 uint id=uint(cell.x+16*(cell.y+16*cell.z));
 uint a=p.grid[6u+id],b=p.grid[7u+id],total=p.grid[4102u];
 if(b<a||b>total||total>1048576u||b-a>=lightCount*3u/4u||payload+(b+3u)/4u>p.audit.y)return false;
 first=a;count=b-a;return true;
}
float zShadow004Cell(ivec2 tap,float receiver,vec2 slope,float bias){
 uint tw=(uint(f.shadowDirection.w)+3u)/4u,th=(uint(f.shadowUp.w)+3u)/4u;
 uint tile=uint(tap.y/4)*tw+uint(tap.x/4);
 uint h=tile>>1u;
 vec4 meta=texelFetch(shadowEdgeAtlas,ivec2(int(h&511u),int(h>>9u)),0);
 uint comp=(tile&1u)*2u;
 uint mask=uint(meta[comp+1u]),bit=1u<<uint((tap.y&3)*4+(tap.x&3));
 if((mask&bit)!=0u){
   uint index=((tw*th+1023u)/1024u)*512u+uint(meta[comp])+uint(bitCount(mask&(bit-1u)));
   vec4 depths=texelFetch(shadowEdgeAtlas,ivec2(int(index&511u),int(index>>9u)),0);
   vec4 r=receiver+.25*vec4(-slope.x-slope.y,slope.x-slope.y,-slope.x+slope.y,slope.x+slope.y);
   return dot(step(r,depths+bias),vec4(.25));
 }
 return receiver<=zShadow005Depth(tap)+bias+zShadow005Bias()?1.0:0.0;
}
float zShadow005GlobalVisibility(vec3 q,float receiver,vec2 slope,float bias,float fineScale){
 if(f.shadowGlobal.w<2.0)return 1.0;
 vec2 sc=(vec2(dot(q,f.shadowRight.xyz),dot(q,f.shadowUp.xyz))-f.shadowGlobal.xy)/f.shadowGlobal.z+f.shadowGlobal.w*.5-.5;
 if(any(lessThan(sc,vec2(0)))||any(greaterThanEqual(sc,vec2(f.shadowGlobal.w-1.0))))return 1.0;
 ivec2 cell=ivec2(floor(sc));vec2 fracCoord=sc-vec2(cell);
 float visible=0.0;uint width=uint(f.shadowDirection.w),side=uint(f.shadowGlobal.w);
 bool powerOfTwo=(width&(width-1u))==0u;
 uint shift=uint(findMSB(width));
 for(int j=0;j<2;++j)for(int k=0;k<2;++k){
   ivec2 t=cell+ivec2(k,j);uint idx=uint(t.y)*side+uint(t.x);
   uvec2 packed;
   if(powerOfTwo)packed=uvec2(idx&(width-1u),idx>>shift);
   else packed=uvec2(idx%width,idx/width);
   float depth=zShadow005Depth(ivec2(int(packed.x),int(f.shadowUp.w)+int(packed.y)));
   float r=receiver+dot(slope,vec2(t)-sc)*(f.shadowGlobal.z*fineScale);
   visible+=(k!=0?fracCoord.x:1.0-fracCoord.x)*(j!=0?fracCoord.y:1.0-fracCoord.y)*(r<=depth+bias+zShadow005Bias()?1.0:0.0);
 }
 return .16+.84*clamp(visible,0.0,1.0);
}
float visibility(vec3 p, vec3 receiverN) {
 if(f.shadowUp.w<2.0) return 1.0;
 vec3 d=p-f.shadowBase.xyz;
 vec3 L=f.shadowDirection.xyz;
 float scale=f.shadowUp.w/(2.0*max(0.1,f.shadowBase.w));
 vec2 sc=vec2(dot(d,f.shadowRight.xyz),dot(d,f.shadowUp.xyz))*scale+vec2(f.shadowDirection.w,f.shadowUp.w)*0.5-0.5;
 ivec2 center=ivec2(floor(sc+0.5));
 bool fine=!(any(lessThan(center,ivec2(2))) || any(greaterThanEqual(center,ivec2(f.shadowDirection.w,f.shadowUp.w)-ivec2(2))));
 float dscene=f.shadowRight.w-dot(d,L);
 // L01: same receiver-plane PCF as the DX11/LumaTrace raster shader.
 float receiverDot=dot(receiverN,L);
 vec2 slope=vec2(0.0);
 float bias=0.095;
 if(abs(receiverDot)>0.05*length(receiverN)){
   slope=vec2(dot(receiverN,f.shadowDualRight.xyz),dot(receiverN,f.shadowDualUp.xyz))/(receiverDot*scale);
   bias=0.005+0.000002*abs(dscene);
 }
 float edge=min(min(sc.x,sc.y),min(f.shadowDirection.w-1.0-sc.x,f.shadowUp.w-1.0-sc.y));
 float fineWeight=f.shadowGlobal.w>1.0?clamp((edge-2.0)/8.0,0.0,1.0):(fine?1.0:0.0);
 if(!fine||fineWeight<=0.0)return zShadow005GlobalVisibility(d,dscene,slope,bias,scale);
 float fineResult;
 if(f.shadowDualRight.w>.5){
   ivec2 cell=ivec2(floor(sc));vec2 fractCoord=sc-vec2(cell);
   float value=0.0;
   for(int j=0;j<2;++j)for(int k=0;k<2;++k){
     ivec2 tap=cell+ivec2(k,j);vec2 delta=vec2(tap)-sc;
     float weight=(k!=0?fractCoord.x:1.0-fractCoord.x)*(j!=0?fractCoord.y:1.0-fractCoord.y);
     value+=weight*zShadow004Cell(tap,dscene+dot(slope,delta),slope,bias);
   }
   fineResult=.16+.84*clamp(value,0.0,1.0);
 }else{
 float factor=0.0, weightSum=0.0;
 for(int y=-1;y<=1;y++) for(int x=-1;x<=1;x++){
   ivec2 tap=center+ivec2(x,y);
   vec2 delta=vec2(tap)-sc;
   vec2 tent=max(vec2(0.0),vec2(1.5)-abs(delta));
   float weight=tent.x*tent.y;
   float stored=zShadow005Depth(tap);
   float receiverDepth=dscene+dot(slope,delta);
   factor+=weight*(receiverDepth<=stored+bias+zShadow005Bias()?1.0:0.0);
   weightSum+=weight;
 }
 fineResult=0.16+0.84*factor/max(weightSum,0.0001);
 }
 return fineWeight>=1.0?fineResult:mix(zShadow005GlobalVisibility(d,dscene,slope,bias,scale),fineResult,fineWeight);
}
void main() {
 int m=int(material);
 vec3 base;
 vec4 nm;
 vec2 tx=dFdx(uv),ty=dFdy(uv);
 vec3 dx=dFdx(world),dy=dFdy(world);
 float protectedLayer=f.textureDetail[m].x;
 if(protectedLayer<0.0) {
   base=textureGrad(albedo,vec3(uv,float(m)),tx,ty).rgb;
   nm=textureGrad(normalRough,vec3(uv,float(m)),tx,ty);
 } else {
   base=textureGrad(preservedAlbedo,vec3(uv,protectedLayer),tx,ty).rgb;
   nm=textureGrad(normalRough,vec3(uv,float(m)),tx,ty);
 }
 vec3 n=normalize(normal);
 bool poolWater=f.textureDetail[m].y>0.5;
 if(poolWater && n.y>0.75){
   float waveA=sin(world.x*2.1+world.z*.75);
   float waveB=cos(world.z*2.8-world.x*.45);
   n=normalize(n+vec3(.028*waveA,0.0,.025*waveB));
   base=mix(base,vec3(.055,.38,.55),.62);
 }
 // Only compute tangent basis if a normal map exists.
 if(f.materialProps[m].w>0.5&&(p.audit.x&4u)==0u) {
   float det=tx.x*ty.y-tx.y*ty.x;
   float uvScale2=dot(tx,tx)*dot(ty,ty);
   if(uvScale2>1e-30 && det*det>1e-10*uvScale2) {
     float handed=det<0.0?-1.0:1.0;
     vec3 t=(dx*ty.y-dy*tx.y)*handed;
     vec3 rawB=(dy*tx.x-dx*ty.x)*handed;
     t-=n*dot(n,t);
     float t2=dot(t,t);
     if(t2>1e-30){
       t*=inversesqrt(t2);vec3 bitangentAxis=cross(n,t);
       vec3 b=normalize(bitangentAxis)*(dot(bitangentAxis,rawB)<0.0?-1.0:1.0);
       vec3 detail=normalize(nm.xyz*2.0-1.0);detail.xy*=1.25;
       n=normalize(mat3(t,b,n)*detail);
     }
   }
 }
 vec3 L=normalize(f.sun.xyz);
 float ndotl=max(dot(n,L),0.0);
 // Derivatives must run before the optional divergent visibility branch.
 vec3 receiverN=cross(dx,dy);
 // Reference DX11 solar specular is not strictly gated by N.L.
 float shade=1.0;
 if(f.sun.w>0.0&&(p.audit.x&2u)==0u)shade=visibility(world,receiverN);
 bool balanced=p.controls.x>.5;
 float hemi=clamp(n.y*.5+.5,0.0,1.0);
 float zmMetal=f.textureDetail[m].z,zmDiffuse=f.textureDetail[m].w;
 vec3 diffuseBase=base*zmDiffuse;
 vec3 terms=p.diffuse[m].xyz;
 uint authoredRaster=uint(p.diffuse[m].w);
 float ambientEnergy=(terms.x+terms.y*f.sun.w)*mix(.86,1.10,hemi);
 float sunEnergy=terms.z*ndotl*shade*f.sun.w;
 if(balanced){
   float ambientBase=(authoredRaster&1u)!=0u?terms.x:.055;
   float ambientDay=(authoredRaster&2u)!=0u?terms.y:.280;
   float sunScale=(authoredRaster&4u)!=0u?terms.z:.88;
   ambientEnergy=(ambientBase+ambientDay*f.sun.w)*mix(.77,1.03,hemi);
   sunEnergy=sunScale*ndotl*clamp((shade-.16)/.84,0.0,1.0)*f.sun.w;
 }
 float environmentEnergy=ambientEnergy;
 vec3 color=diffuseBase*(ambientEnergy+sunEnergy)+base*p.glow[m].rgb*p.glow[m].a;
 color+=f.emission[m].rgb*max(0.0,f.emission[m].a);
 color+=vec3(4.0,5.0,7.0)/255.0*(1.0-f.sun.w);
 vec3 V=normalize(f.eye.xyz-world);
 float rough=nm.a;
 if(zmMetal>0.0)rough=clamp(rough*f.materialProps[m].y,.04,1.0);
 float power=p.specular[m].y;
 if(p.specular[m].z>.5)power=clamp(2.0/max(rough*rough,.0001)-2.0,8.0,80.0);
 float metal=f.materialProps[m].x;
 float grazing=1.0-clamp(dot(V,n),0.0,1.0),g2=grazing*grazing;
 float fresnel=g2*g2*grazing;
 vec3 tint=mix(vec3(178.0,202.0,214.0)/255.0,clamp(base*1.2,0.0,1.0),metal);
 if(balanced){
   tint=mix(vec3(.04),clamp(base,0.0,1.0),metal);
   tint=mix(tint,vec3(.24,.26,.28),clamp((1.0-f.materialProps[m].z)*1.8,0.0,1.0));
 }
 float specFactor=.88+.22*fresnel;
 if(f.sun.w>0.0&&p.specular[m].x>0.0){
   float spec=pow(clamp(dot(V,reflect(-L,n)),0.0,1.0),power)*p.specular[m].x*shade*f.sun.w;
   color+=tint*spec*specFactor;
 }
 bool localSpecEligible=poolWater||f.materialProps[m].z<.65||rough<.14||(metal>.08&&rough<.50);
 int lightCount=clamp(int(p.controls.w),0,256);
 // VLK-R007: material-dependent specular constants are invariant across lights.
 float pointPower=(authoredRaster&16u)!=0u?power:clamp(power,8.0,120.0);
 float pointStrength=(authoredRaster&8u)!=0u?p.specular[m].x:max(p.specular[m].x,.035);
 uint lightFirst,lightCandidates;
 bool indexed=lightRange(world,uint(lightCount),lightFirst,lightCandidates);
 for(uint j=0u;j<lightCandidates;j++){
   uint i=j;
   if(indexed){
     uint at=lightFirst+j;
     i=(p.grid[4103u+(at>>2u)]>>((at&3u)*8u))&255u;
     if(i>=uint(lightCount))continue;
   }
   vec3 delta=p.lightPos[i].xyz-world;
   float radius=p.lightPos[i].w;
   if(radius<=0.0||any(greaterThan(abs(delta),vec3(radius))))continue;
   float ds=dot(delta,delta);
   if(ds>=radius*radius||ds<=1e-8)continue;
   if(!localSpecEligible&&dot(n,delta)<=0.0)continue;
   float dist=sqrt(ds);
   vec3 toLight=delta/dist;
   float edge=1.0-dist/radius;
   float beam=p.lightCone[i].w<0.0?1.0:clamp((dot(p.lightCone[i].xyz,-toLight)-p.lightCone[i].w)*4.0,0.0,1.0);
   float energy=edge*edge*p.lightRgb[i].a*.27*beam;
   vec3 localIrradiance=p.lightRgb[i].rgb*energy*max(0.0,dot(n,toLight));
   color+=(balanced?base*localIrradiance:localIrradiance)*zmDiffuse;
   if(localSpecEligible&&energy!=0.0){
      float pointSpec=pow(clamp(dot(V,reflect(-toLight,n)),0.0,1.0),pointPower)*pointStrength*energy;
      color+=tint*p.lightRgb[i].rgb*pointSpec*specFactor;
   }
 }
 if(f.giInfo.x>.5){
   vec3 probePos=clamp((world-f.giOrigin.xyz)*f.giInvSpan.xyz,vec3(0.0),vec3(1.0));
   vec3 irradiance=max(mix(texture(giCurrent,probePos),texture(giNext,probePos),f.giInfo.y).rgb,vec3(0.0));
   color+=diffuseBase*(irradiance-ambientEnergy);
   if(zmMetal>0.0)environmentEnergy=dot(irradiance,vec3(.2126,.7152,.0722));
 }
 if(zmMetal>0.0){
   vec3 v=V;
   float r=rough;
   float reflectedY=2.0*clamp(dot(n,v),0.0,1.0)*n.y-v.y;
   float directional=1.0+0.55*(1.0-r*r)*clamp(reflectedY,-1.0,1.0);
   color+=base*(zmMetal*max(environmentEnergy,0.0)*directional);
 }
 if(p.controls.z>.5){
   vec3 positive=max(color,vec3(0.0));
   color=positive/(1.0+.70*max(positive-.64,vec3(0.0)));
 }
 if(balanced){
   vec3 positive=max(color,vec3(0.0));
   float lum=dot(positive,vec3(.2126,.7152,.0722));
   float adjusted=lum*p.controls.y;
   float compressed=adjusted/(1.0+.70*max(adjusted-.63,0.0));
   color=positive*(compressed/max(lum,.000001));
 }
 if(poolWater){
   vec3 v=V;
   float incidence=1.0-clamp(dot(n,v),0.0,1.0);
   float fresnelWater=.02+.98*pow(incidence,5.0);
   float stripe=pow(clamp(.5+.5*sin(world.x*1.4+world.z*.37),0.0,1.0),14.0);
   color=mix(color,vec3(.24,.57,.69),.07+fresnelWater*.20);
   color+=vec3(.19,.32,.37)*stripe*(.025+.13*fresnelWater);
   float opacity=mix(.08,.24,clamp(fresnelWater*1.75,0.0,1.0));
   #ifdef CSE_Z_ESCARGOT_SPIRV
   vec4 waterLayer=composeEscargotWater(color,world,opacity,fresnelWater);
   color=waterLayer.rgb;
   opacity=waterLayer.a;
   #endif
   const float authoredTransmission=1.0-clamp(f.materialProps[m].z,0.0,1.0);
   opacity=1.0-authoredTransmission*(1.0-opacity);
   if(f.misc.y<.5){
     color=color/(color+vec3(1.0));
     color=pow(max(color,vec3(0.0)),vec3(1.0/2.2));
   }else color=max(color,vec3(0.0));
   result=vec4(color,opacity);
   return;
 }

 float outputOpacity=clamp(f.materialProps[m].z,0.0,1.0);
 #ifdef CSE_Z_ESCARGOT_SPIRV
 vec4 optical=composeEscargot(color,world,n,outputOpacity,m,rough);
 color=optical.rgb;outputOpacity=optical.a;
 #endif
 if(f.misc.y<0.5){
   // Original Vulkan: legacy UNORM framebuffer, old tone/gamma path.
   color=color/(color+vec3(1.0));
   color=pow(max(color,vec3(0.0)),vec3(1.0/2.2));
 }else{
   // DX11 parity experiment: DX11 color RTV is sRGB, and its default
   // shader emits LINEAR lighting with no manual gamma/pow.
   // The Vulkan _SRGB attachment performs the encode exactly once.
   color=max(color,vec3(0.0));
 }
 // Match DX11 authored opacity, including a fully transparent material.
 result=vec4(color,outputOpacity);
}
