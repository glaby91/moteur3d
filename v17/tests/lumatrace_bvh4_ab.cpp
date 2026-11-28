// Diagnostic only: exact production shader/BVH4 versus three additional vertex samples.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "src/m3d_lumatrace_shader.h"
#include "src/m3d_lumatrace_adaptive.h"
#include "src/m3d_surface_continuity.h"
#include "src/m3d_v16_bridge.h"
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDebug>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <chrono>
#include <thread>
#include <array>
#include <vector>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <algorithm>
#include <limits>
#include <cstddef>
#include <string>
#if defined(min) || defined(max)
#error Windows min/max macros must not be enabled for the LumaTrace benchmark.
#endif

namespace m3d::luma_ab {
using Microsoft::WRL::ComPtr;
using Clock=std::chrono::steady_clock;
using F4=std::array<float,4>;
struct Vertex {float p[3];uint32_t n;float uv[2];uint32_t mat,id,receiver;};
static_assert(sizeof(Vertex)==36 && offsetof(Vertex,n)==12 && offsetof(Vertex,id)==28);
struct alignas(16) Params {
 uint32_t counts[4];float lights[64][4],colors[64][4];
 uint32_t probeDims[4];float probeOrigin[4],probeSpan[4],sunDirection[4],sunColor[4];
 uint32_t preservedLayers[64][4],geometryLayout[4],adaptiveZero[512];
};
static_assert(sizeof(Params)==5232);
void require(bool b,const char* why){if(!b)throw std::runtime_error(why);}
void check(HRESULT hr,const char* why){if(FAILED(hr))throw std::runtime_error(std::string(why)+" HRESULT="+std::to_string(uint32_t(hr)));}
uint32_t pack(V n){
 auto q=[](float x){return uint32_t(std::lround((std::clamp(x,-1.f,1.f)*.5f+.5f)*1023.f))&1023u;};
 return q(n.x)|(q(n.y)<<10)|(q(n.z)<<20);
}
struct Buffer {ComPtr<ID3D11Buffer> b;ComPtr<ID3D11ShaderResourceView> srv;ComPtr<ID3D11UnorderedAccessView> uav;};
Buffer structured(ID3D11Device* d,size_t n,UINT stride,const void* data,bool write){
 require(n&&n<=std::numeric_limits<UINT>::max()/stride,"structured buffer size");
 Buffer a;D3D11_BUFFER_DESC bd{};bd.ByteWidth=UINT(n*stride);bd.StructureByteStride=stride;
 bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;bd.Usage=write?D3D11_USAGE_DEFAULT:D3D11_USAGE_IMMUTABLE;
 bd.BindFlags=D3D11_BIND_SHADER_RESOURCE|(write?D3D11_BIND_UNORDERED_ACCESS:0);
 D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data;check(d->CreateBuffer(&bd,data?&init:nullptr,&a.b),"structured buffer");
 D3D11_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=DXGI_FORMAT_UNKNOWN;sd.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;sd.Buffer.NumElements=UINT(n);
 check(d->CreateShaderResourceView(a.b.Get(),&sd,&a.srv),"structured SRV");
 if(write){D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=UINT(n);
  check(d->CreateUnorderedAccessView(a.b.Get(),&ud,&a.uav),"structured UAV");}
 return a;
}
Buffer raw(ID3D11Device* d,const std::vector<Vertex>& v){
 require(!v.empty()&&v.size()<=std::numeric_limits<UINT>::max()/sizeof(Vertex),"vertex buffer size");
 Buffer a;D3D11_BUFFER_DESC bd{};bd.ByteWidth=UINT(v.size()*sizeof(Vertex));bd.Usage=D3D11_USAGE_IMMUTABLE;
 bd.BindFlags=D3D11_BIND_SHADER_RESOURCE;bd.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
 D3D11_SUBRESOURCE_DATA init{};init.pSysMem=v.data();check(d->CreateBuffer(&bd,&init,&a.b),"raw vertex buffer");
 D3D11_SHADER_RESOURCE_VIEW_DESC sd{};sd.Format=DXGI_FORMAT_R32_TYPELESS;sd.ViewDimension=D3D11_SRV_DIMENSION_BUFFEREX;
 sd.BufferEx.NumElements=bd.ByteWidth/4;sd.BufferEx.Flags=D3D11_BUFFEREX_SRV_FLAG_RAW;
 check(d->CreateShaderResourceView(a.b.Get(),&sd,&a.srv),"raw SRV");return a;
}
ComPtr<ID3D11ComputeShader> compile(ID3D11Device* d,const std::string& src,const char* entry){
 ComPtr<ID3DBlob> blob,err;HRESULT hr=D3DCompile(src.data(),src.size(),"luma_bvh4_ab",nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&err);
 if(FAILED(hr)&&err)qCritical().noquote()<<QString::fromUtf8(static_cast<const char*>(err->GetBufferPointer()),int(err->GetBufferSize()));
 check(hr,"D3DCompile");ComPtr<ID3D11ComputeShader> cs;check(d->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&cs),"compute shader");return cs;
}
const char* fourShader=R"HLSL(
RWStructuredBuffer<float4> CornerRadiance : register(u3);
[numthreads(64,1,1)] void CSShadeFour(uint3 tid:SV_DispatchThreadID){
 uint id=tid.x;if(id>=Counts.x)return;
 if(GeometryLayout.y!=0u){uint group=id>>8;uint word=group>>5;
  if((AdaptiveZero[word>>2][word&3u]&(1u<<(group&31u)))!=0u){
   Radiance[id]=float4(0,0,0,1);
   CornerRadiance[id*3]=float4(0,0,0,1);CornerRadiance[id*3+1]=float4(0,0,0,1);CornerRadiance[id*3+2]=float4(0,0,0,1);return;}}
 Vertex a=loadVertex(id*3u),b=loadVertex(id*3u+1u),c=loadVertex(id*3u+2u);
 float3 na=decodeNormal(a.normalPacked),nb=decodeNormal(b.normalPacked),nc=decodeNormal(c.normalPacked);
 float3 p=(a.p+b.p+c.p)/3;
 float3 n=safeNormal(na+nb+nc,safeNormal(cross(b.p-a.p,c.p-a.p),na));
 float3 center=0,va=0,vb=0,vc=0;
 [loop]for(uint i=0;i<min(Counts.w,64u);++i){
  center+=light(id,p,n,Lights[i],Colors[i]);
  va+=light(id,a.p,na,Lights[i],Colors[i]);
  vb+=light(id,b.p,nb,Lights[i],Colors[i]);
  vc+=light(id,c.p,nc,Lights[i],Colors[i]);
 }
 Radiance[id]=float4(center,1);
 CornerRadiance[id*3]=float4(va,1);CornerRadiance[id*3+1]=float4(vb,1);CornerRadiance[id*3+2]=float4(vc,1);
}
// Selected triangle IDs are assigned at scene preparation, never from camera.
StructuredBuffer<uint> SelectedTriangles : register(t3);
[numthreads(64,1,1)] void CSShadeSelectedCorners(uint3 tid:SV_DispatchThreadID){
 uint slot=tid.x;if(slot>=GeometryLayout.z)return;
 uint id=SelectedTriangles[slot];uint outId=slot*3u;
 if(id>=Counts.x)return;
 if(GeometryLayout.y!=0u){uint group=id>>8;uint word=group>>5;
  if((AdaptiveZero[word>>2][word&3u]&(1u<<(group&31u)))!=0u){
   CornerRadiance[outId]=float4(0,0,0,1);CornerRadiance[outId+1]=float4(0,0,0,1);CornerRadiance[outId+2]=float4(0,0,0,1);return;}}
 Vertex a=loadVertex(id*3u),b=loadVertex(id*3u+1u),c=loadVertex(id*3u+2u);
 float3 na=decodeNormal(a.normalPacked),nb=decodeNormal(b.normalPacked),nc=decodeNormal(c.normalPacked);
 float3 va=0,vb=0,vc=0;
 [loop]for(uint i=0;i<min(Counts.w,64u);++i){
  va+=light(id,a.p,na,Lights[i],Colors[i]);
  vb+=light(id,b.p,nb,Lights[i],Colors[i]);
  vc+=light(id,c.p,nc,Lights[i],Colors[i]);
 }
 CornerRadiance[outId]=float4(va,1);CornerRadiance[outId+1]=float4(vb,1);CornerRadiance[outId+2]=float4(vc,1);
}
)HLSL";
ComPtr<ID3D11Query> query(ID3D11Device* d,D3D11_QUERY type){
 D3D11_QUERY_DESC desc{};desc.Query=type;ComPtr<ID3D11Query> q;check(d->CreateQuery(&desc,&q),"query");return q;
}
template<class T> T result(ID3D11DeviceContext* c,ID3D11Query* q){
 T v{};auto start=Clock::now();for(;;){HRESULT hr=c->GetData(q,&v,sizeof(v),0);
  if(hr==S_OK)return v;check(hr,"GetData");require(Clock::now()-start<std::chrono::minutes(8),"GPU query timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}
}
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
std::vector<F4> read(ID3D11Device* d,ID3D11DeviceContext* c,ID3D11Buffer* b){
 D3D11_BUFFER_DESC desc{};b->GetDesc(&desc);desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.MiscFlags=0;desc.StructureByteStride=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
 ComPtr<ID3D11Buffer> staging;check(d->CreateBuffer(&desc,nullptr,&staging),"readback");c->CopyResource(staging.Get(),b);
 D3D11_MAPPED_SUBRESOURCE map{};check(c->Map(staging.Get(),0,D3D11_MAP_READ,0,&map),"readback map");
 std::vector<F4> v(desc.ByteWidth/sizeof(F4));std::memcpy(v.data(),map.pData,desc.ByteWidth);c->Unmap(staging.Get(),0);return v;
}
struct Group {
 uint64_t count=0,lit=0;double sum=0,max=0;
 void add(double diff,double energy){++count;if(energy>1e-5){++lit;sum+=diff;max=std::max(max,diff);}}
 QJsonObject json()const{return {{"triangles",double(count)},{"lit_triangles",double(lit)},{"mean_max_rgb_delta_lit",lit?sum/double(lit):0.},{"max_rgb_delta",max}};}
};
int execute(const QString& scenePath,const QString& outPath,bool hardware){
 auto load=v16::loadScene(scenePath);require(bool(load),"scene load");
 auto built=v16::buildRuntime(load.scene,256);require(bool(built)&&built.runtime.lumaTraceBvhError.isEmpty(),"runtime or BVH4");
 auto& rt=built.runtime;auto& scene=rt.renderScene;auto& bvh=rt.lumaTraceBvh4;
 LumaTraceCpuScene cpu;std::wstring err;require(prepareLumaTraceCpuScene(scene,bvh,cpu,err),"primitive remap");
 const uint32_t n=cpu.triangleCount;require(n>0&&n<=65535u*64u,"dispatch range");
 std::vector<Vertex> verts(size_t(n)*3);
 std::vector<float> area(n);std::vector<uint8_t> porsche(n,0);
 for(size_t i=0;i<scene.obj.size();++i){const uint32_t id=cpu.objectToTriangle[i];if(id==0xffffffffu)continue;
  const Obj& o=scene.obj[i];const V p[3]={o.a,o.b,o.c},nn[3]={o.n0,o.n1,o.n2},uv[3]={o.uv0,o.uv1,o.uv2};
  area[id]=.5f*length(cross(o.b-o.a,o.c-o.a));
  for(int k=0;k<3;++k){const V normal=norm(nn[k]);verts[size_t(id)*3+k]={{p[k].x,p[k].y,p[k].z},pack(normal),{uv[k].x,uv[k].y},o.mat,id,0};}
 }
 QJsonArray carIds;
 for(const auto& o:rt.objects)if((o.id+" "+o.parent+" "+o.material).contains("porsche",Qt::CaseInsensitive)){
  carIds.append(o.id);for(int64_t j=std::max<int64_t>(0,o.firstTriangle);j<std::min<int64_t>(int64_t(scene.obj.size()),int64_t(o.firstTriangle)+o.triangleCount);++j){uint32_t id=cpu.objectToTriangle[size_t(j)];if(id!=0xffffffffu)porsche[id]=1;}}
 // This threshold is a diagnostic substitute for future authored scene metadata.
 auto classifyStart=Clock::now();
 std::vector<uint32_t> selected;selected.reserve(n/8);
 for(uint32_t i=0;i<n;++i)if(std::isfinite(area[i])&&area[i]>=.1f)selected.push_back(i);
 const double selectionMs=ms(classifyStart);
 require(!selected.empty()&&selected.size()<=n,"selected triangles");
 const auto bounds=lumatrace_adaptive::prepare(scene,cpu);
 ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> c;D3D_FEATURE_LEVEL level{};
 check(D3D11CreateDevice(nullptr,hardware?D3D_DRIVER_TYPE_HARDWARE:D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,&level,&c),"D3D11CreateDevice");
 require(level>=D3D_FEATURE_LEVEL_11_0,"feature level");
 ComPtr<IDXGIDevice> dx;check(d.As(&dx),"DXGI device");ComPtr<IDXGIAdapter> adapter;check(dx->GetAdapter(&adapter),"adapter");DXGI_ADAPTER_DESC ad{};check(adapter->GetDesc(&ad),"adapter desc");
 auto vb=raw(d.Get(),verts);auto order=structured(d.Get(),cpu.primitiveOrder.size(),4,cpu.primitiveOrder.data(),false);
 auto nodes=structured(d.Get(),bvh.nodes.size(),sizeof(LumaTraceBvh4Node),bvh.nodes.data(),false);
 auto radiance=structured(d.Get(),n,16,nullptr,true);auto corners=structured(d.Get(),size_t(n)*3,16,nullptr,true);
 auto ids=structured(d.Get(),selected.size(),4,selected.data(),false);
 auto mixedCorners=structured(d.Get(),selected.size()*3,16,nullptr,true);
 std::string original=lumatrace_detail::kComputeShader;
 auto one=compile(d.Get(),original,"CSShadeTriangles"),four=compile(d.Get(),original+fourShader,"CSShadeFour"),mixed=compile(d.Get(),original+fourShader,"CSShadeSelectedCorners");
 D3D11_BUFFER_DESC cbDesc{};cbDesc.ByteWidth=sizeof(Params);cbDesc.Usage=D3D11_USAGE_DEFAULT;cbDesc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
 ComPtr<ID3D11Buffer> cb;check(d->CreateBuffer(&cbDesc,nullptr,&cb),"constants");
 QDir out(outPath);require(QDir().mkpath(out.absolutePath()),"output directory");
 QFile f(out.filePath("results.jsonl"));require(f.open(QIODevice::WriteOnly|QIODevice::Truncate),"report");
 auto emitRecord=[&](const QJsonObject& o){auto s=QJsonDocument(o).toJson(QJsonDocument::Compact);f.write(s);f.write("\n");f.flush();qInfo().noquote()<<s;};
 emitRecord({{"type","metadata"},{"scene",load.scene.revision},{"adapter",QString::fromWCharArray(ad.Description)},{"hardware_requested",hardware},{"opaque_triangles",double(n)},{"bvh_nodes",double(bvh.nodes.size())},{"bvh_bytes",double(bvh.nodes.size()*sizeof(LumaTraceBvh4Node))},{"one_bytes",double(n)*16},{"four_bytes",double(n)*64},{"selected_triangles",double(selected.size())},{"threshold_m2",.1},{"selection_ms",selectionMs},{"mixed_radiance_bytes",double(n)*16+double(selected.size())*48},{"mixed_index_bytes",double(selected.size())*4},{"porsche_ids",carIds},{"porsche_triangles",double(std::count(porsche.begin(),porsche.end(),uint8_t(1)))},{"scope","local diffuse only; no raster, GI or reflections; nonindexed 36-byte input"}});
 for(float hour:{12.f,0.f}){
  updateLighting(hour);Params p{};p.counts[0]=n;p.counts[1]=uint32_t(cpu.primitiveOrder.size());p.counts[2]=uint32_t(bvh.nodes.size());
  auto linear=[](float v){v=clampf(v/255.f,0.f,1.f);return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);};
  surface_continuity::forEachLumaLight(scene,[&](const Light& l,float scale){if(p.counts[3]>=64)return;auto i=p.counts[3]++;p.lights[i][0]=l.p.x;p.lights[i][1]=l.p.y;p.lights[i][2]=l.p.z;p.lights[i][3]=l.radius;p.colors[i][0]=linear(l.color.x);p.colors[i][1]=linear(l.color.y);p.colors[i][2]=linear(l.color.z);p.colors[i][3]=l.intensity*scale;});
  lumatrace_adaptive::Mask mask{};uint32_t zero=0;if(!bounds.empty()){zero=lumatrace_adaptive::classify(bounds,n,p.lights,p.colors,p.counts[3],mask);p.geometryLayout[1]=1;std::memcpy(p.adaptiveZero,mask.data(),sizeof(p.adaptiveZero));}
  p.geometryLayout[2]=uint32_t(selected.size());
  c->UpdateSubresource(cb.Get(),0,nullptr,&p,0,0);
  emitRecord({{"type","lighting"},{"hour",double(hour)},{"lights",int(p.counts[3])},{"adaptive",p.geometryLayout[1]!=0},{"zero_triangles",double(zero)}});
  uint32_t selectedActive=0;for(uint32_t id:selected){uint32_t g=id>>8;if(!p.geometryLayout[1]||(mask[g>>5]&(1u<<(g&31)))==0)++selectedActive;}
  emitRecord({{"type","selection"},{"hour",double(hour)},{"selected_active_triangles",double(selectedActive)},{"active_triangles",double(n-zero)}});
  // Mode 2 executes the exact production center pass then a compact extra-corner pass.
  auto run=[&](int mode,int repetition){
   bool useFour=mode==4;
   auto dis=query(d.Get(),D3D11_QUERY_TIMESTAMP_DISJOINT),begin=query(d.Get(),D3D11_QUERY_TIMESTAMP),end=query(d.Get(),D3D11_QUERY_TIMESTAMP);
   ID3D11ShaderResourceView* srvs[]={vb.srv.Get(),order.srv.Get(),nodes.srv.Get()};
   ID3D11UnorderedAccessView* uavs[]={radiance.uav.Get(),nullptr,nullptr,useFour?corners.uav.Get():nullptr};
   ID3D11Buffer* constants[]={cb.Get()};c->CSSetShader(useFour?four.Get():one.Get(),nullptr,0);c->CSSetShaderResources(0,3,srvs);c->CSSetUnorderedAccessViews(0,4,uavs,nullptr);c->CSSetConstantBuffers(0,1,constants);
   auto wall=Clock::now();c->Begin(dis.Get());c->End(begin.Get());c->Dispatch((n+63)/64,1,1);
   if(mode==2){
    ID3D11UnorderedAccessView* more[]={nullptr,nullptr,nullptr,mixedCorners.uav.Get()};
    ID3D11ShaderResourceView* selectedSrv=ids.srv.Get();
    c->CSSetUnorderedAccessViews(0,4,more,nullptr);
    c->CSSetShaderResources(3,1,&selectedSrv);
    c->CSSetShader(mixed.Get(),nullptr,0);
    c->Dispatch((uint32_t(selected.size())+63)/64,1,1);
   }
   c->End(end.Get());c->End(dis.Get());c->Flush();
   auto dj=result<D3D11_QUERY_DATA_TIMESTAMP_DISJOINT>(c.Get(),dis.Get());auto t0=result<UINT64>(c.Get(),begin.Get()),t1=result<UINT64>(c.Get(),end.Get());
   double elapsed=ms(wall);bool valid=!dj.Disjoint&&dj.Frequency&&t1>t0;
   ID3D11UnorderedAccessView* nullU[4]{};ID3D11ShaderResourceView* nullS[4]{};c->CSSetUnorderedAccessViews(0,4,nullU,nullptr);c->CSSetShaderResources(0,4,nullS);c->CSSetShader(nullptr,nullptr,0);
   emitRecord({{"type","dispatch"},{"hour",double(hour)},{"points",mode==2?0:mode},{"mode",mode==2?"mixed":mode==4?"four":"one"},{"repeat",repetition},{"warmup",repetition<0},{"wall_ms",elapsed},{"timestamp_valid",valid},{"gpu_ms",valid?double(t1-t0)*1000./double(dj.Frequency):0.}});
  };
  run(1,-1);run(4,-1);run(2,-1);
  const int modes[]={1,4,2};
  for(int rep=0;rep<3;++rep)for(int j=0;j<3;++j)run(modes[(rep+j)%3],rep);
  run(1,3);auto center1=read(d.Get(),c.Get(),radiance.b.Get());
  run(4,3);auto center4=read(d.Get(),c.Get(),radiance.b.Get());auto extra=read(d.Get(),c.Get(),corners.b.Get());
  run(2,3);auto centerMixed=read(d.Get(),c.Get(),radiance.b.Get());auto selectedExtra=read(d.Get(),c.Get(),mixedCorners.b.Get());
  double mixedCenterError=0,mixedCornerError=0;
  for(size_t i=0;i<n;++i)for(int j=0;j<4;++j){
    require(std::isfinite(centerMixed[i][j]),"nonfinite mixed center");
    mixedCenterError=std::max(mixedCenterError,std::abs(double(centerMixed[i][j])-center1[i][j]));
  }
  for(size_t slot=0;slot<selected.size();++slot)for(int k=0;k<3;++k)for(int j=0;j<4;++j){
    double v=selectedExtra[slot*3+k][j];require(std::isfinite(v),"nonfinite mixed corner");
    mixedCornerError=std::max(mixedCornerError,std::abs(v-extra[size_t(selected[slot])*3+k][j]));
  }
  emitRecord({{"type","mixed_parity"},{"hour",double(hour)},{"center_max_rgb_error",mixedCenterError},{"selected_corner_max_rgb_error",mixedCornerError}});
  require(mixedCenterError<1e-4&&mixedCornerError<1e-4,"mixed parity failure");
  double parity=0;Group groups[4],car;
  for(size_t i=0;i<n;++i){double delta=0,energy=0;
   for(int j=0;j<3;++j){require(std::isfinite(center1[i][j])&&std::isfinite(center4[i][j]),"nonfinite center");
    parity=std::max(parity,std::abs(double(center1[i][j])-center4[i][j]));energy=std::max(energy,std::abs(double(center1[i][j])));
    for(int k=0;k<3;++k){double v=extra[i*3+k][j];require(std::isfinite(v),"nonfinite corner");energy=std::max(energy,std::abs(v));delta=std::max(delta,std::abs(v-center1[i][j]));}}
   int g=area[i]<.01f?0:area[i]<.1f?1:area[i]<1.f?2:3;groups[g].add(delta,energy);if(porsche[i])car.add(delta,energy);
  }
  QJsonArray bins;const char* labels[]={"<0.01 m2","0.01-0.1 m2","0.1-1 m2",">=1 m2"};
  for(int g=0;g<4;++g){auto o=groups[g].json();o["area"]=labels[g];bins.append(o);}
  emitRecord({{"type","quality_proxy"},{"hour",double(hour)},{"center_max_rgb_error",parity},{"area_bins",bins},{"porsche",car.json()}});
  require(parity<1e-4,"baseline center parity failure");
 }
 emitRecord({{"type","complete"}});return 0;
}
} // namespace
int runLumaBvh4AB(const QString& scene,const QString& output,bool hardware){
 try{return m3d::luma_ab::execute(scene,output,hardware);}catch(const std::exception& e){qCritical()<<e.what();return 1;}
}
