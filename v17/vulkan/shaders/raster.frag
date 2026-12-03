#version 450
layout(location=0) in vec2 uv;
layout(location=1) in vec3 normal;
layout(location=2) in vec3 world;
layout(location=3) flat in uint material;
layout(location=4) flat in uint lt2PrimitiveId;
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
 uvec4 lt2Bounds,lt2IndexBounds,lt2Controls;
} f;
layout(set=0,binding=1) uniform sampler2DArray albedo;
layout(set=0,binding=2) uniform sampler2DArray normalRough;
layout(set=0,binding=3) uniform sampler2D shadowMap;
layout(set=0,binding=9) uniform sampler2D shadowEdgeAtlas;
float zShadow005Depth(ivec2 tap){return texelFetch(shadowMap,tap,0).r*f.shadowDualUp.w;}
float zShadow005Bias(){return f.shadowDualUp.w>1.0?f.shadowDualUp.w/131070.0:0.0;}
layout(set=0,binding=10,std430) readonly buffer RasterParity {
 vec4 diffuse[256],specular[256],glow[256];
 vec4 lightPos[256],lightRgb[256],lightCone[256];
 vec4 controls;
} p;
layout(set=0,binding=4) uniform sampler2DArray preservedAlbedo;
layout(set=0,binding=5) uniform sampler2DArray preservedNormalRough;
layout(set=0,binding=6) uniform sampler3D giCurrent;
layout(set=0,binding=7) uniform sampler3D giNext;
layout(set=0,binding=30,std430) readonly buffer Lt2Map { uint lt2Map[]; };
layout(set=0,binding=31,std430) readonly buffer Lt2Radiance { vec4 lt2Radiance[]; };
layout(set=0,binding=32,std430) readonly buffer Lt2Geometry { uint lt2GeometryWords[]; };
layout(set=0,binding=33,std430) readonly buffer Lt2Indices { uint lt2Indices[]; };
layout(set=0,binding=34,std430) readonly buffer Lt2State { uvec4 lt2State[]; };
layout(set=0,binding=35,std430) readonly buffer Lt2SampleState { uint lt2SampleState[]; };
layout(set=0,binding=36,std430) readonly buffer Lt2CenterRadiance { vec4 lt2CenterRadiance[]; };
const float pi=3.14159265;

bool lt2Position(uint id,out vec3 p){
 uint index=id;p=vec3(0.0);uint flags=f.lt2IndexBounds.z;
 if((flags&1u)!=0u){if(id>=f.lt2IndexBounds.x)return false;index=lt2Indices[id];}
 if(index>=f.lt2Bounds.w||index>=12000000u)return false;
 uint address=index*((flags&4u)!=0u?4u:9u);
 p=uintBitsToFloat(uvec3(lt2GeometryWords[address],lt2GeometryWords[address+1u],lt2GeometryWords[address+2u]));
 return !any(isnan(p))&&!any(isinf(p));
}
bool lt2Barycentric(uint id,vec3 world,out vec3 bary){
 bary=vec3(0.0);if(id>=f.lt2Bounds.x||id>=4000000u)return false;
 vec3 a,b,c;if(!lt2Position(id*3u,a)||!lt2Position(id*3u+1u,b)||!lt2Position(id*3u+2u,c))return false;
 vec3 e0=b-a,e1=c-a,q=world-a;float aa=dot(e0,e0),ab=dot(e0,e1),bb=dot(e1,e1);
 float qa=dot(q,e0),qb=dot(q,e1),den=aa*bb-ab*ab;
 if(isnan(den)||isinf(den)||den<=1.e-7*aa*bb||den<=0.0)return false;
 float v=(bb*qa-ab*qb)/den,w=(aa*qb-ab*qa)/den;vec3 raw=vec3(1.0-v-w,v,w);
 if(any(isnan(raw))||any(isinf(raw)))return false;
 bary=max(raw,vec3(0.0));float total=bary.x+bary.y+bary.z;
 if(total<=1.e-8)return false;bary/=total;return true;
}
vec3 lt2Interpolate(vec3 bary,vec3 center,vec3 v0,vec3 v1,vec3 v2){
 vec3 blend=v0*bary.x+v1*bary.y+v2*bary.z,mean=(v0+v1+v2)/3.0;
 float bubble=clamp(27.0*bary.x*bary.y*bary.z,0.0,1.0);
 vec3 lo=min(center,min(v0,min(v1,v2))),hi=max(center,max(v0,max(v1,v2)));
 return clamp(blend+bubble*(center-mean),lo,hi);
}
bool lt2Corner(uint id,uint sampleId,vec3 center,out vec3 value){
 value=center;if(sampleId==0xffffffffu)return true;
 if(sampleId>=f.lt2Bounds.z)return false;
 uint state=lt2SampleState[sampleId],owner=state&0x003fffffu,weight=state>>22u;
 if(owner>=f.lt2Bounds.x||weight>8u)return false;
 vec3 base=owner==id?center:lt2CenterRadiance[owner].rgb;
 if(any(isnan(base))||any(isinf(base)))return false;
 if(weight>0u){vec3 sampleValue=lt2Radiance[sampleId].rgb;
   if(any(isnan(sampleValue))||any(isinf(sampleValue)))return false;
   base=mix(base,sampleValue,float(weight)*.125);}
 value=base;return true;
}
vec3 lt2Quad(vec3 bary,uint own,vec3 v0,vec3 v1,vec3 v2,vec3 v3){
 if(own==0u)return mix(mix(v0,v1,bary.y),mix(v2,v3,bary.y),bary.z);
 if(own==1u)return mix(mix(v1,v2,bary.z),mix(v0,v3,bary.z),bary.x);
 return mix(mix(v2,v0,bary.x),mix(v1,v3,bary.x),bary.y);
}
vec3 lt2Diffuse(uint id,vec3 world,vec3 center){
 if(f.misc.z<.5||id>=f.lt2Bounds.x||id>=lt2Map.length()||any(isnan(center))||any(isinf(center)))return center;
 uint candidate=lt2Map[id];if(candidate==0u||candidate>f.lt2Bounds.y)return center;
 uvec4 slots=lt2State[candidate-1u];vec3 v0,v1,v2;
 if(!lt2Corner(id,slots.x,center,v0)||!lt2Corner(id,slots.y,center,v1)||!lt2Corner(id,slots.z,center,v2))return center;
 if((slots.w&0x80000000u)!=0u){
   uint own=(slots.w>>24u)&3u,sampleId=slots.w&0x00ffffffu;vec3 v3,bary;
   if((slots.w&0xfc000000u)!=0x80000000u||own>=3u||sampleId>=f.lt2Bounds.z||
      !lt2Corner(id,sampleId,center,v3)||!lt2Barycentric(id,world,bary))return center;
   vec3 q=lt2Quad(bary,own,v0,v1,v2,v3);
   return any(isnan(q))||any(isinf(q))?center:q;
 }
 if(all(equal(v0,center))&&all(equal(v1,center))&&all(equal(v2,center)))return center;
 vec3 bary;if(!lt2Barycentric(id,world,bary))return center;
 vec3 result=lt2Interpolate(bary,center,v0,v1,v2);
 return any(isnan(result))||any(isinf(result))?center:result;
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
 if(f.materialProps[m].w>0.5) {
   float det=tx.x*ty.y-tx.y*ty.x;
   float uvScale2=dot(tx,tx)*dot(ty,ty);
   if(uvScale2>1e-30 && det*det>1e-10*uvScale2) {
     float handed=det<0.0?-1.0:1.0;
     vec3 t=(dx*ty.y-dy*tx.y)*handed;
     vec3 rawB=(dy*tx.x-dx*ty.x)*handed;
     t-=n*dot(n,t);
     float t2=dot(t,t);
     if(t2>1e-30){
       t*=inversesqrt(t2);vec3 b=normalize(cross(n,t))*(dot(cross(n,t),rawB)<0.0?-1.0:1.0);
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
 float shade=f.sun.w>0.0?visibility(world,receiverN):1.0;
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
 for(int i=0;i<lightCount;i++){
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
   // Geometry outside LT2's opaque-triangle map (analytic shapes and
   // transparent surfaces) retains the ordinary local-light raster path.
   bool lt2Mapped=f.misc.z>.5&&f.lt2Controls.x!=0u&&lt2PrimitiveId<f.lt2Bounds.x;
   if(!lt2Mapped)color+=(balanced?base*localIrradiance:localIrradiance)*zmDiffuse;
   if(localSpecEligible&&energy!=0.0){
      float pointSpec=pow(clamp(dot(V,reflect(-toLight,n)),0.0,1.0),((authoredRaster&16u)!=0u?power:clamp(power,8.0,120.0)))*((authoredRaster&8u)!=0u?p.specular[m].x:max(p.specular[m].x,.035))*energy;
      color+=tint*p.lightRgb[i].rgb*pointSpec*specFactor;
   }
 }
 if(f.misc.z>.5&&f.lt2Controls.x!=0u&&lt2PrimitiveId<f.lt2Bounds.x){
   vec3 center=lt2CenterRadiance[lt2PrimitiveId].rgb;
   color+=diffuseBase*lt2Diffuse(lt2PrimitiveId,world,center);
 }
 if(f.giInfo.x>.5){
   vec3 probePos=clamp((world-f.giOrigin.xyz)*f.giInvSpan.xyz,vec3(0.0),vec3(1.0));
   vec3 irradiance=max(mix(texture(giCurrent,probePos),texture(giNext,probePos),f.giInfo.y).rgb,vec3(0.0));
   color+=diffuseBase*(irradiance-ambientEnergy);
   if(zmMetal>0.0)environmentEnergy=dot(irradiance,vec3(.2126,.7152,.0722));
 }
 if(zmMetal>0.0){
   vec3 v=normalize(f.eye.xyz-world);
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
   vec3 v=normalize(f.eye.xyz-world);
   float incidence=1.0-clamp(dot(n,v),0.0,1.0);
   float fresnelWater=.02+.98*pow(incidence,5.0);
   float stripe=pow(clamp(.5+.5*sin(world.x*1.4+world.z*.37),0.0,1.0),14.0);
   color=mix(color,vec3(.24,.57,.69),.07+fresnelWater*.20);
   color+=vec3(.19,.32,.37)*stripe*(.025+.13*fresnelWater);
   float opacity=mix(.08,.24,clamp(fresnelWater*1.75,0.0,1.0));
   opacity=1.0-(1.0-clamp(f.materialProps[m].z,0.0,1.0))*(1.0-opacity);
   if(f.misc.y<.5){
     color=color/(color+vec3(1.0));
     color=pow(max(color,vec3(0.0)),vec3(1.0/2.2));
   }else color=max(color,vec3(0.0));
   result=vec4(color,opacity);
   return;
 }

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
 result=vec4(color,clamp(f.materialProps[m].z,0.0,1.0));
}
