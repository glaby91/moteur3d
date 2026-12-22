// R027 actual shader correctness, no hardware timing.
#include "zflow_021_dx11.h"
#include <cmath>
#include <iterator>
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zflow_r027_specialize.h"
using F4=std::array<float,4>;
struct Query{float sc[2],receiver,bias,slope[2],pad[2];};
struct Params{F4 direction,dual;float size;U count;float pad[2];};
static_assert(sizeof(Query)==32&&sizeof(Params)==48);
int main(){
 try{
  for(const wchar_t* name:{L"raster_ref",L"raster_candidate"}){
   auto file=std::filesystem::path("flow-shaders")/(std::wstring(name)+L".hlsl");
   ComPtr<ID3DBlob> blob,errors;auto hr=D3DCompileFromFile(file.c_str(),nullptr,nullptr,"PSMain","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
   if(errors)std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize());
   ck(hr,"PSMain compile");ComPtr<ID3D11ShaderReflection> reflection;ck(D3DReflect(blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&reflection)),"reflect");
   D3D11_SHADER_DESC desc{};ck(reflection->GetDesc(&desc),"describe");
   std::wcout<<name<<L" bytes="<<blob->GetBufferSize()<<L" instructions="<<desc.InstructionCount<<L" temps="<<desc.TempRegisterCount<<L" dynamic="<<desc.DynamicFlowControlCount<<L" loads="<<desc.TextureLoadInstructions<<L"\n";
  }
  // Compile exactly the same specialization helper used by the engine.
  for(const char* variant:{"raster_ref","raster_candidate"}){
   std::ifstream input(std::filesystem::path("flow-shaders")/(std::string(variant)+".hlsl"),std::ios::binary);
   if(!input)throw std::runtime_error("shader input");
   const std::string source=m3d::dx11::r027::specialize(std::string(std::istreambuf_iterator<char>(input),{}));
   ComPtr<ID3DBlob> blob,errors;auto hr=D3DCompile(source.data(),source.size(),variant,nullptr,nullptr,"PSMain","ps_4_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
   if(errors)std::cerr.write(static_cast<const char*>(errors->GetBufferPointer()),errors->GetBufferSize());
   ck(hr,"specialized PSMain compile");ComPtr<ID3D11ShaderReflection> reflection;ck(D3DReflect(blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&reflection)),"reflect");
   D3D11_SHADER_DESC desc{};ck(reflection->GetDesc(&desc),"describe");
   std::cout<<variant<<"_specialized bytes="<<blob->GetBufferSize()<<" instructions="<<desc.InstructionCount<<" temps="<<desc.TempRegisterCount<<" dynamic="<<desc.DynamicFlowControlCount<<" loads="<<desc.TextureLoadInstructions<<"\n";
  }
  std::mt19937 guardRng(270501);U accepted=0;
  for(U pass=0;pass<500;++pass)for(U bits=0;bits<128;++bits){
   float p[4]={0.f,0.f,0.f,1.f},h[4]={1.f,0.f,0.f,2.f},z[4]={0.f,0.f,-4.f,0.f};
   float* fields[]={&p[0],&p[3],&h[0],&h[3],&z[2],&z[3]};
   for(U k=0;k<6;++k)if(bits&(1u<<k))*fields[k]+=1.f+float(guardRng()%15u);
   bool direct=(bits&64u)!=0,ok=m3d::dx11::r027::eligible(p,h,z,direct);
   if(ok!=(bits==0))throw std::runtime_error("specialization guard mismatch");
   if(ok)++accepted;
  }
  std::cout<<"PASS specialization guard 64000 cases, accepted="<<accepted<<"\n";
  Device g(true);auto ref=g.compile(L"flow-shaders/shadow_ref.hlsl"),cand=g.compile(L"flow-shaders/shadow_candidate.hlsl");
  const U count=32771;
  auto qb=g.buffer(count,sizeof(Query),D3D11_BIND_SHADER_RESOURCE),cb=g.buffer(1,sizeof(Params),D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
  auto qv=g.srv(qb.Get(),count);
  auto hb=g.buffer(count,4,D3D11_BIND_UNORDERED_ACCESS);D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> hv;ck(g.d->CreateUnorderedAccessView(hb.Get(),&ud,&hv),"hit uav");
  D3D11_BUFFER_DESC rd{};rd.ByteWidth=count*4;rd.Usage=D3D11_USAGE_STAGING;rd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&rd,nullptr,&read),"readback");
  auto texture=[&](U w,U h,DXGI_FORMAT format,const void* bytes,U stride){
   D3D11_TEXTURE2D_DESC d{};d.Width=w;d.Height=h;d.MipLevels=1;d.ArraySize=1;d.Format=format;d.SampleDesc.Count=1;d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
   D3D11_SUBRESOURCE_DATA init{};init.pSysMem=bytes;init.SysMemPitch=w*stride;
   ComPtr<ID3D11Texture2D> t;ck(g.d->CreateTexture2D(&d,&init,&t),"texture");ComPtr<ID3D11ShaderResourceView> v;ck(g.d->CreateShaderResourceView(t.Get(),nullptr,&v),"texture srv");return v;
  };
  std::mt19937 rng(270500);auto unit=[&](){return float(rng()&65535u)/65535.f;};
  uint64_t checked=0;U partial=0;
  for(U width:{128u,257u,511u,1024u}){
   U height=129,tw=(width+3)/4,th=(height+3)/4,tiles=tw*th,base=((tiles+1023)/1024)*512;
   std::vector<F4> atlas(base);std::vector<float> depth(size_t(width)*height);
   for(auto& d:depth)d=unit()*100.f;
   U offset=0;
   for(U tile=0;tile<tiles;++tile){
    U mask=rng()&65535u,comp=(tile&1u)*2u;
    atlas[tile>>1][comp]=float(offset);atlas[tile>>1][comp+1]=float(mask);
    for(U bit=0;bit<16;++bit)if(mask&(1u<<bit)){atlas.push_back({unit()*100.f,unit()*100.f,unit()*100.f,unit()*100.f});++offset;}
   }
   U ah=(U(atlas.size())+511)/512;atlas.resize(size_t(ah)*512);
   auto dv=texture(width,height,DXGI_FORMAT_R32_FLOAT,depth.data(),4);
   auto av=texture(512,ah,DXGI_FORMAT_R32G32B32A32_FLOAT,atlas.data(),16);
   std::vector<Query> q(count);
   for(U i=0;i<count;++i){
    U x=2+rng()%(width-5),y=2+rng()%(height-5);
    if(i%3==0)x=std::min(width-3,(x&~3u)+3);
    if(i%5==0)y=std::min(height-3,(y&~3u)+3);
    q[i]={{float(x)+unit()*.999f,float(y)+unit()*.999f},unit()*100.f,.005f+unit()*.09f,{unit()*2.f-1.f,unit()*2.f-1.f},{0,0}};
   }
   Params params{{0,0,0,float(width)},{0,0,0,1.f},float(height),count,{0,0}};
   g.c->UpdateSubresource(qb.Get(),0,nullptr,q.data(),0,0);g.c->UpdateSubresource(cb.Get(),0,nullptr,&params,0,0);
   auto dispatch=[&](ID3D11ComputeShader* cs){
    ID3D11ShaderResourceView* d=dv.Get(),*a=av.Get(),*v=qv.Get();ID3D11UnorderedAccessView* u=hv.Get();ID3D11Buffer* c=cb.Get();
    g.c->CSSetShader(cs,nullptr,0);g.c->CSSetShaderResources(1,1,&d);g.c->CSSetShaderResources(40,1,&a);g.c->CSSetShaderResources(41,1,&v);g.c->CSSetUnorderedAccessViews(0,1,&u,nullptr);g.c->CSSetConstantBuffers(0,1,&c);
    g.c->Dispatch((count+63)/64,1,1);u=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&u,nullptr);
    g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
    std::vector<U> vout(count);std::memcpy(vout.data(),m.pData,count*4);g.c->Unmap(read.Get(),0);return vout;
   };
   auto expected=dispatch(ref.Get()),actual=dispatch(cand.Get());
   for(U i=0;i<count;++i){if(expected[i]!=actual[i])throw std::runtime_error("shadow bit parity mismatch");float f;std::memcpy(&f,&expected[i],4);if(!std::isfinite(f)||f<0||f>1.00001f)throw std::runtime_error("invalid visibility");if(f>0&&f<1)++partial;}
   checked+=count;std::cout<<"PASS width="<<width<<" positions="<<count<<"\n";
  }
  if(!partial)throw std::runtime_error("no partial visibility");
  std::cout<<"PASS bit exact visibility "<<checked<<" positions, partial="<<partial<<"\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
