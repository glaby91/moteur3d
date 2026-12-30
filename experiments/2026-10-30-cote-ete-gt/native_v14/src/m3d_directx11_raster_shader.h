#pragma once

// Versioned DX11 shader feature module.
namespace m3d::dx11::shaders::raster {

inline constexpr char kShader[] = R"(
// Fixed powers on [0,1] avoid a general logarithm/exponential sequence.
// The reference variant retains the original intrinsic for A/B tests.
float rasterFifthPower(float x){
#if defined(CSE_RASTER_ARITHMETIC_045)
    float x2=x*x;
    return x2*x2*x;
#else
    return pow(x,5.0);
#endif
}
float rasterFourteenthPower(float x){
#if defined(CSE_RASTER_ARITHMETIC_045)
    float x2=x*x;
    float x4=x2*x2;
    float x8=x4*x4;
    return x8*x4*x2;
#else
    return pow(x,14.0);
#endif
}
cbuffer Frame : register(b0) {
    float3 eye; float tanHalf;
    float3 forward; float aspect;
    float3 right; float nearPlane;
    float3 up; float farPlane;
    float3 lightDir; float ambient;
    float3 skyColor; uint materialCount;
    float3 shadowBase; float shadowSpan;
    float3 shadowRight; float shadowDist;
    float3 shadowUp; float shadowSize;
    float4 materialGlow[256];
    float4 materialSpecular[256];
    float4 materialOpacity[256];
    float4 materialDiffuse[256];
    float4 materialEmission[256];
    float4 materialTextureDetail[256];
    float4 lightPositionRadius[256];
    float4 lightColorIntensity[256];
    uint lightCount; float3 padding;
    float4 indirectSky;
    float4 indirectBounce;
    float4 indirectSun;
    float4 probeOrigin;
    float4 probeInvSpan;
    float4 hybridControls;
    float4 colorControls;
    float4 peripheralControls;
    float4 reflectionControls;
    uint4 adaptiveZero[128];
    float4 zClip;
    float4 zPlaneIds;
    float4 zEye[2],zForward[2],zRight[2],zUp[2];
    uint4 lt2Bounds;
    uint4 lt2IndexBounds;
    float4 zShadowDirection,zShadowDualRight,zShadowDualUp;
    float4 zLightCone[256];
    float4 zShadowGlobal;
    float4 unitLight;
};
Texture2DArray<float4> albedo : register(t0);
Texture2D<float> shadowDepth : register(t1);
Texture2D<float4> shadowEdgeAtlas : register(t40);
float zShadow005Depth(int2 tap){return shadowDepth.Load(int3(tap,0))*zShadowDualUp.w;}
float zShadow005Bias(){return zShadowDualUp.w>1.0?zShadowDualUp.w/131070.0:0.0;}
// Exact per-cell subdepths; two packed tile headers per atlas texel.
// Four bilinear cells, two texture fetches per cell, never filter raw depths.
float zShadow004Cell(int2 tap,float receiver,float2 slope,float bias){
    uint tw=(uint(zShadowDirection.w)+3u)/4u,th=(uint(shadowSize)+3u)/4u;
    uint tile=uint(tap.y/4)*tw+uint(tap.x/4);
    uint h=tile>>1u;
    float4 meta=shadowEdgeAtlas.Load(int3(int(h&511u),int(h>>9u),0));
    uint comp=(tile&1u)*2u;
    uint mask=uint(meta[comp+1u]),bit=1u<<uint((tap.y&3)*4+(tap.x&3));
    [branch] if((mask&bit)!=0u){
        uint index=((tw*th+1023u)/1024u)*512u+uint(meta[comp])+countbits(mask&(bit-1u));
        float4 depths=shadowEdgeAtlas.Load(int3(int(index&511u),int(index>>9u),0));
        float4 r=receiver+.25*float4(-slope.x-slope.y,slope.x-slope.y,-slope.x+slope.y,slope.x+slope.y);
        return dot(step(r,depths+bias),float4(.25,.25,.25,.25));
    }
    return receiver<=zShadow005Depth(tap)+bias+zShadow005Bias()?1.0:0.0;
}
#if defined(CSE_ZFLOW_RASTER_027)
uint zShadow027Tile(int2 tap,uint tw){return uint(tap.y/4)*tw+uint(tap.x/4);}
float4 zShadow027Header(uint h){return shadowEdgeAtlas.Load(int3(int(h&511u),int(h>>9u),0));}
float zShadow027Cell(int2 tap,float receiver,float2 slope,float bias,uint tw,uint th,uint tile,float4 meta){
    uint comp=(tile&1u)*2u;
    uint mask=uint(meta[comp+1u]),bit=1u<<uint((tap.y&3)*4+(tap.x&3));
    [branch] if((mask&bit)!=0u){
        uint index=((tw*th+1023u)/1024u)*512u+uint(meta[comp])+countbits(mask&(bit-1u));
        float4 depths=shadowEdgeAtlas.Load(int3(int(index&511u),int(index>>9u),0));
        float4 r=receiver+.25*float4(-slope.x-slope.y,slope.x-slope.y,-slope.x+slope.y,slope.x+slope.y);
        return dot(step(r,depths+bias),float4(.25,.25,.25,.25));
    }
    return receiver<=zShadow005Depth(tap)+bias+zShadow005Bias()?1.0:0.0;
}
float zShadow027Quad(int2 cell,float2 f,float2 shadowCoord,float shadowDistance,float2 receiverSlope,float receiverBias){
    uint tw=(uint(zShadowDirection.w)+3u)/4u,th=(uint(shadowSize)+3u)/4u;
    int2 t0=cell,t1=cell+int2(1,0),t2=cell+int2(0,1),t3=cell+int2(1,1);
    uint k0=zShadow027Tile(t0,tw),k1=zShadow027Tile(t1,tw),k2=zShadow027Tile(t2,tw),k3=zShadow027Tile(t3,tw);
    uint h0=k0>>1u,h1=k1>>1u,h2=k2>>1u,h3=k3>>1u;
    float4 m0=zShadow027Header(h0),m1,m2,m3;
    float visible=0.0;
    visible+=(1.0-f.x)*(1.0-f.y)*zShadow027Cell(t0,shadowDistance+dot(receiverSlope,float2(t0)-shadowCoord),receiverSlope,receiverBias,tw,th,k0,m0);
    [branch] if(h1==h0)m1=m0;else m1=zShadow027Header(h1);
    visible+=f.x*(1.0-f.y)*zShadow027Cell(t1,shadowDistance+dot(receiverSlope,float2(t1)-shadowCoord),receiverSlope,receiverBias,tw,th,k1,m1);
    [branch] if(h2==h0)m2=m0;else m2=zShadow027Header(h2);
    visible+=(1.0-f.x)*f.y*zShadow027Cell(t2,shadowDistance+dot(receiverSlope,float2(t2)-shadowCoord),receiverSlope,receiverBias,tw,th,k2,m2);
    [branch] if(h3==h2)m3=m2;else if(h3==h1)m3=m1;else m3=zShadow027Header(h3);
    visible+=f.x*f.y*zShadow027Cell(t3,shadowDistance+dot(receiverSlope,float2(t3)-shadowCoord),receiverSlope,receiverBias,tw,th,k3,m3);
    return visible;
}
#endif
float zShadow005GlobalVisibility(float3 q,float receiver,float2 slope,float bias,float fineScale){
    if(zShadowGlobal.w<2.0)return 1.0;
    uint packedSide=uint(zShadowGlobal.w);uint side=packedSide&1023u;
    bool sharpGlobal=(packedSide&1024u)!=0u;
    float2 sc=(float2(dot(q,shadowRight),dot(q,shadowUp))-zShadowGlobal.xy)/zShadowGlobal.z+float(side)*.5-.5;
    if(any(sc<0.0)||any(sc>=float(side)-1.0))return 1.0;
    int2 cell=int2(floor(sc));float2 f=sc-float2(cell);
    float visible=0.0;uint width=uint(zShadowDirection.w);
    // The usual 1024/2048 map widths use exact integer shifts rather than
    // dynamic division/modulo for every global-shadow sample.
    bool powerOfTwo=(width&(width-1u))==0u;
    uint shift=uint(firstbithigh(width));
    [unroll] for(int j=0;j<2;++j) [unroll] for(int k=0;k<2;++k){
        int2 t=cell+int2(k,j);uint idx=uint(t.y)*side+uint(t.x);
        uint2 packed;
        [branch] if(powerOfTwo)packed=uint2(idx&(width-1u),idx>>shift);
        else packed=uint2(idx%width,idx/width);
        float depth=zShadow005Depth(int2(int(packed.x),int(shadowSize)+int(packed.y)));
        float r=receiver+dot(slope,float2(t)-sc)*(zShadowGlobal.z*fineScale);
        visible+=(k!=0?f.x:1.0-f.x)*(j!=0?f.y:1.0-f.y)*(r<=depth+bias+zShadow005Bias()?1.0:0.0);
    }
    visible=saturate(visible);
    if(sharpGlobal)visible=smoothstep(.22,.78,visible);
    return .16+.84*visible;
}
)";
inline constexpr char kShadow005Continuation[] = R"(
Texture2DArray<float> roughnessMap : register(t2);
Texture2DArray<float4> normalMap : register(t3);
Texture3D<float4> indirectProbes : register(t4);
Texture3D<float4> indirectProbesNext : register(t5);
Texture2DArray<float4> preservedAlbedo : register(t6);
StructuredBuffer<float4> lumaTriangleRadiance : register(t7);
StructuredBuffer<uint> zMemoryLightGrid : register(t39);
bool zMemoryLightRange(float3 p,out uint first,out uint count){
 first=0;count=lightCount;
 const uint payload=4103u;
 if(lt2IndexBounds.z==0u||lt2IndexBounds.w<payload||!all(isfinite(p))||any(abs(p)>1.e6))return false;
 float3 inv=asfloat(uint3(zMemoryLightGrid[3],zMemoryLightGrid[4],zMemoryLightGrid[5]));
 float3 q=floor(p*inv);if(!all(isfinite(q))||any(abs(q)>8000016.0))return false;
 int3 c=int3(q)-asint(uint3(zMemoryLightGrid[0],zMemoryLightGrid[1],zMemoryLightGrid[2]));
 // Grid construction encloses all positive-radius light spheres with
 // conservative padding. Outside a validated grid there are no contributors.
 if(any(c<0)||any(c>=16)){if(lt2IndexBounds.z==2u){count=0;return true;}return false;}
 uint cell=uint(c.x+16*(c.y+16*c.z));uint a=zMemoryLightGrid[6u+cell],b=zMemoryLightGrid[7u+cell];
 uint total=zMemoryLightGrid[4102u];
 if(b<a||b>total||total>1048576u||b-a>=lightCount*3u/4u||payload+(b+3u)/4u>lt2IndexBounds.w)return false;
 first=a;count=b-a;return true;
}
StructuredBuffer<uint> lt2Map : register(t30);
StructuredBuffer<float4> lt2Radiance : register(t31);
ByteAddressBuffer lt2Vertices : register(t32);
Buffer<uint> lt2Indices : register(t33);
StructuredBuffer<uint4> lt2State : register(t34);
StructuredBuffer<uint> lt2SampleState : register(t35);
bool lt2Position(uint id,out float3 p){
 uint index=id;p=0;
 uint storageFlags=uint(padding.z);if((storageFlags&1u)!=0u){if(id>=lt2IndexBounds.x)return false;index=lt2Indices[id];}
 if(index>=lt2Bounds.w||index>=12000000u)return false;
 p=asfloat(lt2Vertices.Load3(index*((storageFlags&2u)!=0u?12u:36u)));return all(isfinite(p));
}
bool lt2Barycentric(uint id,float3 world,out float3 bary){
 float3 a=0,b=0,c=0;
 if(id>=4000000u){bary=0;return false;}
 if(!lt2Position(id*3u,a)){bary=0;return false;}
 if(!lt2Position(id*3u+1u,b)){bary=0;return false;}
 if(!lt2Position(id*3u+2u,c)){bary=0;return false;}
 float3 e0=b-a,e1=c-a,q=world-a;
 float aa=dot(e0,e0),ab=dot(e0,e1),bb=dot(e1,e1),qa=dot(q,e0),qb=dot(q,e1),den=aa*bb-ab*ab;
 if(!isfinite(den)||den<=1.e-7*aa*bb||den<=0){bary=0;return false;}
 float v=(bb*qa-ab*qb)/den,w=(aa*qb-ab*qa)/den;
 float3 raw=float3(1-v-w,v,w);
 if(!all(isfinite(raw))){bary=0;return false;}
 bary=saturate(raw);bary/=max(1.e-8,bary.x+bary.y+bary.z);
 return true;
}
float3 lt2Interpolate(float3 bary,float3 center,float3 v0,float3 v1,float3 v2){
 // Continuous cubic interior correction: exact center, exact linear edges,
 // reproduces affine lighting, with no artificial radial subtriangle seams.
 float3 cornerBlend=v0*bary.x+v1*bary.y+v2*bary.z;
 float3 mean=(v0+v1+v2)*(1.0/3.0);
 float bubble=saturate(27.0*bary.x*bary.y*bary.z);
 float3 lo=min(center,min(v0,min(v1,v2))),hi=max(center,max(v0,max(v1,v2)));
 return clamp(cornerBlend+bubble*(center-mean),lo,hi);
}
bool lt2Corner(uint id,uint si,float3 center,out float3 value){
 value=center;
 if(si==0xffffffffu)return true;
 if(si>=lt2Bounds.z)return false;
 uint state=lt2SampleState[si],owner=state&0x003fffffu,w=state>>22u;
 if(owner>=lt2Bounds.x||w>8u)return false;
 float3 base=owner==id?center:lumaTriangleRadiance[owner].rgb;
 if(!all(isfinite(base)))return false;
 [branch]if(w>0u){
  float3 sampleValue=lt2Radiance[si].rgb;
  if(!all(isfinite(sampleValue)))return false;
  base=lerp(base,sampleValue,float(w)*.125);
 }
 value=base;return all(isfinite(value));
}
// The fourth corner belongs to the other half of the same rectangle.
// Each half uses its own opposite vertex as origin; the reciprocal ordering
// gives the same bilinear function and gradient across the old diagonal.
float3 lt2Quad(float3 bary,uint own,float3 v0,float3 v1,float3 v2,float3 v3){
 if(own==0u)return lerp(lerp(v0,v1,bary.y),lerp(v2,v3,bary.y),bary.z);
 if(own==1u)return lerp(lerp(v1,v2,bary.z),lerp(v0,v3,bary.z),bary.x);
 return lerp(lerp(v2,v0,bary.x),lerp(v1,v3,bary.x),bary.y);
}
float3 lt2Diffuse(uint id,float3 world,float3 center){
 [branch]if(padding.y<.5)return center;
 if(!all(isfinite(center)))return float3(0,0,0);
 if(id>=lt2Bounds.x)return center;
 uint candidate=lt2Map[id];if(candidate==0u||candidate>lt2Bounds.y)return center;
 uint4 slots=lt2State[candidate-1u];
 float3 v0=0,v1=0,v2=0;
 if(!lt2Corner(id,slots.x,center,v0))return center;
 if(!lt2Corner(id,slots.y,center,v1))return center;
 if(!lt2Corner(id,slots.z,center,v2))return center;
 [branch]if((slots.w&0x80000000u)!=0u){
  uint own=(slots.w>>24u)&3u,si=slots.w&0x00ffffffu;
  if((slots.w&0xfc000000u)!=0x80000000u||own>=3u||si>=lt2Bounds.z)return center;
  float3 v3=0,bary=0;
  if(!lt2Corner(id,si,center,v3)||!lt2Barycentric(id,world,bary))return center;
  float3 quadResult=lt2Quad(bary,own,v0,v1,v2,v3);
  return all(isfinite(quadResult))?quadResult:center;
 }
 if(all(v0==center)&&all(v1==center)&&all(v2==center))return center;
 float3 bary;if(!lt2Barycentric(id,world,bary))return center;
 float3 result=lt2Interpolate(bary,center,v0,v1,v2);
 return all(isfinite(result))?result:center;
}
Texture2DArray<float4> escProjected : register(t8);
Texture2D<float4> zReflection0 : register(t9);
Texture2D<float4> zReflection1 : register(t10);
Texture2D<float4> escColor : register(t11);
Texture2D<float4> escMeta : register(t12);
StructuredBuffer<float4> escPacket : register(t13);
SamplerState wrapSampler : register(s0);
SamplerState probeSampler : register(s1);
// V15 shares the same world-space chart and interpolation with GI.
struct SurfaceChart {float4 originK,u,v,normal,crop;uint4 range;};
StructuredBuffer<uint> surfaceMap : register(t36);
StructuredBuffer<SurfaceChart> surfaceCharts : register(t37);
Texture2DArray<float4> surfaceAtlas : register(t38);
float3 surfaceDiffuse(uint id,float3 world){
 if(id>=lt2Bounds.x)return 0;
 uint chart=(surfaceMap[id>>1u]>>((id&1u)*16u))&65535u;
 #if defined(CSE_LT25_MAIN_012)
 [branch]
 #endif
 if(chart==0||chart>lt2IndexBounds.y)return lumaTriangleRadiance[id].rgb;
 SurfaceChart c=surfaceCharts[chart-1];float k=c.originK.w;
 if(k<2||k>33||!isfinite(k))return 0;
 float3 d=world-c.originK.xyz;
 float2 uv=float2(dot(d,c.u.xyz),dot(d,c.v.xyz));
 if(any(uv<c.crop.xy)||any(uv>c.crop.zw))return 0;
 uv=saturate((uv-c.crop.xy)/max(c.crop.zw-c.crop.xy,1.e-8));
 return surfaceAtlas.SampleLevel(probeSampler,float3((uv*(k-1)+.5)/33.0,float(chart-1)),0).rgb;
}
struct VSIn { float3 p:POSITION; float3 n:NORMAL; float2 uv:TEXCOORD0; uint mat:MATERIAL; uint primitiveId:TRIID; uint receiverId:RECEIVERID; };
struct VSOut { float4 p:SV_POSITION; float3 n:NORMAL; float2 uv:TEXCOORD0; float3 world:TEXCOORD1; nointerpolation uint mat:MATERIAL; nointerpolation uint primitiveId:TEXCOORD2; nointerpolation uint opticalId:TEXCOORD3; nointerpolation uint receiverId:TEXCOORD4; };
)";
inline constexpr char kShadow005ContinuationB[] = R"(float4 projectWorld(float3 position){
    float3 q = position - eye;
    float z = dot(q, forward);
    float safeZ = max(z, nearPlane);
    float nx = dot(q, right) / (safeZ * tanHalf);
    float ny = dot(q, up) * aspect / (safeZ * tanHalf);
    float depth = (farPlane / (farPlane - nearPlane)) * z - (farPlane * nearPlane) / (farPlane - nearPlane);
    // Keep the real camera-space z in w and clip space. Using safeZ here would
    // pull geometry behind the near plane onto the near plane instead of clipping it.
    return float4(nx * safeZ, ny * safeZ, depth, z);
}
VSOut VSMain(VSIn i) {
    VSOut o;o.p=projectWorld(i.p);
    o.n = i.n; o.uv = i.uv; o.world=i.p; o.mat = min(i.mat, materialCount - 1);o.primitiveId=i.primitiveId;
    o.opticalId=0u;o.receiverId=i.receiverId;
    if(i.primitiveId!=0xffffffffu && (i.primitiveId&0x80000000u)!=0u){o.opticalId=(i.primitiveId&0x7fffffffu)+1u;o.primitiveId=0xffffffffu;}
    // The pixel shader already skips local radiance for the sentinel.
    // Preserve all other LumaTrace lighting controls and all draw calls.
    [branch] if(padding.x>.5 && o.primitiveId<lt2Bounds.x){
        uint group=o.primitiveId>>8;uint word=group>>5;
        if((adaptiveZero[word>>2][word&3u]&(1u<<(group&31u)))!=0u)o.primitiveId=0xffffffffu;
    }
    return o;
}
// Decode compact UNORM10 XYZ into signed normals. Alpha is unused.
struct VSLumaIn { float3 p:POSITION; float3 n:NORMAL; float2 uv:TEXCOORD0; uint mat:MATERIAL; uint primitiveId:TRIID; uint receiverId:RECEIVERID; };
VSOut VSLumaMain(VSLumaIn i){
    VSIn raw;raw.p=i.p;raw.n=normalize(i.n*2.0-1.0);raw.uv=i.uv;raw.mat=i.mat;raw.primitiveId=i.primitiveId;raw.receiverId=i.receiverId;
    return VSMain(raw);
}
// Split position/attribute stream. No precision reduction in any source field.
struct VSLumaSplitIn {float3 p:POSITION;float3 n:NORMAL;float2 uv:TEXCOORD0;uint materialReceiver:MATERIAL;uint primitiveId:TRIID;};
VSOut VSLumaSplitMain(VSLumaSplitIn i){
    VSIn raw;raw.p=i.p;raw.n=normalize(i.n*2.0-1.0);raw.uv=i.uv;
    raw.mat=i.materialReceiver&255u;raw.receiverId=i.materialReceiver>>8u;raw.primitiveId=i.primitiveId;
    return VSMain(raw);
}
float4 VSPositionDepth(float3 p:POSITION):SV_POSITION{return projectWorld(p);}
struct VSInstanceIn {
    float3 p:POSITION;float3 n:NORMAL;float2 uv:TEXCOORD0;uint mat:MATERIAL;
    uint primitiveId:TRIID;uint receiverId:RECEIVERID;
    float4 w0:IWORLD0;float4 w1:IWORLD1;float4 w2:IWORLD2;
    float4 n0:INORMAL0;float4 n1:INORMAL1;float4 n2:INORMAL2;
};
VSOut VSInstanceMain(VSInstanceIn i) {
    VSIn raw;float4 p=float4(i.p,1);
    raw.p=float3(dot(i.w0,p),dot(i.w1,p),dot(i.w2,p));
    raw.n=float3(dot(i.n0.xyz,i.n),dot(i.n1.xyz,i.n),dot(i.n2.xyz,i.n));
    raw.uv=i.uv;raw.mat=i.mat;raw.primitiveId=0u;raw.receiverId=0u;
    return VSMain(raw);
}
// Opaque LT instances retain the compact world-triangle ID used by ray queries.
struct VSInstanceLumaIn {
    float3 p:POSITION;float3 n:NORMAL;float2 uv:TEXCOORD0;uint mat:MATERIAL;
    uint primitiveId:TRIID;uint receiverId:RECEIVERID;
    float4 w0:IWORLD0;float4 w1:IWORLD1;float4 w2:IWORLD2;
    float4 n0:INORMAL0;float4 n1:INORMAL1;float4 n2:INORMAL2;
    uint primitiveBase:IBASE0;uint instanceReceiverId:IRECEIVER0;
};
VSOut VSInstanceLumaMain(VSInstanceLumaIn i) {
    VSIn raw;float4 p=float4(i.p,1);
    raw.p=float3(dot(i.w0,p),dot(i.w1,p),dot(i.w2,p));
    raw.n=normalize(float3(dot(i.n0.xyz,i.n),dot(i.n1.xyz,i.n),dot(i.n2.xyz,i.n)));
    raw.uv=i.uv;raw.mat=i.mat;raw.primitiveId=i.primitiveBase+i.primitiveId;raw.receiverId=i.instanceReceiverId;
    return VSMain(raw);
}
struct VSBoxIn {
    float3 p:POSITION; float3 n:NORMAL; float2 unusedUv:TEXCOORD0;
    uint unusedMaterial:MATERIAL;uint unusedPrimitiveId:TRIID;
    float3 boxLo:BOXMIN; float uvScale:BOXSCALE;
    float3 boxHi:BOXMAX; uint boxMat:BOXMAT;
    float3 boxSize:BOXSIZE;uint uvMode:BOXUVMODE;
};
VSOut VSBoxMain(VSBoxIn i) {
    // Select the original box corners directly rather than recomputing a
    // matrix: world coordinates and texture mapping match the legacy mesh.
    float3 p=float3(i.p.x<0.5?i.boxLo.x:i.boxHi.x,
                    i.p.y<0.5?i.boxLo.y:i.boxHi.y,
                    i.p.z<0.5?i.boxLo.z:i.boxHi.z);
    float3 n=i.n;
    float2 uv;
    if(i.uvMode==1 || i.uvMode==2){
        // uvMode=1: normal scene PBR, repeat per metre.
        // uvMode=2: image artwork, cover the entire box face once.
        // The mirroring matches the original 12-triangle V16 source boxes.
        float2 localUV=i.unusedUv;
        if(n.z < -0.5 || n.x > 0.5)localUV.x=1.0-localUV.x;
        if(n.y > 0.5)localUV.y=1.0-localUV.y;
        float uLength=(abs(n.x)>0.5?i.boxSize.z:i.boxSize.x)*0.5;
        float vLength=(abs(n.y)>0.5?i.boxSize.z:i.boxSize.y)*0.5;
        uv=i.uvMode==2?localUV:localUV*float2(uLength,vLength);
    }else{
        uv=(abs(n.y)>=abs(n.x)&&abs(n.y)>=abs(n.z))
            ?p.xz*i.uvScale
            :(abs(n.x)>=abs(n.z)?p.zy*i.uvScale:p.xy*i.uvScale);
    }
    VSIn raw;
    raw.p=p;raw.n=n;raw.uv=uv;raw.mat=i.boxMat;raw.primitiveId=i.unusedPrimitiveId;raw.receiverId=0u;
    return VSMain(raw);
}
struct VSEllipseIn {
    float3 p:POSITION; float3 n:NORMAL; float2 uv:TEXCOORD0;
    uint unusedMaterial:MATERIAL;uint unusedPrimitiveId:TRIID;
    float3 center:ELLIPSECENTER;uint ellipseMat:ELLIPSEMAT;
    float3 radii:ELLIPSERADII;float pad:ELLIPSEPAD;
};
VSOut VSEllipseMain(VSEllipseIn i) {
    VSIn raw;
    raw.p=i.center+i.p*i.radii;
    raw.n=normalize(i.n/max(i.radii,float3(.00001,.00001,.00001)));
    raw.uv=i.uv;
    raw.mat=i.ellipseMat;raw.primitiveId=i.unusedPrimitiveId;raw.receiverId=0u;
    return VSMain(raw);
}
// Common optical slot and projection; material supplies only distortion/composition.
bool sampleOptical(VSOut i,float2 distortion,out float3 reflected){
    reflected=0;
    if(i.opticalId==0u||zPlaneIds.w>.5||zPlaneIds.z<.5)return false;
    int slot=-1;
    if(i.opticalId==(uint)zPlaneIds.x)slot=0;
    else if(zPlaneIds.z>1.5&&i.opticalId==(uint)zPlaneIds.y)slot=1;
    if(slot<0)return false;
    float3 q=i.world-zEye[slot].xyz;
    float z=dot(q,zForward[slot].xyz);
    if(z<=.08)return false;
    float2 ndc=float2(dot(q,zRight[slot].xyz),dot(q,zUp[slot].xyz)*zForward[slot].w)/(z*zEye[slot].w);
    float2 uv=float2(.5+.5*ndc.x,.5-.5*ndc.y)+distortion;
    if(any(uv<0.0)||any(uv>1.0))return false;
    reflected=slot==0?zReflection0.SampleLevel(probeSampler,uv,0).rgb:zReflection1.SampleLevel(probeSampler,uv,0).rgb;
    return true;
}
)";
inline constexpr char kEscargotGpuShader[] = R"(// Compact exact top-four search. Integer pixel positions and stable sample
// IDs preserve measured zeros and deterministic equidistant ties.
bool escLess(uint d,uint id,uint refD,uint refId){return d<refD||(d==refD&&id<refId);}
void escNearestScalar(uint start,uint count,int2 pixel,out uint4 addr,out uint4 dist,out uint n){
    addr=0;dist=0xffffffffu;uint4 ids=0xffffffffu;
    for(uint j=0;j<count;++j){
        uint a=start+3*j;float4 v=escPacket[a];int2 d=int2(v.xy)-pixel;
        uint dd=uint(d.x*d.x+d.y*d.y),id=uint(v.z);
        if(!escLess(dd,id,dist.w,ids.w))continue;
        if(escLess(dd,id,dist.x,ids.x)){dist=uint4(dd,dist.xyz);ids=uint4(id,ids.xyz);addr=uint4(a,addr.xyz);}
        else if(escLess(dd,id,dist.y,ids.y)){dist=uint4(dist.x,dd,dist.yz);ids=uint4(ids.x,id,ids.yz);addr=uint4(addr.x,a,addr.yz);}
        else if(escLess(dd,id,dist.z,ids.z)){dist=uint4(dist.xy,dd,dist.z);ids=uint4(ids.xy,id,ids.z);addr=uint4(addr.xy,a,addr.z);}
        else{dist.w=dd;ids.w=id;addr.w=a;}
    }
    n=min(count,4u);if(n>0&&dist.x==0)n=1;
}
void escNearest(uint start,uint count,int2 pixel,out uint4 addr,out uint4 dist,out uint n){
    if(escPacket[1].w>.5){escNearestScalar(start,count,pixel,addr,dist,n);return;}
    addr=0;dist=0xffffffffu;n=0;uint4 ids=0xffffffffu;
    [loop] for(uint j=0;j<count;++j){
        uint a=start+3*j;float4 v=escPacket[a];int2 d=int2(v.xy)-pixel;
        uint dd=uint(d.x*d.x+d.y*d.y),id=uint(v.z);
        [unroll] for(uint k=0;k<4;++k){
            if(dd<dist[k]||(dd==dist[k]&&id<ids[k])){
                [unroll] for(int m=3;m>0;--m){if(uint(m)>k){addr[m]=addr[m-1];dist[m]=dist[m-1];ids[m]=ids[m-1];}}
                addr[k]=a;dist[k]=dd;ids[k]=id;break;
            }
        }
    }
    n=min(count,4u);if(n>0&&dist.x==0)n=1;
}
float4 escCoverageWeights(uint4 d,uint n){
    float4 w=0;
    if(n==0u)return w;
    if(n==1u||d.x==0u)return float4(1,0,0,0);
    // Compact continuous-ish taper at stencil transitions. The floor
    // prevents the symmetric four-way tie from becoming singular.
    float farthest=float(d[n-1]);
    float radius=farthest+max(1.0,.125*farthest);
    [unroll]for(uint j=0;j<4;++j)if(j<n)w[j]=max(0.0,radius-float(d[j]))/(1.0+float(d[j]));
    return w/max(dot(w,float4(1,1,1,1)),1e-6);
}
// Shared reconstruction/shading preserves the original arithmetic and lane masks.
bool escLayer(VSOut i,int2 pixel,float3 ray,float4 td,bool common,uint4 ra,uint4 rd,uint rn,uint base,
    inout uint lanes,out float4 val,out float4 nrOut,out uint maskOut){
    val=0;nrOut=0;maskOut=0;
        float4 info=escPacket[base],bounds=escPacket[base+1];
        int2 q=pixel-int2(bounds.xy);if(any(q<0)||any(q>=int2(bounds.zw)))return false;
        uint4 a,d;uint n;
        if(common){
            n=rn;d=rd;lanes=rn;
            a=uint(info.x)+2*((ra-uint(td.x))/3u);
        }else escNearest(uint(info.x),uint(info.y),pixel,a,d,n);
        if(!n)return false;
        float4 total=0;float3 normalSum=0;float2 uvSum=0,uvMin=float2(1e20,1e20),uvMax=-uvMin,seed=0;
        uint count=0,uvCount=0,mask=0;float primitive=-1;
        [loop] for(uint j=0;j<n;++j){
            uint pos=a[j]+(common?0u:1u);
            float4 value=escPacket[pos],nr=escPacket[pos+1];
            if(nr.w<.5)continue; // primitive+1, zero = absent
            if(count==0){seed=value.xy;primitive=nr.w;}
            ++count;mask|=1u<<j;total.zw+=value.zw;normalSum+=nr.xyz;
            if(nr.w==primitive||all(abs(value.xy-seed)<.5)){uvSum+=value.xy;++uvCount;}
            uvMin=min(uvMin,value.xy);uvMax=max(uvMax,value.xy);
        }
        if(!count)return false;
        float2 uv=uvSum/max(1u,uvCount);float depth=total.z/count,alpha=saturate(total.w/count);
        // A coherent planar UV chart has a continuous geometric transform.
        // Four measured positives are required, no edge extrapolation beyond
        // their local UV envelope. Exact samples retain their original UV.
        if(info.w>.5&&n==4&&count==4&&uvCount==4){
            float4 origin=escPacket[base+2],plane=escPacket[base+3];
            float den=dot(ray,plane.xyz);
            if(abs(den)>.00001){
                float t=dot(origin.xyz-i.world,plane.xyz)/den;
                if(t>0){
                    float3 delta=i.world+ray*t-origin.xyz;
                    float2 projected=float2(origin.w+dot(escPacket[base+4].xyz,delta),plane.w+dot(escPacket[base+5].xyz,delta));
                    float2 margin=max((uvMax-uvMin)*.10,float2(.002,.002));
                    if(all(projected>=uvMin-margin)&&all(projected<=uvMax+margin))uv=projected;
                }
            }
        }
        if(!common){
            float4 cw=escCoverageWeights(d,n);float support=0;
            [unroll]for(uint j=0;j<4;++j)if(mask&(1u<<j))support+=cw[j];
            alpha*=support;mask=1u;
        }
        if(alpha<=0)return false;

    val=float4(uv,depth,alpha);
    nrOut=float4(normalSum*rsqrt(max(dot(normalSum,normalSum),1e-12)),info.z);
    maskOut=mask;return true;
}
float3 escLayerColor(VSOut i,float3 ray,bool glass,float4 lighting,uint base,float4 val,float4 nr){
        float4 emission=escPacket[base+6];
        uint mat=uint(nr.w);float2 uv=val.xy;
        if(emission.w>.5)uv=saturate(uv);
        float layer=materialTextureDetail[mat].x;
        float3 color;
        if(layer>=0)color=preservedAlbedo.SampleLevel(probeSampler,float3(uv,layer),0).rgb;
        else if(emission.w>.5)color=albedo.SampleLevel(probeSampler,float3(uv,mat),0).rgb;
        else color=albedo.SampleLevel(wrapSampler,float3(uv,mat),0).rgb;
        float3 sourceBase=color;
        color=sourceBase*(.12+.35*lighting.w+.48*lighting.w*saturate(dot(nr.xyz,lighting.xyz)))+emission.xyz;
        // Glass: use the existing LT diffuse bounce at the reconstructed
        // source position, not an arbitrary boost to Fresnel or opacity.
        // No extra light loop or optical ray. Depth is an approximation.
        if(glass&&hybridControls.x>.5&&hybridControls.w>1.5){
            float3 sourcePos=i.world+ray*val.z;
            float3 uvw=saturate((sourcePos-probeOrigin.xyz)*probeInvSpan.xyz);
            float3 bounce=max(indirectProbes.SampleLevel(probeSampler,uvw,0).rgb,0.0);
            color+=sourceBase*materialTextureDetail[mat].z*bounce;
        }

    return color;
}
bool escGpuSample(VSOut i,out float3 reflected,out float coverage,out float weight){
    reflected=0;coverage=0;weight=0;
    if(i.receiverId==0u||i.receiverId>uint(escPacket[1].x))return false;
    uint rec=2+2*i.receiverId;float4 rect=escPacket[rec],desc=escPacket[rec+1];
    int2 pixel=int2(i.p.xy),localPixel=pixel-int2(rect.xy);
    if(desc.z!=float(i.mat+1u)||any(localPixel<0)||any(localPixel>=int2(rect.zw)))return false;
    uint tileSize=uint(escPacket[1].y);if(tileSize==0u)return false;
    uint2 tile=uint2(localPixel)/tileSize;
    float4 td=escPacket[uint(desc.x)+tile.y*uint(desc.y)+tile.x];
    if(td.y<=0||td.w<=0)return false;
    uint4 ra,rd;uint rn;escNearest(uint(td.x),uint(td.y),pixel,ra,rd,rn);
    if(rn==1&&rd.x==0&&escPacket[ra.x].w<.5)return false;
    float3 geom=normalize(i.n),view=normalize(i.world-eye);
    if(dot(geom,view)>0)geom=-geom;
    float3 ray=reflect(view,geom);float wr=0;uint positive=0;bool receiverMatch=false;
    // Geometry is not reconstructed by averaging ray depths. Exact raster
    // receiver ID and a local tangent-plane check reject unrelated faces.
    [loop] for(uint j=0;j<rn;++j){
        if(escPacket[ra[j]].w<.5)continue;
        float4 pos=escPacket[ra[j]+1],normal=escPacket[ra[j]+2];
        wr+=pos.w;++positive;
        float3 delta=i.world-pos.xyz;
        if(abs(dot(geom,normal.xyz))>.80&&abs(dot(delta,normal.xyz))<max(.025,.025*length(delta)))receiverMatch=true;
    }
    if(!positive||!receiverMatch)return false;weight=saturate(wr/positive);
    // Each contributing source layer has its own top-four observations.
    // Sort locally from far to near; 64 is a packet validation limit per
    // tile, not a global optical surface cap.
    bool common=desc.w>.5;uint lanes=1;
    float4 laneWeights=common?escCoverageWeights(rd,rn):float4(1,0,0,0);
    const bool glass=materialOpacity[i.mat].x<.999&&materialEmission[i.mat].a>=-.5;
    if(uint(td.w)==1u){
        uint base=uint(td.z),mask;float4 val,nr;
        if(!escLayer(i,pixel,ray,td,common,ra,rd,rn,base,lanes,val,nr,mask))return false;
        float3 color=escLayerColor(i,ray,glass,escPacket[0],base,val,nr);
        // Same four-lane accumulation order as the general path.
        float4 v=float4(color*val.w,val.w);
        float4 a0=(lanes>0u&&(mask&1u))?v:0,a1=(lanes>1u&&(mask&2u))?v:0;
        float4 a2=(lanes>2u&&(mask&4u))?v:0,a3=(lanes>3u&&(mask&8u))?v:0;
        float4 result=a0*laneWeights.x+a1*laneWeights.y+a2*laneWeights.z+a3*laneWeights.w;
        coverage=saturate(result.a);if(coverage<=.00001)return false;reflected=max(result.rgb/coverage,0);return true;
    }
    float4 uvDepthAlpha[64];float4 normalMat[64];uint masks[64];uint layerRefs[64];
    uint used=0;
    [loop] for(uint l=0;l<uint(td.w);++l){
        uint base=uint(td.z)+7*l;float4 val,nr;uint mask;
        if(!escLayer(i,pixel,ray,td,common,ra,rd,rn,base,lanes,val,nr,mask))continue;
        float depth=val.z;
        if(used>=64u)return false; // defensive: CPU packet validated
        uint k=used;
        [loop] while(k>0&&uvDepthAlpha[k-1].z<depth){
            uvDepthAlpha[k]=uvDepthAlpha[k-1];normalMat[k]=normalMat[k-1];masks[k]=masks[k-1];layerRefs[k]=layerRefs[k-1];--k;
        }
        uvDepthAlpha[k]=val;
        normalMat[k]=nr;
        masks[k]=mask;layerRefs[k]=base;++used;
    }
    uint blocked=0;
    [loop] for(int k=int(used)-1;k>=0;--k){masks[k]&=~blocked;if(uvDepthAlpha[k].w>=1.0)blocked|=masks[k];}
    float4 acc[4];[unroll]for(uint j=0;j<4;++j)acc[j]=0;
    float4 lighting=escPacket[0];
    [loop] for(uint k=0;k<used;++k){
        if(!masks[k])continue;
        float4 val=uvDepthAlpha[k];float3 color=escLayerColor(i,ray,glass,lighting,layerRefs[k],val,normalMat[k]);
        [unroll]for(uint j=0;j<4;++j){if(j<lanes&&(masks[k]&(1u<<j)))acc[j]=float4(color*val.w,val.w)+acc[j]*(1-val.w);}
    }
    float4 result=acc[0]*laneWeights.x+acc[1]*laneWeights.y+acc[2]*laneWeights.z+acc[3]*laneWeights.w;
    coverage=saturate(result.a);if(coverage<=.00001)return false;reflected=max(result.rgb/coverage,0);return true;
}
)";
inline constexpr char kShaderAfterEscargot[] = R"(bool sampleEscargot(VSOut i,out float3 reflected,out float coverage,out float weight){
    reflected=0;coverage=0;weight=0;
    if(zPlaneIds.z>=0||zPlaneIds.w>.5)return false;
    if(zPlaneIds.z< -3.5){
        if(i.receiverId==0u||i.receiverId>uint(escPacket[0].x))return false;
        float4 receiver=escPacket[i.receiverId+1u];uint slice=uint(receiver.x);
        if(!slice)return false;
        float4 opticalMeta=escPacket[uint(escPacket[0].x)+1u+i.receiverId];float offset=opticalMeta.x;
        if(abs(dot(i.world,receiver.yzw)-offset)>.003)return false;
        uint ow,oh,ol;escProjected.GetDimensions(ow,oh,ol);
        float2 uv=i.p.xy*reflectionControls.yz;
        float4 opticalSample=0;
        float2 scale=opticalMeta.yz;if(all(scale>0)){float2 texel=.5/float2(ow,oh);uv=clamp(uv*scale,texel,max(texel,scale-texel));}
        if(slice>ol)return false;
        if(opticalMeta.w>.5 && escPacket[0].y>.5){
            uint at=2u*uint(escPacket[0].x)+2u+2u*i.receiverId;
            float4 tile=escPacket[at],extent=escPacket[at+1u];
            float2 pixel=i.p.xy*reflectionControls.yz*extent.zw+tile.xy;
            pixel=clamp(pixel,tile.zw+.5,tile.zw+extent.xy-.5);
            uv=pixel/float2(ow,oh);
            opticalSample=escProjected.SampleLevel(probeSampler,float3(uv,slice-1u),0);
        }else if(all(scale<=0)&&abs(float(ow)*reflectionControls.y-1)<.00001&&abs(float(oh)*reflectionControls.z-1)<.00001)
            opticalSample=escProjected.Load(int4(int2(i.p.xy),int(slice-1u),0));
        else opticalSample=escProjected.SampleLevel(probeSampler,float3(saturate(uv),slice-1u),0);
        reflected=opticalSample.rgb;
        if(escPacket[0].z>.5){
            float3 d=reflect(normalize(i.world-eye),normalize(receiver.yzw));
            float elevation=smoothstep(-.06,.60,d.y);
            float3 horizon=max(skyColor,0.0);
            float3 zenith=horizon*float3(.65,.83,1.12);
            float3 env=lerp(horizon,zenith,elevation);
            reflected+=env*(1-saturate(opticalSample.a));
        }
        float f0=max(saturate(materialOpacity[i.mat].z),saturate(materialSpecular[i.mat].w)*.85);
        weight=f0+(1-f0)*rasterFifthPower(1-saturate(abs(dot(normalize(i.n),normalize(eye-i.world)))));
        coverage=1;return true;
    }
#ifdef CSE_ESCARGOT_RASTER_DIRECT
    if(zPlaneIds.z< -2.5)return escRasterOptical(i,reflected,coverage,weight);
#endif
    if(zPlaneIds.z< -1.5)return escGpuSample(i,reflected,coverage,weight);
    int2 p=int2(i.p.xy);float4 m=escMeta.Load(int3(p,0));
    if(i.receiverId==0u||m.w!=float(i.receiverId)||m.y!=float(i.mat+1u)||m.x<=0)return false;
    float d=length(i.world-eye);
    if(abs(m.x-d)>max(.03,.025*d))return false;
    float4 c=escColor.Load(int3(p,0));coverage=saturate(c.a);weight=saturate(m.z);
    if(coverage<=.00001)return false;
    reflected=max(c.rgb/coverage,0);return true;
}
// Same rejection for the reflected color and depth passes.
void clipReflection(VSOut i){
    if(zPlaneIds.w>.5 && dot(float4(i.world,1.0),zClip)<0.0) discard;
    if(zPlaneIds.w>.5 && reflectionControls.x>.5 &&
       (materialEmission[i.mat].a<-.5 || materialOpacity[i.mat].x<.45)) discard;
}
void PSReflectionDepth(VSOut i){clipReflection(i);}
// LT2 Shader 001: small raster stages; derivatives remain in PSMain.
void lt2RasterPeripheralClip(VSOut i) {
    // Smooth focus-lens / lighthouse geometry. The sharp center follows the
    // camera's optical axis, with no rectangular hard cut or temporal reuse.
    // Mode 0: original full-frame, 1: low-res surround, 2: full-res focus.
    if(peripheralControls.x>.5) {
        float2 uvScreen=i.p.xy*peripheralControls.yz;
        float2 focus=(uvScreen-.5)/float2(.47,.48);
        float radius=length(focus);
        if(peripheralControls.x<1.5 && radius<.82) discard;
        if(peripheralControls.x>1.5 && radius>1.0) discard;
    }
}

float3 lt2RasterAlbedo(VSOut i,float2 artworkDdx,float2 artworkDdy) {
    // WRAP sampler already handles tiling. frac(uv) here broke automatic
    // derivatives at tile boundaries and forced inappropriate mip levels.
    float3 base;
    float detailLayer=materialTextureDetail[i.mat].x;
    if(detailLayer>=0.0) {
        // Scene-authored preservation keeps paintings at their source tier,
        // independent of the shared array budget used by ordinary materials.
        // A half-mip of extra detail keeps protected artwork legible at
        // oblique angles while retaining anisotropic, distance-based filtering.
        base=preservedAlbedo.SampleGrad(wrapSampler,float3(i.uv,detailLayer),
                                       artworkDdx*.70710678,artworkDdy*.70710678).rgb;
    } else {
        base=albedo.SampleGrad(wrapSampler,float3(i.uv,i.mat),artworkDdx,artworkDdy).rgb;
    }
    return base;
}

void lt2RasterSurfaceNormal(VSOut i,bool poolWater,float2 artworkDdx,float2 artworkDdy,float3 dpdx,float3 dpdy,inout float3 normal,inout float3 base) {
    // Dedicated animated-looking standing waves (static in world space) only on
    // the new translucent pool water. Avoid extra trig on every other material.
    if(poolWater && normal.y>0.75){
        float waveA=sin(i.world.x*2.1+i.world.z*.75);
        float waveB=cos(i.world.z*2.8-i.world.x*.45);
        normal=normalize(normal+float3(.028*waveA,0,.025*waveB));
        base=lerp(base,float3(.055,.38,.55),.62);
    }
    #if defined(CSE_LT25_MAIN_012)
    [branch]
    #endif
    if (materialOpacity[i.mat].y > 0.5) {
        float2 duvdx=artworkDdx,duvdy=artworkDdy;
        float determinant=duvdx.x*duvdy.y-duvdx.y*duvdy.x;
        float uvScale2=dot(duvdx,duvdx)*dot(duvdy,duvdy);
        if (uvScale2>1e-30 && determinant*determinant>1e-10*uvScale2) {
            float handed=determinant<0.0?-1.0:1.0;
            float3 tangent = (dpdx * duvdy.y - dpdy * duvdx.y)*handed;
            float3 rawBitangent = (-dpdx * duvdy.x + dpdy * duvdx.x)*handed;
            tangent -= normal * dot(normal,tangent);
            float tangent2=dot(tangent,tangent);
            if(tangent2>1e-30){
                float3 detailNormal = normalize(normalMap.SampleGrad(wrapSampler,float3(i.uv,materialOpacity[i.mat].y-1.0),duvdx,duvdy).xyz*2.0-1.0);
            tangent *= rsqrt(tangent2);
            // DX11 raster: reuse the same tangent basis cross product in all profiles.
            float3 bitangentAxis=cross(normal,tangent);
            float3 bitangent = normalize(bitangentAxis) * (dot(bitangentAxis, rawBitangent) < 0.0 ? -1.0 : 1.0);
            // V17.600: a modest tangent-space gain restores visible material relief
            // without tessellation or changing silhouette geometry.
            normal = normalize(tangent * (detailNormal.x * 1.25) + bitangent * (detailNormal.y * 1.25) + normal * detailNormal.z);
            }
        }
    }
}

float lt2RasterSolarShadow(VSOut i,float3 dpdx,float3 dpdy) {
    float shadowFactor = 1.0;
    // With zero solar energy, every use of shadowFactor is multiplied by
    // daylight. Keep the legacy branch for LumaTrace and R001 A/B.
    // Derivatives before R001's potentially divergent solar-energy branch.
    float3 receiverN = cross(dpdx,dpdy);
    // Every shadowFactor contribution is multiplied by material daylight.
    // Do not fetch nine shadow texels at exactly zero solar energy in LT.
    [branch] if (materialDiffuse[i.mat].w != 0.0) {
    float3 shadowOffset = i.world - shadowBase;
    float shadowScale = shadowSize / (2.0 * shadowSpan);
    float2 shadowCenter = float2(zShadowDirection.w,shadowSize) * 0.5 - 0.5;
    float2 shadowCoord = float2(dot(shadowOffset, shadowRight), dot(shadowOffset, shadowUp)) * shadowScale + shadowCenter;
    int2 shadowPixel = int2(floor(shadowCoord + 0.5));
    float3 shadowDirection = zShadowDirection.xyz;
    float shadowDistance = shadowDist - dot(shadowOffset, shadowDirection);
    // L01: compare every PCF tap at its own receiver-plane depth.
    // Geometric normal excludes the material normal map and water waves.
    float receiverDot = dot(receiverN, shadowDirection);
    float2 receiverSlope = float2(0.0, 0.0);
    float receiverBias = 0.095;
    // Preserve the legacy bias at grazing/degenerate triangles.
    if (abs(receiverDot) > 0.05 * length(receiverN)) {
        receiverSlope = float2(dot(receiverN, zShadowDualRight.xyz), dot(receiverN, zShadowDualUp.xyz))
)";
inline constexpr char kShaderAfterEscargotB[] = R"(                      / (receiverDot * shadowScale);
        receiverBias = 0.005 + 0.000002 * abs(shadowDistance);
    }
    float fineWeight=1.0;
    [branch] if(zShadowGlobal.w>1.0){
        float edge=min(min(shadowCoord.x,shadowCoord.y),min(zShadowDirection.w-1.0-shadowCoord.x,shadowSize-1.0-shadowCoord.y));
        fineWeight=saturate((edge-2.0)/8.0);
    }
    // Zero weight means the fine result is discarded. Match the Vulkan path
    // and avoid all fine PCF/atlas reads in that part of the border.
    [branch] if (fineWeight>0.0 && shadowPixel.x >= 2 && shadowPixel.y >= 2 && shadowPixel.x < int(zShadowDirection.w) - 2 && shadowPixel.y < int(shadowSize) - 2) {
        [branch] if(zShadowDualRight.w>.5){
            int2 cell=int2(floor(shadowCoord));float2 f=shadowCoord-float2(cell);
            #if defined(CSE_ZFLOW_RASTER_027)
            float visible=zShadow027Quad(cell,f,shadowCoord,shadowDistance,receiverSlope,receiverBias);
            #else
            float visible=0.0;
            [unroll] for(int j=0;j<2;++j) [unroll] for(int k=0;k<2;++k){
                int2 tap=cell+int2(k,j);float2 delta=float2(tap)-shadowCoord;
                float weight=(k!=0?f.x:1.0-f.x)*(j!=0?f.y:1.0-f.y);
                visible+=weight*zShadow004Cell(tap,shadowDistance+dot(receiverSlope,delta),receiverSlope,receiverBias);
            }
            #endif
            shadowFactor=.16+.84*saturate(visible);
        } else {
        float visible = 0.0;
        // The separable 3-tap tent sums to 2.5-|offset| on each axis.
        const float2 centerDelta=float2(shadowPixel)-shadowCoord;
        const float3 tentX=max(float3(0,0,0),1.5-abs(centerDelta.x+float3(-1,0,1)));
        const float3 tentY=max(float3(0,0,0),1.5-abs(centerDelta.y+float3(-1,0,1)));
        const float weightSum=(2.5-abs(centerDelta.x))*(2.5-abs(centerDelta.y));
        #if defined(CSE_LT25_PCF_013)
        // Issue three independent depth reads before consuming the row. Preserve
        // all nine taps, receiver-plane comparisons and original sum order.
        const float quantBias=zShadow005Bias();
        [unroll] for(int sy=-1;sy<=1;++sy){
            int2 row=shadowPixel+int2(0,sy);
            float3 stored=float3(zShadow005Depth(row+int2(-1,0)),
                                 zShadow005Depth(row),
                                 zShadow005Depth(row+int2(1,0)));
            [unroll] for(int sx=-1;sx<=1;++sx){
                int2 tap=row+int2(sx,0);
                float2 delta=float2(tap)-shadowCoord;
                float weight=tentX[sx+1]*tentY[sy+1];
                float receiverDepth=shadowDistance+dot(receiverSlope,delta);
                visible+=weight*(receiverDepth<=stored[sx+1]+receiverBias+quantBias?1.0:0.0);
            }
        }
        #else
        [unroll] for (int sy = -1; sy <= 1; ++sy) [unroll] for (int sx = -1; sx <= 1; ++sx) { 
            int2 tap = shadowPixel + int2(sx, sy);
            float2 delta = float2(tap) - shadowCoord;
            float weight = tentX[sx+1] * tentY[sy+1];
            float storedDepth = zShadow005Depth(tap);
            float receiverDepth = shadowDistance + dot(receiverSlope, delta);
            visible += weight * (receiverDepth <= storedDepth + receiverBias + zShadow005Bias() ? 1.0 : 0.0);
        }
        #endif
        shadowFactor = 0.16 + 0.84 * visible / max(weightSum, 0.0001);
        }
        // Preserve the filtered coverage at the edge while reducing the
        // broad grey band produced by the tent filter on projected shadows.
        if((uint(zShadowGlobal.w)&1024u)!=0u){
            float coverage=saturate((shadowFactor-.16)/.84);
            shadowFactor=.16+.84*smoothstep(.22,.78,coverage);
        }
    }
    [branch] if(fineWeight<1.0){
        float globalFactor=zShadow005GlobalVisibility(shadowOffset,shadowDistance,receiverSlope,receiverBias,shadowScale);
        shadowFactor=fineWeight<=0.0?globalFactor:lerp(globalFactor,shadowFactor,fineWeight);
    }
    }
    return shadowFactor;
}

float3 lt2RasterLocalLights(VSOut i,bool poolWater,float roughness,float3 normal,float3 viewDir,float specularPower,uint authoredRaster,float3 base,float zmDiffuse,float3 specTint,float fresnel,float3 color) {
    // Keep the raster fallback's diffuse point lights. In LumaTrace mode,
    // visit local lights only for surfaces that can show a specular reflection.
    const bool localSpecEligible=poolWater || materialOpacity[i.mat].x<.65 ||
        roughness<.14 || (materialSpecular[i.mat].w>.08 && roughness<.50);
    // DX11-R007: no local lights means no local contribution in any profile.
    [branch] if(lightCount==0u)return color;
    #if defined(CSE_LT25_MAIN_012)
    [branch]
    #endif
    if(peripheralControls.w<.5 || localSpecEligible) {
#if defined(CSE_LT2_LIGHT_002)
    [branch] if(peripheralControls.w>.5 && lightCount==0u)return color;
#endif
    uint lightFirst,lightCandidates;
    bool indexed=zMemoryLightRange(i.world,lightFirst,lightCandidates);
    uint cachedWord=0xffffffffu,packedIds=0u;
    const float pointPower=(authoredRaster&16u)!=0u?specularPower:clamp(specularPower,8.0,120.0);
    [loop] for (uint j = 0; j < lightCandidates; ++j) {
        uint l=j;
        if(indexed){
            uint id=lightFirst+j,word=id>>2u;
            if(word!=cachedWord){packedIds=zMemoryLightGrid[4103u+word];cachedWord=word;}
            l=(packedIds>>((id&3u)*8u))&255u;
            if(l>=lightCount)continue;
        }
#if defined(CSE_RASTER_ZERO_LIGHT_050)
        // A zero-intensity light contributes neither diffuse nor specular.
        // Test before fetching positions, computing a distance or evaluating pow.
        [branch] if(lightColorIntensity[l].a==0.0)continue;
#endif
        float3 delta = lightPositionRadius[l].xyz - i.world;
        float radius = lightPositionRadius[l].w;
#if defined(M3D_V17_LIGHT_AABB_CULL)
        // Conservative light-volume rejection. A light outside ANY axis
        // cannot contribute. Expand radius to preserve the legacy squared
        // distance epsilon and avoid losing boundary pixels.
        [branch] if (radius > 0.0 &&
            all(abs(delta) <= radius * 1.000001)) {
#endif
#if defined(M3D_V17_OPTIMIZE_PIXELS)
        // Reject far lights before computing length()/sqrt. Allow a
        // conservative epsilon to keep the legacy threshold identical.
        float radius2 = radius * radius;
        float distance2 = dot(delta, delta);
        [branch] if (radius > 0.0 && distance2 <= radius2 * 1.000001) {
#endif
            float distanceToLight = length(delta);
            if (distanceToLight < radius && distanceToLight > 0.0001) {
                float edge = 1.0 - distanceToLight / radius;
                float3 toLight=delta/distanceToLight;
                float beam=zLightCone[l].w<0.0?1.0:saturate((dot(zLightCone[l].xyz,-toLight)-zLightCone[l].w)*4.0);
#if defined(CSE_LT2_LIGHT_002)
                // No diffuse/specular contribution when intensity or cone weight is zero.
                [branch] if(peripheralControls.w>.5 && (beam==0.0 || lightColorIntensity[l].a==0.0))continue;
#endif
                // DX11-R007: evaluate diffuse only when consumed, in every profile.
                [branch] if(peripheralControls.w<.5){
                    float lambert=saturate(dot(normal,toLight));
                    float3 localIrradiance=lightColorIntensity[l].rgb*(edge*edge*lightColorIntensity[l].a*lambert*.27*beam);
                    color += (colorControls.x>0.5 ? base*localIrradiance : localIrradiance)*zmDiffuse;
                }
#if defined(CSE_RASTER_ZERO_LIGHT_050)
                const float pointStrength=(authoredRaster&8u)!=0u?materialSpecular[i.mat].x:max(materialSpecular[i.mat].x,.035);
                [branch] if(localSpecEligible && pointStrength!=0.0 && beam!=0.0){
#else
                if(localSpecEligible){
#endif
                    float3 reflectedPoint=reflect(-toLight,normal);
                    float pointSpec=pow(saturate(dot(viewDir,reflectedPoint)),pointPower)
#if defined(CSE_RASTER_ZERO_LIGHT_050)
                        *pointStrength
#else
                        *((authoredRaster&8u)!=0u?materialSpecular[i.mat].x:max(materialSpecular[i.mat].x,.035))
#endif
                        *edge*edge*lightColorIntensity[l].a*.27*beam;
)";
inline constexpr char kShaderPart2[] = R"(                    color += specTint*lightColorIntensity[l].rgb*pointSpec
                        *(0.88+0.22*fresnel);
                }
            }
#if defined(M3D_V17_OPTIMIZE_PIXELS)
        }
#endif
#if defined(M3D_V17_LIGHT_AABB_CULL)
        }
#endif
    }
    }
    return color;
}

void lt2RasterIndirect(VSOut i,float3 normal,float3 diffuseBase,float ambientEnergy,float zmMetal,float4 diffuseTerms,float diffuse,float shadowFactor,inout float3 color,inout float environmentEnergy) {
    #if defined(CSE_LT25_MAIN_012)
    [branch]
    #endif
    if(hybridControls.x>0.5){
        // Indirect probes modify AMBIENT energy instead of adding an extra
        // full-strength light pass. This prevents washed-out concrete.
        float3 position=saturate((i.world-probeOrigin.xyz)*probeInvSpan.xyz);
        float4 probe=indirectProbes.SampleLevel(probeSampler,position,0);
        // LT binds the same probe SRV in both slots. Keep temporal blending
        // for baked GI only; do not sample the identical volume twice.
        if(hybridControls.w>.5 && hybridControls.w<=1.5){
            const float4 nextProbe=indirectProbesNext.SampleLevel(probeSampler,position,0);
            probe=lerp(probe,nextProbe,hybridControls.y);
        }
        if(hybridControls.w>1.5){
            // LumaTrace's lightweight GPU cache contains one diffuse bounce
            // from directly lit surfaces, bilinearly interpolated in space.
            const float3 bounce=max(probe.rgb,0.0);
            color+=diffuseBase*bounce;
            if(zmMetal>0.0)environmentEnergy+=dot(bounce,float3(.2126,.7152,.0722));
        }else{
            float skyVisibility=saturate(probe.a);
            float upward=saturate(normal.y*.5+.5);
            float existingAmbient=ambientEnergy;
            // Normalize the time-dependent sky color so daylight changes hue,
            // but doesn't create energy from a second hemispherical fill.
            float skyMean=max(dot(indirectSky.rgb,float3(.333333,.333333,.333333)),.001);
            float3 skyTint=lerp(float3(1.0,1.0,1.0),
                                indirectSky.rgb/skyMean,.22);
            // Retain up to 92% of the legacy ambient in open air, but only
            // 48% in occluded interiors. Static probe volume interpolates in XYZ.
            float3 accessibleSky=existingAmbient
                                 *lerp(.48,.92,skyVisibility)*skyTint;
            // Low-energy, material-colored bounce gives warmth to nearby walls
            // without washing out roofs. Decays in exposed outdoor probes.
            float3 reflected=indirectBounce.rgb*probe.rgb
                             *(.12+.18*(1.0-upward))
                             *(.80-.30*skyVisibility);
            float3 indirect=accessibleSky+reflected;
            if(hybridControls.w>.5){
                // The offline cache stores real surface-to-probe illumination.
                // Do not re-color it using the old empirical sky/bounce terms.
                indirect=max(probe.rgb,0.0);
            }
            color+=diffuseBase*(indirect-existingAmbient);
            if(zmMetal>0.0)environmentEnergy=dot(indirect,float3(.2126,.7152,.0722));
            // The existing shadow map and dynamic direct sun remain unchanged;
            // gently tint only the direct contribution at warm solar hours.
            float sunContribution=diffuseTerms.z*diffuse*shadowFactor*diffuseTerms.w;
            color+=diffuseBase*sunContribution*(indirectSun.rgb-1.0)*.40;
        }
    }
}

float3 lt2RasterDisplay(float3 color) {
    if(hybridControls.z>0.5){
        // Conservative display-referred shoulder, independently toggled.
        // IMPORTANT: no sRGB gamma here; the legacy back buffer is UNORM
        // and the V17.309 pow(1/2.2) incorrectly lifted ALL midtones.
        float3 linearPositive=max(color,0.0);
        color=linearPositive/(1.0+.70*max(linearPositive-.64,0.0));
    }
    if(colorControls.x>0.5){
        // Color is LINEAR; SRGB RTV encodes exactly once. A shared
        // luminance shoulder preserves chroma ratios while avoiding clips.
        float3 positive=max(color,0.0);
        float luminance=dot(positive,float3(.2126,.7152,.0722));
        float adjusted=luminance*colorControls.y;
        float compressed=adjusted/(1.0+.70*max(adjusted-.63,0.0));
        color=positive*(compressed/max(luminance,0.000001));
    }
    return color;
}

// LT2 Shader 002: exact constant R8 layer metadata, no approximation of
// authored nonconstant maps. A/B flags are compiled at device startup.
float lt2RasterRoughness(VSOut i,float2 dx,float2 dy,uint mask){
#if defined(CSE_LT2_TEXTURE_002)
    const uint code=(mask>>8u)&511u;
    [branch] if(peripheralControls.w>.5 && code>0u && code<=256u)
        return float(code-1u)/255.0;
#endif
    return roughnessMap.SampleGrad(wrapSampler,float3(i.uv,abs(materialSpecular[i.mat].z)-1.0),dx,dy);
}
float lt2RasterSolarSpecular(float3 viewDir,float3 normal,float power,float strength,float shadow,float daylight){
#if defined(CSE_RASTER_ARITHMETIC_045)
    // All three factors multiply the lobe. Avoid a general pow when it is zero.
    [branch] if(daylight==0.0 || strength==0.0 || shadow==0.0)return 0.0;
#endif
#if defined(CSE_LT2_LIGHT_002)
    [branch] if(peripheralControls.w>.5 && (daylight==0.0 || strength==0.0))return 0.0;
#endif
    float3 reflectedLight=reflect(-unitLight.xyz,normal);
    return pow(saturate(dot(viewDir,reflectedLight)),power)*strength*shadow*daylight;
}
float4 shadeMain(VSOut i,bool hybridRoute,out float3 hdr,out float opticalUsed,out float ambientShare) {
    hdr=0;opticalUsed=0;ambientShare=0;
    float2 artworkDdx=ddx(i.uv),artworkDdy=ddy(i.uv);
    float3 dpdx=ddx(i.world),dpdy=ddy(i.world);
    clipReflection(i);
    lt2RasterPeripheralClip(i);
    float3 base=lt2RasterAlbedo(i,artworkDdx,artworkDdy);
    float3 normal = normalize(i.n);
    const bool poolWater=materialEmission[i.mat].a < -0.5;
    lt2RasterSurfaceNormal(i,poolWater,artworkDdx,artworkDdy,dpdx,dpdy,normal,base);
    float diffuse = saturate(dot(normal, unitLight.xyz));
    float shadowFactor=lt2RasterSolarShadow(i,dpdx,dpdy);
    float4 diffuseTerms = materialDiffuse[i.mat];
    // Cheap hemispherical sky fill: upward surfaces receive slightly more
    // ambient daylight than vertical walls and undersides. Direct lighting
    // and the existing shadow map remain separate for stronger depth.
    float hemisphere=saturate(normal.y*0.5+0.5);
    float skyFill=lerp(0.86,1.10,hemisphere);
    float ambientEnergy=(diffuseTerms.x+diffuseTerms.y*diffuseTerms.w)*skyFill;
    float sunEnergy=diffuseTerms.z*diffuse*shadowFactor*diffuseTerms.w;
    const uint authoredRaster=uint(materialOpacity[i.mat].w);
    if(colorControls.x>0.5){
        // Neutral concrete previously received ~.74 ambient + .56 sun:
        // correct the LIGHT budget, not the pixels after they have clipped.
        float sunlightVisibility=saturate((shadowFactor-.16)/.84);
        float ambientBase=(authoredRaster&1u)!=0u?diffuseTerms.x:.055;
        float ambientDay=(authoredRaster&2u)!=0u?diffuseTerms.y:.280;
        float sunScale=(authoredRaster&4u)!=0u?diffuseTerms.z:.88;
        ambientEnergy=(ambientBase+ambientDay*diffuseTerms.w)*lerp(.77,1.03,hemisphere);
        sunEnergy=sunScale*diffuse*sunlightVisibility*diffuseTerms.w;
    }
    // Z Material: preserve the legacy shading of nonmetallic and optical surfaces.
    const float zmMetal=materialTextureDetail[i.mat].y;
    const float zmDiffuse=materialTextureDetail[i.mat].z;
    const float3 diffuseBase=base*zmDiffuse;
    float environmentEnergy=ambientEnergy;
    float3 color = diffuseBase*(ambientEnergy+sunEnergy)
                 + base*materialGlow[i.mat].rgb*materialGlow[i.mat].a;
    [branch] if(peripheralControls.w>.5 && i.primitiveId<lt2Bounds.x){
        [branch] if(lt2IndexBounds.y>0u)color+=diffuseBase*surfaceDiffuse(i.primitiveId,i.world);
        else color+=diffuseBase*lt2Diffuse(i.primitiveId,i.world,lumaTriangleRadiance[i.primitiveId].rgb);
    }
    color += materialEmission[i.mat].rgb * max(materialEmission[i.mat].a,0.0);
    // The old warm (28,13,4) constant tinted *every* night material brown.
    // Keep a tiny near-neutral floor instead; actual lamps add local warmth.
    color += float3(4.0, 5.0, 7.0) / 255.0 * (1.0 - diffuseTerms.w);
)";
inline constexpr char kShaderPart2B[] = R"(    float3 viewDir = normalize(eye - i.world);
    float roughness=lt2RasterRoughness(i,artworkDdx,artworkDdy,authoredRaster);
    if(zmMetal>0.0) roughness=clamp(roughness*materialTextureDetail[i.mat].w,.04,1.0);
    float specularPower = materialSpecular[i.mat].y;
    if (materialSpecular[i.mat].z > 0.5) {
        specularPower = clamp(2.0 / max(roughness * roughness, 0.0001) - 2.0, 8.0, 80.0);
    }
    float specular=lt2RasterSolarSpecular(viewDir,normal,specularPower,materialSpecular[i.mat].x,shadowFactor,diffuseTerms.w);
    // Use PBR metalness for the highlight tint and a cheap 5th-power
    // Schlick grazing response. This avoids another expensive pow() call.
    float metallic=saturate(materialSpecular[i.mat].w);
    float grazing=1.0-saturate(dot(viewDir,normal));
    float f2=grazing*grazing;
    float fresnel=f2*f2*grazing;
    float3 specTint=lerp(float3(178.0,202.0,214.0)/255.0,
                         saturate(base*1.2),metallic);
    if(colorControls.x>0.5){
        // Dielectrics use neutral Fresnel F0 ~4%, not metallic steel blue.
        // Keep glass specular response using transmission; maintain metals.
        float glazing=1.0-saturate(materialOpacity[i.mat].x);
        specTint=lerp(float3(.04,.04,.04),saturate(base),metallic);
        specTint=lerp(specTint,float3(.24,.26,.28),saturate(glazing*1.8));
    }
    color += specTint * specular * (0.88+0.22*fresnel);
    color=lt2RasterLocalLights(i,poolWater,roughness,normal,viewDir,specularPower,authoredRaster,base,zmDiffuse,specTint,fresnel,color);
    lt2RasterIndirect(i,normal,diffuseBase,ambientEnergy,zmMetal,diffuseTerms,diffuse,shadowFactor,color,environmentEnergy);
    [branch] if(zmMetal>0.0){
        const float reflectedY=2.0*saturate(dot(normal,viewDir))*normal.y-viewDir.y;
        const float directional=1.0+0.55*(1.0-roughness*roughness)*clamp(reflectedY,-1.0,1.0);
        color+=base*(zmMetal*max(environmentEnergy,0.0)*directional);
    }
    // Local stainless-steel approximation for the geode. A smooth sky/ground
    // response keeps the original metal appearance without projecting buildings.
    // The same material is used whether Z-Escargot is enabled or disabled.
    [branch] if((authoredRaster & (1u<<17u))!=0u){
        const float3 reflectedDir=reflect(-viewDir,normal);
        const float skyMix=smoothstep(-.20,.30,reflectedDir.y);
        const float3 ground=float3(.16,.15,.13)*lerp(.30,1.0,diffuseTerms.w);
        const float3 sky=max(skyColor,float3(.035,.045,.065));
        float3 environment=lerp(ground,sky,skyMix);
        const float sunAlignment=saturate(dot(reflectedDir,unitLight.xyz));
        const float sunLobe=pow(sunAlignment,lerp(80.0,12.0,saturate(roughness)));
        environment+=float3(1.0,.91,.76)*sunLobe*shadowFactor*diffuseTerms.w;
        color=lerp(color,environment*lerp(float3(1,1,1),base,.85),.50*metallic);
    }
    // Keep scene-linear radiance for the optional HDR bloom capture.
    hdr=max(color,0.0);
    // Only the diffuse ambient part receives screen-space contact occlusion.
    // Direct light, emission and optical reflections retain their intensity.
    const float3 luminance=float3(.2126,.7152,.0722);
    ambientShare=saturate(dot(max(diffuseBase*ambientEnergy,0),luminance)/
                          max(dot(hdr,luminance),1e-4));
    color=lt2RasterDisplay(color);
    if(poolWater){
        // Grazing-angle Fresnel, soft cool highlights and bottom visibility
        // through the transparent polygon. No DXR/SSR dependency.
        const float incidence=1.0-saturate(dot(normal,viewDir));
        const float fresnelWater=.02+.98*rasterFifthPower(incidence);
        float stripe=rasterFourteenthPower(saturate(.5+.5*sin(i.world.x*1.4+i.world.z*.37)));
        color=lerp(color,float3(.24,.57,.69),.07+fresnelWater*.20);
        color+=float3(.19,.32,.37)*stripe*(.025+.13*fresnelWater);
        // Underwater ladders must remain visible through the surface from the deck.
        // Avoid the former 45% high-angle opaque cyan veil.
        float opacity=lerp(.08,.24,saturate(fresnelWater*1.75));
        float3 reflectedScene;
        float coverage=1.0,escWeight=0.0;
        bool optical=sampleOptical(i,clamp(normal.xz*.35,-.04,.04),reflectedScene);
        // Water always tries its assigned Z-Escargot plane in hybrid mode.
        if(!optical)optical=sampleEscargot(i,reflectedScene,coverage,escWeight);
        if(optical){
            opticalUsed=1;
            const float reflectionWeight=saturate(.22+.62*fresnelWater)*coverage;
            color=lerp(color,reflectedScene,reflectionWeight);
            opacity=lerp(opacity,.62,saturate(fresnelWater*1.45)*coverage);
        }
        // Transmission controls the water's opacity continuously; its Fresnel
        // opacity remains the authored 100%-transmission appearance.
        const float authoredTransmission=1.0-saturate(materialOpacity[i.mat].x);
        opacity=1.0-authoredTransmission*(1.0-opacity);
        return float4(color,opacity);
    }
    // Fresnel-composite reflected opaque surroundings into original glass PBR.
    // The ordinary alpha blend still supplies transmission; this is NOT refraction.
    float3 reflected;
    if(sampleOptical(i,float2(0,0),reflected)){
        opticalUsed=1;
        float f0=saturate(materialOpacity[i.mat].z);
        float f=f0+(1.0-f0)*rasterFifthPower(1.0-saturate(abs(dot(normal,viewDir))));
        float alpha=saturate(materialOpacity[i.mat].x);
        float combined=f+(1.0-f)*alpha;
        return float4((reflected*f+color*alpha*(1.0-f))/max(combined,.00001),combined);
    }
    float escCoverage,escWeight;
    if((!hybridRoute || (i.receiverId!=0u && roughness<=.35)) &&
       sampleEscargot(i,reflected,escCoverage,escWeight)){
        opticalUsed=1;
        const float alpha=saturate(materialOpacity[i.mat].x);
        // A polished, almost opaque metal must not be composed as ordinary
        // dielectric glass merely because its authored transmission is 2%.
        if(zPlaneIds.z< -3.5 && escPacket[0].y>.5 && metallic>=.8 && alpha>=.9 && roughness<=.15){
            color=lerp(color,reflected,saturate(escWeight*escCoverage));
            return float4(color,alpha);
        }
        if(alpha<.999){
            const float f0=saturate(materialOpacity[i.mat].z);
            const float f=(f0+(1.0-f0)*rasterFifthPower(1.0-saturate(abs(dot(normal,viewDir)))))*escCoverage;
            const float combined=f+(1.0-f)*alpha;
            return float4((reflected*f+color*alpha*(1.0-f))/max(combined,.00001),combined);
        }
        color=lerp(color,reflected,saturate(escWeight*escCoverage));
    }
    return float4(color, materialOpacity[i.mat].x);
}
float4 PSMain(VSOut i):SV_TARGET {
    float3 hdr;float opticalUsed,ambientShare;return shadeMain(i,false,hdr,opticalUsed,ambientShare);
}
// The optional opaque capture also provides scene-linear HDR for bloom.
struct SsrMaterialOutput {
    float4 color:SV_Target0;float4 surface:SV_Target1;float4 hdr:SV_Target2;
};
SsrMaterialOutput materialOutput(VSOut i,bool hybridRoute){
    float2 dx=ddx(i.uv),dy=ddy(i.uv);
    uint authoredRaster=uint(materialOpacity[i.mat].w);
    float roughness=lt2RasterRoughness(i,dx,dy,authoredRaster);
    if(materialTextureDetail[i.mat].y>0.0)
        roughness=clamp(roughness*materialTextureDetail[i.mat].w,.04,1.0);
    float metallic=saturate(materialSpecular[i.mat].w);
    float f0=lerp(saturate(materialOpacity[i.mat].z),.85,metallic);
    SsrMaterialOutput o;
    float3 hdr;float opticalUsed,ambientShare;
    o.color=shadeMain(i,hybridRoute,hdr,opticalUsed,ambientShare);
    // The depth buffer describes opaque geometry. Transparent layers must
    // mask post effects at their own pixels, including water served by Z.
    bool isTransparentLayer=materialEmission[i.mat].a<-.5 || materialOpacity[i.mat].x<.999;
    if(isTransparentLayer && o.color.a<.001)discard;
    float postMask=isTransparentLayer?0.:1.0-saturate(opticalUsed);
    o.surface=float4(saturate(roughness),f0,postMask,ambientShare*postMask);
    o.hdr=float4(hdr,1);
    return o;
}
SsrMaterialOutput PSSsrMaterial(VSOut i){return materialOutput(i,false);}
SsrMaterialOutput PSSsrHybridMaterial(VSOut i){return materialOutput(i,true);}
)";

} // namespace m3d::dx11::shaders::raster
