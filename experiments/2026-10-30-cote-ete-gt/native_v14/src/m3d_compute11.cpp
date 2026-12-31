#include "m3d_engine.h"
#include "m3d_primary_quarter.h"
#include "m3d_compute_pbr_policy.h"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>
#include <wrl/client.h>
#include <filesystem>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <mutex>
#include <map>
#include <system_error>
#include <type_traits>
#include <algorithm>
using Microsoft::WRL::ComPtr;
namespace m3d {
namespace {
struct alignas(16) GpuNode { float mn[3]; uint32_t left; float mx[3]; uint32_t right; uint32_t first,count,pad0,pad1; };
struct alignas(16) GpuTri { float p0[3]; uint32_t material; float p1[3]; uint32_t pad0; float p2[3]; uint32_t pad1; float n0[3]; uint32_t pad2; float n1[3]; uint32_t pad3; float n2[3]; uint32_t pad4; float uv0[2],uv1[2],uv2[2],uvPad[2]; };
static_assert(sizeof(GpuTri)==128,"GPU triangle layout differs from HLSL");
// Source albedo/roughness/normal maps are uploaded separately to a texture array.
struct alignas(16) GpuMaterial {
 float albedo[3],roughnessScale,metallic,transmission,ior,dielectricF0;
 uint32_t flags,padding[3];
};
struct alignas(16) GpuLight { float position[3];float radius;float color[3];float intensity;uint32_t exterior;uint32_t padding[3]; float cone[4]; };
static_assert(sizeof(GpuLight)==64, "GPU point light layout mismatch");
static_assert(sizeof(GpuMaterial)==48, "GPU material buffer layout mismatch");
struct alignas(16) Params { float eye[3],tanHalf,forward[3],aspect,right[3],nearPlane,up[3],farPlane; uint32_t width,height,nodeCount,triangleCount,rootIndex,maxTraversal,materialCount,textureBaseSize; float sunDirection[3],ambientStrength; float skyZenith[3],skyStrength; float skyHorizon[3],sunStrength; float sunColor[3],skyFillStrength; uint32_t lightCount;float sceneLightScale,indirectFill;uint32_t gpuIndirectSamples;uint32_t adaptiveGI,indirectWidth,indirectHeight,primaryQuarter; float exteriorLightScale;uint32_t gpuIndirectBounces;uint32_t framePadding[2]; };
static_assert(sizeof(Params)%16==0, "GPU constant buffer must be aligned");
void v3(float* dst,V v){dst[0]=v.x;dst[1]=v.y;dst[2]=v.z;}
template<class T> bool makeSrv(ID3D11Device* d,const std::vector<T>& values,ComPtr<ID3D11ShaderResourceView>& srv){
 if(!compute_pbr::fitsStructuredBuffer(values.size(),sizeof(T)))return false;
 D3D11_BUFFER_DESC bd{};bd.ByteWidth=UINT(values.size()*sizeof(T));bd.Usage=D3D11_USAGE_IMMUTABLE;bd.BindFlags=D3D11_BIND_SHADER_RESOURCE;bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;bd.StructureByteStride=sizeof(T);
 D3D11_SUBRESOURCE_DATA sd{};sd.pSysMem=values.data();ComPtr<ID3D11Buffer> buf;
 if(FAILED(d->CreateBuffer(&bd,&sd,&buf)))return false;
 D3D11_SHADER_RESOURCE_VIEW_DESC vd{};vd.Format=DXGI_FORMAT_UNKNOWN;vd.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;vd.Buffer.NumElements=UINT(values.size());
 return SUCCEEDED(d->CreateShaderResourceView(buf.Get(),&vd,&srv));
}

// Shared per-material PBR mip chains, converted to an RGBA8 D3D11 texture array.
// Slices: material 0 (albedo, normal, roughness), material 1 (...), etc.
// Keep the GPU preview's memory bounded on integrated Intel GPUs.
constexpr uint32_t gpuTextureBaseSize=512;
uint32_t rgba8(uint32_t r,uint32_t g,uint32_t b){
 return 0xff000000u|(b<<16)|(g<<8)|r;
}
uint32_t colorRgba(uint32_t rgb){
 return rgba8((rgb>>16)&255u,(rgb>>8)&255u,rgb&255u);
}
uint32_t packed565Rgba(uint16_t packed){
 return rgba8(uint32_t((packed>>11)&31u)*255u/31u,
              uint32_t((packed>>5)&63u)*255u/63u,
              uint32_t(packed&31u)*255u/31u);
}
bool makePbrTextureArray(ID3D11Device* device,const std::vector<Material>& materials,
                         ComPtr<ID3D11ShaderResourceView>& view,std::wstring& error){
 if(materials.empty()||materials.size()>256){error=L"Nombre de matériaux incompatible avec PBR GPU";return false;}
 constexpr UINT levels=10; // 512,256,128,64,32,16,8,4,2,1
 const UINT slices=UINT(materials.size())*3u;
 const size_t subresourceCount=size_t(levels)*slices;
 std::vector<std::vector<uint32_t>> pixels(subresourceCount);
 // Several materials use identical 1x1 maps. Share their upload storage at
 // each mip size while retaining the original GPU array layout.
 std::map<uint64_t,std::vector<uint32_t>> constantPixels;
 std::vector<D3D11_SUBRESOURCE_DATA> subresources(subresourceCount);
 for(UINT materialIndex=0;materialIndex<materials.size();++materialIndex){
  const auto& material=materials[materialIndex];
  for(UINT kind=0;kind<3;++kind)for(UINT mip=0;mip<levels;++mip){
   const uint32_t size=gpuTextureBaseSize>>mip;
   const UINT index=D3D11CalcSubresource(mip,materialIndex*3u+kind,levels);
   auto& colors=pixels[index];
   const auto constantMip=[&](uint32_t color) {
    const uint64_t key=(uint64_t(size)<<32)|color;
    auto [entry,inserted]=constantPixels.try_emplace(key);
    if(inserted)entry->second.assign(size_t(size)*size,color);
    subresources[index].pSysMem=entry->second.data();
    subresources[index].SysMemPitch=size*4;
   };
   // Material texture resolutions are allowed to differ (64..2048).
   // The Compute atlas has a fixed 512px base to bound integrated-GPU memory.
   // Prefer an exact existing mip; otherwise use the nearest *higher*
   // resolution, or the largest available level for undersized materials.
   // This preserves all authored texels for exact matches and never rejects
   // an otherwise valid low-resolution material. Raster retains its own
   // high-resolution PBR textures unchanged.
   if(kind==0){
    const auto* level=compute_pbr::selectMip(material.colorMip,size);
    if(!level){
     error=L"Chaîne mip couleur vide ou invalide : matériau "
           +std::wstring(material.name.begin(),material.name.end());
     return false;
    }
    if(level->size==1){constantMip(colorRgba(level->p[0]));continue;}
    colors.resize(size_t(size)*size);
    const UINT sourceSize=level->size;
    for(UINT y=0;y<size;++y){
     const size_t srcY=size_t(y)*sourceSize/size;
     for(UINT x=0;x<size;++x){
      const size_t srcX=size_t(x)*sourceSize/size;
      colors[size_t(y)*size+x]=colorRgba(level->p[srcY*sourceSize+srcX]);
     }
    }
   }else{
    const auto& chain=kind==1?material.normalMip:material.roughnessMip;
    const auto* level=compute_pbr::selectMip(chain,size);
    // An absent normal map represents the unperturbed tangent-space normal.
    // Keep malformed authored chains visible as errors.
    if(!level && compute_pbr::useFlatNormal(kind,chain.empty())){
     constantMip(compute_pbr::flatNormalRgba);
     continue;
    }else if(!level){
     error=L"Chaîne mip normale/rugosité vide ou invalide : matériau "
           +std::wstring(material.name.begin(),material.name.end());
     return false;
    }else{
     if(level->size==1){
      const uint32_t rgb=packed565Rgba(level->p[0]),rough=rgb&255u;
      constantMip(kind==1?rgb:rgba8(rough,rough,rough));
      continue;
     }
     colors.resize(size_t(size)*size);
     const UINT sourceSize=level->size;
     for(UINT y=0;y<size;++y){
      const size_t srcY=size_t(y)*sourceSize/size;
      for(UINT x=0;x<size;++x){
       const size_t srcX=size_t(x)*sourceSize/size;
       const uint32_t rgb=packed565Rgba(level->p[srcY*sourceSize+srcX]);
       if(kind==1)colors[size_t(y)*size+x]=rgb;
       else{
        const uint32_t rough=rgb&255u;
        colors[size_t(y)*size+x]=rgba8(rough,rough,rough);
       }
      }
     }
    }
   }
   subresources[index].pSysMem=colors.data();
   subresources[index].SysMemPitch=size*4;
  }
 }
 D3D11_TEXTURE2D_DESC td{};
 td.Width=gpuTextureBaseSize;td.Height=gpuTextureBaseSize;
 td.ArraySize=slices;td.MipLevels=levels;td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
 td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
 ComPtr<ID3D11Texture2D> texture;
 if(FAILED(device->CreateTexture2D(&td,subresources.data(),&texture))){
  error=L"Allocation atlas de textures PBR GPU impossible";return false;
 }
 D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
 desc.Format=td.Format;desc.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
 desc.Texture2DArray.MostDetailedMip=0;
 desc.Texture2DArray.MipLevels=levels;
 desc.Texture2DArray.FirstArraySlice=0;
 desc.Texture2DArray.ArraySize=slices;
 if(FAILED(device->CreateShaderResourceView(texture.Get(),&desc,&view))){
  error=L"Lecture atlas PBR GPU impossible";return false;
 }
 return true;
}

uint64_t hashScene(const Scene& scene) {
 uint64_t h=14695981039346656037ull;
 auto bytes=[&](const void* data,size_t length){
  const auto* p=static_cast<const unsigned char*>(data);
  for(size_t i=0;i<length;++i){h^=p[i];h*=1099511628211ull;}
 };
 auto scalar=[&](const auto& x){bytes(&x,sizeof(x));};
 scalar(scene.root);
 for(const auto& obj:scene.obj){
  // Hash only meaningful geometry values, not padding or container addresses.
  scalar(obj.kind);scalar(obj.mat);
  for(const V v:{obj.mn,obj.mx,obj.a,obj.b,obj.c,obj.n0,obj.n1,obj.n2,obj.uv0,obj.uv1,obj.uv2}){
   scalar(v.x);scalar(v.y);scalar(v.z);
  }
 }
 for(const auto& node:scene.node){
  for(const V v:{node.mn,node.mx}){scalar(v.x);scalar(v.y);scalar(v.z);}
  scalar(node.left);scalar(node.right);scalar(node.start);scalar(node.count);
 }
 if(!scene.order.empty())bytes(scene.order.data(),scene.order.size()*sizeof(scene.order[0]));
 for(const auto& l:scene.lights){
  scalar(l.p.x);scalar(l.p.y);scalar(l.p.z);
  scalar(l.radius);scalar(l.intensity);scalar(l.exterior);
  scalar(l.color.x);scalar(l.color.y);scalar(l.color.z);
   scalar(l.emissionDirection.x);scalar(l.emissionDirection.y);scalar(l.emissionDirection.z);scalar(l.coneCos);
 }
 for(const auto& m:scene.mat){
  bytes(m.name.data(),m.name.size());
  scalar(m.reflectivityPercent);scalar(m.transmissionPercent);
  scalar(m.refractiveIndex);scalar(m.metallic);scalar(m.roughnessScale);
  for(const auto& mip:m.colorMip){
   scalar(mip.size);
   if(!mip.p.empty())bytes(mip.p.data(),mip.p.size()*sizeof(uint32_t));
  }
  for(const auto* chain:{&m.normalMip,&m.roughnessMip}){
   for(const auto& mip:*chain){
    scalar(mip.size);
    if(!mip.p.empty())bytes(mip.p.data(),mip.p.size()*sizeof(uint16_t));
   }
  }
 }
 return h;
}
struct ComputeCache {
 std::mutex mutex;
 bool warp=false;
 uint64_t sceneHash=0;
 uint64_t sceneRevision=0;
 bool trackedScene=false;
 bool sceneReady=false;
 bool shaderTimeSet=false;
 UINT groupX=8,groupY=8;
 std::filesystem::file_time_type shaderTime{};
 UINT w=0,h=0,nodeCount=0,triangleCount=0,materialCount=0,lightCount=0;
 UINT indirectWidth=0,indirectHeight=0;
 bool indirectValid=false;
 Params cachedIndirectParams{};
 ComPtr<ID3D11Device> device;
 ComPtr<ID3D11DeviceContext> ctx;
 ComPtr<ID3D11ComputeShader> shader,indirectShader;
 ComPtr<ID3D11Texture2D> indirectLight,indirectGeo;
 ComPtr<ID3D11ShaderResourceView> indirectLightSrv,indirectGeoSrv;
 ComPtr<ID3D11UnorderedAccessView> indirectLightUav,indirectGeoUav;
 ComPtr<ID3D11ShaderResourceView> srv0,srv1,srv2,srv3,srv4,srv5;
 ComPtr<ID3D11SamplerState> sampler;
 ComPtr<ID3D11Buffer> constant;
 ComPtr<ID3D11Texture2D> output,staging;
 ComPtr<ID3D11UnorderedAccessView> uav;
 void releaseScene(){
  if(ctx)ctx->ClearState();
  indirectLight.Reset();indirectGeo.Reset();indirectLightSrv.Reset();indirectGeoSrv.Reset();
  indirectLightUav.Reset();indirectGeoUav.Reset();
  indirectWidth=0;indirectHeight=0;indirectValid=false;
  srv0.Reset();srv1.Reset();srv2.Reset();srv3.Reset();srv4.Reset();srv5.Reset();
  output.Reset();staging.Reset();uav.Reset();
  sceneReady=false;w=0;h=0;sceneHash=0;sceneRevision=0;trackedScene=false;
  nodeCount=triangleCount=materialCount=lightCount=0;
 }
 void reset(){
  releaseScene();
  ctx.Reset();device.Reset();shader.Reset();indirectShader.Reset();
  sampler.Reset();constant.Reset();shaderTimeSet=false;
 }
};
ComputeCache& computeCache(){static ComputeCache cache;return cache;}

}
void releaseCompute11SceneResources(){
 auto& c=computeCache();std::lock_guard<std::mutex> guard(c.mutex);
 c.releaseScene();
}
bool renderCompute11Preview(const Scene& scene,const Camera& cam,int w,int h,
                             std::vector<uint32_t>& pixels,Stats& stats,std::wstring& error,
                             unsigned giBounces,unsigned giSamples,int adaptiveGI){
 const auto begin=std::chrono::steady_clock::now();
 if(w<=0||h<=0||w>8192||h>8192){error=L"Résolution Compute invalide";return false;}
 if(scene.root<0||scene.node.empty()||scene.order.empty()){error=L"BVH absent";return false;}
 if(scene.obj.size()>UINT32_MAX||scene.node.size()>UINT32_MAX||scene.order.size()>UINT32_MAX){
  error=L"Scène trop grande";return false;
 }
 if(!compute_pbr::fitsStructuredBuffer(scene.obj.size(),sizeof(GpuTri)) ||
    !compute_pbr::fitsStructuredBuffer(scene.node.size(),sizeof(GpuNode)) ||
    !compute_pbr::fitsStructuredBuffer(scene.order.size(),sizeof(uint32_t))){
  error=L"Compute DX11 : géométrie trop grande pour les buffers 32 bits.";return false;
 }
 for(const auto& o:scene.obj)if(o.kind!=Kind::Triangle){
  error=L"Compute nécessite des triangles";return false;
 }
 if(scene.mat.empty()){error=L"Aucun matériau";return false;}
 // The D3D11 immediate context is single-threaded here. Hold this mutex
 // for the entire render, staging readback included, to prevent state races.
 auto& c=computeCache();
 std::lock_guard<std::mutex> guard(c.mutex);
 const char* forceWarp=std::getenv("M3D_V16_FORCE_WARP");
 const bool warp=forceWarp&&std::strcmp(forceWarp,"1")==0;
 if(c.device.Get()==nullptr||c.warp!=warp){
  c.reset();
  const D3D_DRIVER_TYPE driver=warp?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE;
  D3D_FEATURE_LEVEL feature{};
  const HRESULT hr=D3D11CreateDevice(nullptr,driver,nullptr,0,nullptr,0,
                      D3D11_SDK_VERSION,&c.device,&feature,&c.ctx);
  if(FAILED(hr)||feature<D3D_FEATURE_LEVEL_11_0){
   c.reset();error=L"Direct3D11 Compute Shader 5.0 indisponible";return false;
  }
  c.warp=warp;
 }
 wchar_t executable[MAX_PATH]{};
 GetModuleFileNameW(nullptr,executable,MAX_PATH);
 const auto shaderPath=std::filesystem::path(executable).parent_path()/L"shaders"/L"m3d_raytrace_compute.hlsl";
 std::error_code fsError;
 const auto modified=std::filesystem::last_write_time(shaderPath,fsError);
 if(fsError){error=L"Shader HLSL absent : "+shaderPath.wstring();return false;}
 UINT groupX=8,groupY=8;
 const char* shape=std::getenv("CSE_WARP_GPC_GROUP_004");
 if(shape&&std::strcmp(shape,"16x4")==0){groupX=16;groupY=4;}
 else if(shape&&std::strcmp(shape,"32x2")==0){groupX=32;groupY=2;}
 else if(shape&&std::strcmp(shape,"8x4")==0){groupX=8;groupY=4;}
 else if(shape&&std::strcmp(shape,"16x8")==0){groupX=16;groupY=8;}
 const std::string gx=std::to_string(groupX),gy=std::to_string(groupY);
 const D3D_SHADER_MACRO macros[]={{"CSE_GPC_GROUP_X",gx.c_str()},{"CSE_GPC_GROUP_Y",gy.c_str()},{nullptr,nullptr}};
 if(c.groupX!=groupX||c.groupY!=groupY||c.shader.Get()==nullptr||c.indirectShader.Get()==nullptr||
    !c.shaderTimeSet||c.shaderTime!=modified){
  // Compile both kernels from the same HLSL file as one atomic replacement.
  auto compile=[&](const char* entry,ComPtr<ID3D11ComputeShader>& result)->bool {
   ComPtr<ID3DBlob> bytecode,diagnostics;
   const HRESULT hr=D3DCompileFromFile(shaderPath.c_str(),macros,
          D3D_COMPILE_STANDARD_FILE_INCLUDE,entry,"cs_5_0",
          D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&bytecode,&diagnostics);
   if(FAILED(hr)){
    error=L"Compilation HLSL impossible : "+shaderPath.wstring();
    if(diagnostics&&diagnostics->GetBufferPointer()){
     const char* msg=static_cast<const char*>(diagnostics->GetBufferPointer());
     error+=L" (";
     for(size_t j=0;msg[j]&&j<400;++j)error.push_back(wchar_t(uint8_t(msg[j])));
     error+=L")";
    }
    return false;
   }
   // GPC-R010: verify compiled group dimensions against host dispatch.
   ComPtr<ID3D11ShaderReflection> reflection;
   if(FAILED(D3DReflect(bytecode->GetBufferPointer(),bytecode->GetBufferSize(),
                       __uuidof(ID3D11ShaderReflection),reinterpret_cast<void**>(reflection.GetAddressOf())))){
    error=L"Reflection HLSL impossible";return false;
   }
   UINT actualX=0,actualY=0,actualZ=0;
   reflection->GetThreadGroupSize(&actualX,&actualY,&actualZ);
   if(actualX!=groupX||actualY!=groupY||actualZ!=1u){
    error=L"Dimensions du groupe HLSL incompatibles avec le dispatch";return false;
   }
   if(FAILED(c.device->CreateComputeShader(bytecode->GetBufferPointer(),
                                           bytecode->GetBufferSize(),nullptr,&result))){
    error=L"CreateComputeShader impossible";return false;
   }
   return true;
  };
  ComPtr<ID3D11ComputeShader> primary,indirect;
  if(!compile("CSMain",primary)||!compile("CSIndirect",indirect))return false;
  c.shader=primary;c.indirectShader=indirect;c.shaderTime=modified;
  c.shaderTimeSet=true;c.indirectValid=false;c.groupX=groupX;c.groupY=groupY;
 }
 // V16 runtime scenes have unique identity + explicit modification revision:
 // no full scan of their 2048-pixel PBR mip chains on every camera movement.
 // External/legacy scenes with no identity retain the original full hash;
 // they can still be edited without an explicit revision.
 const bool tracked=scene.gpuCacheIdentity!=0;
 const uint64_t key=tracked?scene.gpuCacheIdentity:hashScene(scene);
 const uint64_t revision=tracked?scene.gpuCacheRevision:0;
 const bool sceneUpload=!c.sceneReady||c.trackedScene!=tracked||
                         c.sceneHash!=key||c.sceneRevision!=revision;
 if(sceneUpload){
  c.indirectValid=false;
  std::vector<GpuNode> nodes;nodes.reserve(scene.node.size());
  for(const auto& n:scene.node){
   if(n.count<0||n.start<0||uint64_t(n.start)+uint64_t(n.count)>scene.order.size()||
      (n.count==0&&(n.left<0||n.right<0))){
    error=L"BVH invalide";return false;
   }
   GpuNode g{};v3(g.mn,n.mn);v3(g.mx,n.mx);g.left=uint32_t(n.left);
   g.right=uint32_t(n.right);g.first=uint32_t(n.start);
   g.count=uint32_t(n.count);nodes.push_back(g);
  }
  std::vector<GpuTri> triangles;triangles.reserve(scene.obj.size());
  for(const auto& o:scene.obj){
   GpuTri t{};v3(t.p0,o.a);v3(t.p1,o.b);v3(t.p2,o.c);
   v3(t.n0,o.n0);v3(t.n1,o.n1);v3(t.n2,o.n2);t.material=o.mat;
   t.uv0[0]=o.uv0.x;t.uv0[1]=o.uv0.y;
   t.uv1[0]=o.uv1.x;t.uv1[1]=o.uv1.y;
   t.uv2[0]=o.uv2.x;t.uv2[1]=o.uv2.y;
   if(t.material>=scene.mat.size()){error=L"Triangle sans matériau";return false;}
   triangles.push_back(t);
  }
  for(const uint32_t i:scene.order)if(i>=triangles.size()){
   error=L"Index de triangle BVH invalide";return false;
  }
  std::vector<GpuMaterial> materials;materials.reserve(scene.mat.size());
  for(const auto& m:scene.mat){
   GpuMaterial g{};
   uint32_t rgb=0xb0b0b0u;
   if(!m.colorMip.empty()&&!m.colorMip.back().p.empty())rgb=m.colorMip.back().p[0];
   g.albedo[0]=float((rgb>>16)&255u)/255.f;
   g.albedo[1]=float((rgb>>8)&255u)/255.f;
   g.albedo[2]=float(rgb&255u)/255.f;
   g.roughnessScale=m.roughnessScale;
   g.metallic=std::clamp(m.metallic,0.f,1.f);
   g.transmission=float(m.transmissionPercent)/100.f;
   g.ior=m.refractiveIndex;
   g.flags=(m.name=="v653_zorb_mirror"?1u:0u) |
       (m.normalMip.empty()?0u:compute_pbr::normalMapFlag);
   g.dielectricF0=m.reflectivityPercent?
       std::clamp(float(m.reflectivityPercent)*.01f,.02f,.95f):.04f;
   materials.push_back(g);
  }
  // Only scene-authored lights belong to the V16 scene. This is the same
  // scene.lights list used by CPU offlinePbrShade().
  std::vector<GpuLight> lights;lights.reserve(std::max<size_t>(1,scene.lights.size()));
  auto appendSceneLight=[&](const Light& l){
   GpuLight g{};v3(g.position,l.p);g.radius=l.radius;
   g.color[0]=l.color.x/255.f;
   g.color[1]=l.color.y/255.f;
   g.color[2]=l.color.z/255.f;
   g.intensity=l.intensity;g.exterior=l.exterior?1u:0u;v3(g.cone,l.emissionDirection);g.cone[3]=l.coneCos;
   lights.push_back(g);
  };
  // Exterior sources must survive the 64-light compute shader cap.
  for(const auto& l:scene.lights)if(l.exterior)appendSceneLight(l);
  for(const auto& l:scene.lights)if(!l.exterior)appendSceneLight(l);
  if(lights.empty())lights.push_back(GpuLight{}); // valid nonempty SRV with lightCount=0
  ComPtr<ID3D11ShaderResourceView> s0,s1,s2,s3,s4,s5;
  if(!makeSrv(c.device.Get(),nodes,s0)||!makeSrv(c.device.Get(),triangles,s1)||
     !makeSrv(c.device.Get(),scene.order,s2)||!makeSrv(c.device.Get(),materials,s3)){
   error=L"Allocation BVH/matériaux GPU impossible";return false;
  }
  if(!makePbrTextureArray(c.device.Get(),scene.mat,s4,error))return false;
  if(!makeSrv(c.device.Get(),lights,s5)){
   error=L"Allocation des lumieres V16 GPU impossible";return false;
  }
  c.srv0=s0;c.srv1=s1;c.srv2=s2;c.srv3=s3;c.srv4=s4;c.srv5=s5;
  c.sceneHash=key;c.sceneRevision=revision;c.trackedScene=tracked;
  c.nodeCount=uint32_t(nodes.size());
  c.triangleCount=uint32_t(triangles.size());c.materialCount=uint32_t(materials.size());
  c.lightCount=uint32_t(scene.lights.size());
  c.sceneReady=true;
 }
 if(c.constant.Get()==nullptr){
  D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(Params);
  desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
  if(FAILED(c.device->CreateBuffer(&desc,nullptr,&c.constant))){
   error=L"Allocation des constantes GPU impossible";return false;
  }
 }
 if(c.sampler.Get()==nullptr){
  D3D11_SAMPLER_DESC desc{};desc.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  desc.AddressU=D3D11_TEXTURE_ADDRESS_WRAP;
  desc.AddressV=D3D11_TEXTURE_ADDRESS_WRAP;
  desc.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
  desc.MinLOD=0;desc.MaxLOD=D3D11_FLOAT32_MAX;
  if(FAILED(c.device->CreateSamplerState(&desc,&c.sampler))){
   error=L"Samplers PBR GPU indisponibles";return false;
  }
 }
 if(c.output.Get()==nullptr||c.w!=UINT(w)||c.h!=UINT(h)){
  D3D11_TEXTURE2D_DESC desc{};desc.Width=UINT(w);desc.Height=UINT(h);
  desc.MipLevels=1;desc.ArraySize=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
  desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;
  desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
  ComPtr<ID3D11Texture2D> output,staging;
  ComPtr<ID3D11UnorderedAccessView> view;
  if(FAILED(c.device->CreateTexture2D(&desc,nullptr,&output))||
     FAILED(c.device->CreateUnorderedAccessView(output.Get(),nullptr,&view))){
   error=L"Allocation de l'image GPU impossible";return false;
  }
  desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;
  desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  if(FAILED(c.device->CreateTexture2D(&desc,nullptr,&staging))){
   error=L"Lecture de l'image GPU impossible";return false;
  }
  c.output=output;c.staging=staging;c.uav=view;c.w=UINT(w);c.h=UINT(h);
  c.indirectValid=false;
 }
 Params params{};std::memset(&params,0,sizeof(params));
 v3(params.eye,cam.eye);params.tanHalf=cam.tanHalf;
 v3(params.forward,cam.f);params.aspect=cam.aspect;v3(params.right,cam.r);
 params.nearPlane=.0001f;v3(params.up,cam.u);params.farPlane=100000.f;
 params.width=uint32_t(w);params.height=uint32_t(h);
 params.primaryQuarter=primaryQuarterEnabled()?1u:0u;
 params.nodeCount=c.nodeCount;params.triangleCount=c.triangleCount;
 params.rootIndex=uint32_t(scene.root);
 params.maxTraversal=uint32_t(std::min<size_t>(1000000,scene.node.size()*4+1));
 params.materialCount=c.materialCount;params.textureBaseSize=gpuTextureBaseSize;
 v3(params.sunDirection,sun);params.ambientStrength=0.f;
 params.skyZenith[0]=skyZenith.x/255.f;params.skyZenith[1]=skyZenith.y/255.f;
 params.skyZenith[2]=skyZenith.z/255.f;
 params.skyHorizon[0]=skyHorizon.x/255.f;params.skyHorizon[1]=skyHorizon.y/255.f;
 params.skyHorizon[2]=skyHorizon.z/255.f;
 params.skyStrength=1.f;
 // Match CPU offlinePbrShade() direct solar radiance exactly.
 params.sunStrength=2.8f*daylight;
 params.sunColor[0]=sunTint.x/255.f;
 params.sunColor[1]=sunTint.y/255.f;
 params.sunColor[2]=sunTint.z/255.f;
 params.skyFillStrength=0.f;
 params.lightCount=std::min<uint32_t>(c.lightCount,64u);
 params.sceneLightScale=.42f+.58f*(1.f-daylight);
 params.exteriorLightScale=lampFactor;
 params.indirectFill=0.f;
 // V17 UI calls pass explicit profile values. Older tools keep their
 // historical default and environment-variable override for A/B diagnostics.
 const bool explicitProfile=giSamples!=~0u;
 params.gpuIndirectSamples=explicitProfile?std::clamp(giSamples,0u,4u):2u;
 if(!explicitProfile)if(const char* quality=std::getenv("M3D_V16_GPU_GI_SAMPLES")){
  const int n=std::atoi(quality);
  params.gpuIndirectSamples=uint32_t(std::clamp(n,0,4));
 }
 params.gpuIndirectBounces=std::clamp(giBounces?giBounces:1u,1u,4u);
 // Default to a half-resolution diffuse GI cache: 1/4 the pixel count
 // for secondary BVH queries. The Full HD direct/PBR/glass pass is unchanged.
 // M3D_V16_GPU_GI_ADAPTIVE=0 is the exact full-res reference mode.
 const char* adaptiveEnv=std::getenv("M3D_V16_GPU_GI_ADAPTIVE");
 const bool useAdaptive=adaptiveGI>=0?adaptiveGI!=0:
                        !(adaptiveEnv&&std::strcmp(adaptiveEnv,"0")==0);
 params.adaptiveGI=(params.gpuIndirectSamples>0u&&useAdaptive)?1u:0u;
 params.indirectWidth=uint32_t((w+1)/2);params.indirectHeight=uint32_t((h+1)/2);
 if(params.adaptiveGI&&(c.indirectLight.Get()==nullptr||c.indirectGeo.Get()==nullptr||
                        c.indirectWidth!=params.indirectWidth||
                        c.indirectHeight!=params.indirectHeight)){
  // 960x540 x 2 RGBA16F textures ~= 8.3 MB, compatible with Intel iGPUs.
  const auto makeHalfRes=[&](ComPtr<ID3D11Texture2D>& tex,
                            ComPtr<ID3D11ShaderResourceView>& srv,
                            ComPtr<ID3D11UnorderedAccessView>& uav)->bool {
   D3D11_TEXTURE2D_DESC desc{};
   desc.Width=params.indirectWidth;desc.Height=params.indirectHeight;
   desc.MipLevels=1;desc.ArraySize=1;desc.SampleDesc.Count=1;
   desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
   desc.Usage=D3D11_USAGE_DEFAULT;
   desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
   return SUCCEEDED(c.device->CreateTexture2D(&desc,nullptr,&tex))&&
          SUCCEEDED(c.device->CreateShaderResourceView(tex.Get(),nullptr,&srv))&&
          SUCCEEDED(c.device->CreateUnorderedAccessView(tex.Get(),nullptr,&uav));
  };
  c.indirectLight.Reset();c.indirectGeo.Reset();
  c.indirectLightSrv.Reset();c.indirectGeoSrv.Reset();
  c.indirectLightUav.Reset();c.indirectGeoUav.Reset();
  if(!makeHalfRes(c.indirectLight,c.indirectLightSrv,c.indirectLightUav)||
     !makeHalfRes(c.indirectGeo,c.indirectGeoSrv,c.indirectGeoUav)){
   // Optional UAV formats vary by D3D11 hardware. Preserve full-resolution
   // rendering instead of failing to open on an older integrated GPU.
   c.indirectLight.Reset();c.indirectGeo.Reset();
   c.indirectLightSrv.Reset();c.indirectGeoSrv.Reset();
   c.indirectLightUav.Reset();c.indirectGeoUav.Reset();
   c.indirectWidth=0;c.indirectHeight=0;c.indirectValid=false;
   params.adaptiveGI=0u;
  }else{
   c.indirectWidth=params.indirectWidth;
   c.indirectHeight=params.indirectHeight;
   c.indirectValid=false;
  }
 }
 ID3D11Buffer* cbuff[]={c.constant.Get()};
 ID3D11SamplerState* samplers[]={c.sampler.Get()};
 ID3D11ShaderResourceView* sceneSrvs[8]={
       c.srv0.Get(),c.srv1.Get(),c.srv2.Get(),
       c.srv3.Get(),c.srv4.Get(),c.srv5.Get(),nullptr,nullptr};
 ID3D11ShaderResourceView* nullSrvs[8]={};
 ID3D11UnorderedAccessView* nullUavs[3]={};
 c.ctx->CSSetSamplers(0,1,samplers);
 c.ctx->CSSetConstantBuffers(0,1,cbuff);
 // GPC-R008: both kernels consume the same immutable frame parameters.
 c.ctx->UpdateSubresource(c.constant.Get(),0,nullptr,&params,0,0);

 if(params.adaptiveGI){
  // Cached GI is ONLY reused for an identical scene, camera, sunlight,
  // viewport, material revision and sample count.
  const bool recompute=!c.indirectValid||
      std::memcmp(&params,&c.cachedIndirectParams,sizeof(Params))!=0;
  if(recompute){
   c.ctx->CSSetShader(c.indirectShader.Get(),nullptr,0);
   c.ctx->CSSetShaderResources(0,8,sceneSrvs);
   ID3D11UnorderedAccessView* giViews[3]={
        nullptr,c.indirectLightUav.Get(),c.indirectGeoUav.Get()};
   c.ctx->CSSetUnorderedAccessViews(0,3,giViews,nullptr);
   c.ctx->Dispatch((params.indirectWidth+groupX-1u)/groupX,
                   (params.indirectHeight+groupY-1u)/groupY,1u);
   // D3D11 forbids the same texture bound as UAV and SRV concurrently.
   c.ctx->CSSetUnorderedAccessViews(0,3,nullUavs,nullptr);
   c.cachedIndirectParams=params;c.indirectValid=true;
  }
  sceneSrvs[6]=c.indirectLightSrv.Get();
  sceneSrvs[7]=c.indirectGeoSrv.Get();
 }
 c.ctx->CSSetShader(c.shader.Get(),nullptr,0);
 c.ctx->CSSetShaderResources(0,8,sceneSrvs);
 ID3D11UnorderedAccessView* mainViews[3]={c.uav.Get(),nullptr,nullptr};
 c.ctx->CSSetUnorderedAccessViews(0,3,mainViews,nullptr);
 // Quarter mode submits one GPU thread per real ray: an even-even
 // full-resolution pixel. All unsampled texels are overwritten on CPU
 // during the nearest-donor reconstruction after readback.
 const UINT rayWidth=params.primaryQuarter?UINT((w+1)/2):UINT(w);
 const UINT rayHeight=params.primaryQuarter?UINT((h+1)/2):UINT(h);
 c.ctx->Dispatch((rayWidth+groupX-1u)/groupX,(rayHeight+groupY-1u)/groupY,1u);
 c.ctx->CSSetUnorderedAccessViews(0,3,nullUavs,nullptr);
 c.ctx->CSSetShaderResources(0,8,nullSrvs);
 ID3D11SamplerState* noSampler=nullptr;
 c.ctx->CSSetSamplers(0,1,&noSampler);
 c.ctx->CopyResource(c.staging.Get(),c.output.Get());
 D3D11_MAPPED_SUBRESOURCE mapped{};
 if(FAILED(c.ctx->Map(c.staging.Get(),0,D3D11_MAP_READ,0,&mapped))){
  error=L"Lecture du résultat GPU impossible";
  if(FAILED(c.device->GetDeviceRemovedReason()))c.reset();
  return false;
 }
 pixels.resize(size_t(w)*size_t(h));
 // RGBA8 typed UAV is supported by D3D11 feature level 11:
 // it cuts output/staging bandwidth by 4x versus RGBA32F without an extra
 // float-to-byte conversion pass on the CPU.
 const int readStep=params.primaryQuarter?2:1;
 // Quarter mode reads only written texels; full mode has no per-pixel branch.
 for(int y=0;y<h;y+=readStep){
  const uint8_t* row=static_cast<const uint8_t*>(mapped.pData)+size_t(y)*mapped.RowPitch;
  for(int x=0;x<w;x+=readStep){
   // GPC-R009: one unaligned-safe packed load; Windows D3D11 is little endian.
   uint32_t rgba;
   std::memcpy(&rgba,row+size_t(x)*4,sizeof(rgba));
   pixels[size_t(y)*w+x]=0xff000000u|
                           ((rgba&0x000000ffu)<<16)|
                           (rgba&0x0000ff00u)|
                           ((rgba&0x00ff0000u)>>16);
  }
 }
 c.ctx->Unmap(c.staging.Get(),0);
 if(params.primaryQuarter)reconstructQuarterPixels(pixels,w,h);
 stats.primarySamples=params.primaryQuarter?primaryQuarterSampleCount(w,h):
                      uint64_t(w)*uint64_t(h);
 stats.gpu=true;
 stats.ms=std::chrono::duration<double,std::milli>(
              std::chrono::steady_clock::now()-begin).count();
 return true;
}
}

#else
namespace m3d { void releaseCompute11SceneResources(){} bool renderCompute11Preview(const Scene&,const Camera&,int,int,std::vector<uint32_t>&,Stats&,std::wstring& error,unsigned,unsigned,int){error=L"Compute D3D11 uniquement sous Windows";return false;} }
#endif
