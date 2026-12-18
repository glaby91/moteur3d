#define NOMINMAX
#include "common.hpp"
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <filesystem>
#include <thread>
using Microsoft::WRL::ComPtr;
static void ck(HRESULT h,const char* s){if(FAILED(h))throw std::runtime_error(std::string(s)+" HRESULT "+std::to_string(unsigned(h)));}
struct Tex{ComPtr<ID3D11Texture2D> p;ComPtr<ID3D11RenderTargetView> rt;ComPtr<ID3D11UnorderedAccessView> u;ComPtr<ID3D11ShaderResourceView> sr;};
int main(int argc,char** argv){try{
 if(argc==4&&std::string(argv[1])=="--compare")return z::compare(argv[2],argv[3]);
 auto a=z::args(argc,argv);if(a.listPerf||a.perfCounter>=0)throw std::runtime_error("KHR performance queries require Vulkan");auto v=z::scene(a);double filterMs=0;auto ids=z::filter(a,v,filterMs);UINT submitted=UINT(v.size());ComPtr<ID3D11Device>d;ComPtr<ID3D11DeviceContext>c;D3D_FEATURE_LEVEL fl;
 ck(D3D11CreateDevice(nullptr,a.software?D3D_DRIVER_TYPE_WARP:D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,&fl,&c),"device");
 if(fl<D3D_FEATURE_LEVEL_11_0)throw std::runtime_error("Feature level 11 required");
 ComPtr<IDXGIDevice> xd;ck(d.As(&xd),"adapter");ComPtr<IDXGIAdapter> ad;ck(xd->GetAdapter(&ad),"adapter");DXGI_ADAPTER_DESC desc{};ad->GetDesc(&desc);
 char name[256]{};WideCharToMultiByte(CP_UTF8,0,desc.Description,-1,name,256,nullptr,nullptr);
 // Native driver counter inventory; availability is vendor/driver-dependent.
 {std::ofstream caps(a.prefix+".capabilities.txt");D3D11_COUNTER_INFO ci{};d->CheckCounterInfo(&ci);
 caps<<"adapter="<<name<<"\nlast_device_counter="<<unsigned(ci.LastDeviceDependentCounter)<<"\nsimultaneous_counters="<<ci.NumSimultaneousCounters<<"\n";
 for(unsigned i=unsigned(D3D11_COUNTER_DEVICE_DEPENDENT_0);i<=unsigned(ci.LastDeviceDependentCounter)&&i<unsigned(D3D11_COUNTER_DEVICE_DEPENDENT_0)+4096;++i){
  D3D11_COUNTER_DESC cd{D3D11_COUNTER(i),0};D3D11_COUNTER_TYPE type{};UINT active=0,ln=0,lu=0,ld=0;
  if(SUCCEEDED(d->CheckCounter(&cd,&type,&active,nullptr,&ln,nullptr,&lu,nullptr,&ld))&&ln&&ln<65536&&lu<65536&&ld<65536){
   std::vector<char> n(ln+1),u(lu+1),t(ld+1);if(SUCCEEDED(d->CheckCounter(&cd,&type,&active,n.data(),&ln,u.data(),&lu,t.data(),&ld)))caps<<i<<'|'<<n.data()<<'|'<<u.data()<<'|'<<t.data()<<"\n";
  }
 }}
 ComPtr<ID3DUserDefinedAnnotation> ann;c.As(&ann);
 auto mark=[&](const wchar_t* s){if(ann)ann->BeginEvent(s);};auto end=[&](){if(ann)ann->EndEvent();};
 auto path=(std::filesystem::path(argv[0]).parent_path()/"bench.hlsl").wstring();
 auto blob=[&](const char* entry,const char* target){ComPtr<ID3DBlob>b,e;auto hr=D3DCompileFromFile(path.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,entry,target,D3DCOMPILE_OPTIMIZATION_LEVEL3|D3DCOMPILE_IEEE_STRICTNESS,0,&b,&e);if(FAILED(hr)&&e)std::cerr<<(const char*)e->GetBufferPointer();ck(hr,entry);return b;};
 auto cs=[&](const char* entry){auto b=blob(entry,"cs_5_0");ComPtr<ID3D11ComputeShader>s;ck(d->CreateComputeShader(b->GetBufferPointer(),b->GetBufferSize(),nullptr,&s),entry);return s;};
 auto prep=cs(a.mode=="compact-group"?"PrepareCompactGroup":z::compact(a)?"PrepareCompact":"Prepare"),dep=cs(z::compact(a)?"DepthCompact":"Depth"),own=cs(z::compact(a)?"OwnerCompact":"Owner"),shade=cs("Shade");ComPtr<ID3D11ComputeShader> finish;if(z::compact(a))finish=cs("Finish");
 auto vsb=blob(z::instanced(a)?(z::filtered(a)?"VSFilteredInstanced":"VSInstanced"):(z::filtered(a)?"VSFiltered":"VSMain"),"vs_5_0"),psb=blob("PSMain","ps_5_0");ComPtr<ID3D11VertexShader> vs;ComPtr<ID3D11PixelShader> ps;
 ck(d->CreateVertexShader(vsb->GetBufferPointer(),vsb->GetBufferSize(),nullptr,&vs),"vs");ck(d->CreatePixelShader(psb->GetBufferPointer(),psb->GetBufferSize(),nullptr,&ps),"ps");
 ComPtr<ID3D11Buffer> cb,vertices,records;D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(z::C);b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;D3D11_SUBRESOURCE_DATA init{};init.pSysMem=&a.c;ck(d->CreateBuffer(&b,&init,&cb),"cb");
 b={};b.ByteWidth=UINT(v.size()*sizeof(z::P));b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.Usage=D3D11_USAGE_IMMUTABLE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=sizeof(z::P);init.pSysMem=v.data();ck(d->CreateBuffer(&b,&init,&vertices),"vertices");
 D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.Format=DXGI_FORMAT_UNKNOWN;s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=UINT(v.size());ComPtr<ID3D11ShaderResourceView> vert;ck(d->CreateShaderResourceView(vertices.Get(),&s,&vert),"vertices SRV");v.clear();v.shrink_to_fit();
 ComPtr<ID3D11Buffer> idbuf;ComPtr<ID3D11ShaderResourceView> idsrv;
 if(z::filtered(a)){b={};b.ByteWidth=UINT(ids.size()*4);b.BindFlags=D3D11_BIND_SHADER_RESOURCE;b.Usage=D3D11_USAGE_IMMUTABLE;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=4;init.pSysMem=ids.data();ck(d->CreateBuffer(&b,&init,&idbuf),"id buffer");s.Buffer.NumElements=UINT(ids.size());ck(d->CreateShaderResourceView(idbuf.Get(),&s,&idsrv),"id SRV");}
 ids.clear();ids.shrink_to_fit();
 ComPtr<ID3D11UnorderedAccessView> recU,countU,argsU;ComPtr<ID3D11Buffer> countB,argsB;
 if(z::compute(a)){b={};b.ByteWidth=a.c.count*32;b.BindFlags=D3D11_BIND_UNORDERED_ACCESS;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=32;ck(d->CreateBuffer(&b,nullptr,&records),"records");D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Format=DXGI_FORMAT_UNKNOWN;u.Buffer.NumElements=a.c.count;ck(d->CreateUnorderedAccessView(records.Get(),&u,&recU),"record UAV");}
 if(z::compact(a)){
  b={};b.ByteWidth=4;b.BindFlags=D3D11_BIND_UNORDERED_ACCESS;b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.StructureByteStride=4;ck(d->CreateBuffer(&b,nullptr,&countB),"count");D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Format=DXGI_FORMAT_UNKNOWN;u.Buffer.NumElements=1;ck(d->CreateUnorderedAccessView(countB.Get(),&u,&countU),"count view");
  b={};b.ByteWidth=16;b.BindFlags=D3D11_BIND_UNORDERED_ACCESS;b.MiscFlags=D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS|D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;ck(d->CreateBuffer(&b,nullptr,&argsB),"args");u.Format=DXGI_FORMAT_R32_TYPELESS;u.Buffer.NumElements=4;u.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;ck(d->CreateUnorderedAccessView(argsB.Get(),&u,&argsU),"args view");
 }
 auto tex=[&](){Tex t;D3D11_TEXTURE2D_DESC q{};q.Width=a.c.width;q.Height=a.c.height;q.MipLevels=q.ArraySize=q.SampleDesc.Count=1;q.Format=DXGI_FORMAT_R32_UINT;q.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE;ck(d->CreateTexture2D(&q,nullptr,&t.p),"texture");ck(d->CreateRenderTargetView(t.p.Get(),nullptr,&t.rt),"RT");ck(d->CreateUnorderedAccessView(t.p.Get(),nullptr,&t.u),"UAV");ck(d->CreateShaderResourceView(t.p.Get(),nullptr,&t.sr),"SRV");return t;};
 auto depth=tex(),owner=tex(),out=tex();
 D3D11_TEXTURE2D_DESC zd{};zd.Width=a.c.width;zd.Height=a.c.height;zd.MipLevels=zd.ArraySize=zd.SampleDesc.Count=1;zd.Format=DXGI_FORMAT_D32_FLOAT;zd.BindFlags=D3D11_BIND_DEPTH_STENCIL;ComPtr<ID3D11Texture2D> zbuf;ComPtr<ID3D11DepthStencilView> dsv;ck(d->CreateTexture2D(&zd,nullptr,&zbuf),"depth");ck(d->CreateDepthStencilView(zbuf.Get(),nullptr,&dsv),"DSV");
 D3D11_DEPTH_STENCIL_DESC ds{};ds.DepthEnable=TRUE;ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;ds.DepthFunc=D3D11_COMPARISON_GREATER_EQUAL;ComPtr<ID3D11DepthStencilState> dss;ck(d->CreateDepthStencilState(&ds,&dss),"depth state");
 D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;ComPtr<ID3D11RasterizerState> rss;ck(d->CreateRasterizerState(&rs,&rss),"raster state");
 D3D11_VIEWPORT vp{0,0,float(a.c.width),float(a.c.height),0,1};c->RSSetViewports(1,&vp);c->RSSetState(rss.Get());c->OMSetDepthStencilState(dss.Get(),0);
 c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
 auto query=[&](D3D11_QUERY t){D3D11_QUERY_DESC q{t,0};ComPtr<ID3D11Query>r;ck(d->CreateQuery(&q,&r),"query");return r;};
 auto wait=[&](ID3D11Query*q,void* p,UINT n){auto start=std::chrono::steady_clock::now();for(;;){auto h=c->GetData(q,p,n,0);if(h==S_OK)return;ck(h,"GetData");if(std::chrono::steady_clock::now()-start>std::chrono::seconds(90))throw std::runtime_error("GPU query timeout");std::this_thread::sleep_for(std::chrono::milliseconds(1));}};
 std::ofstream csv(a.prefix+".csv");if(!csv)throw std::runtime_error("csv");z::header(csv);
 std::array<ComPtr<ID3D11Query>,7> ts;for(auto& t:ts)t=query(D3D11_QUERY_TIMESTAMP);auto dis=query(D3D11_QUERY_TIMESTAMP_DISJOINT),stats=query(D3D11_QUERY_PIPELINE_STATISTICS);
 auto stamp=[&](unsigned i){c->End(ts[i].Get());};auto dispatch=[&](ID3D11ComputeShader* sh,uint32_t groups){auto g=z::grid(groups);c->CSSetShader(sh,nullptr,0);c->Dispatch(g[0],g[1],1);};
 ID3D11Buffer* constant=cb.Get();ID3D11ShaderResourceView* vv=vert.Get();ID3D11ShaderResourceView* nulls[3]{};ID3D11UnorderedAccessView* un[6]{};
 for(unsigned f=0;f<a.frames+a.warmup;++f){
  c->Begin(dis.Get());c->Begin(stats.Get());stamp(0);mark(L"Clear");
  UINT zero[4]{};float fzero[4]{};
  if(z::compute(a)){c->ClearUnorderedAccessViewUint(depth.u.Get(),zero);c->ClearUnorderedAccessViewUint(owner.u.Get(),zero);if(z::compact(a))c->ClearUnorderedAccessViewUint(countU.Get(),zero);}
  else{c->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,0,0);if(a.mode!="depth"){c->ClearRenderTargetView(depth.rt.Get(),fzero);c->ClearRenderTargetView(owner.rt.Get(),fzero);}}
  end();stamp(1);
  if(z::compute(a)){
   c->CSSetConstantBuffers(0,1,&constant);c->CSSetShaderResources(0,1,&vv);ID3D11UnorderedAccessView* u[]={recU.Get(),depth.u.Get(),owner.u.Get(),nullptr,countU.Get(),argsU.Get()};UINT bindCount=z::compact(a)?5:3;c->CSSetUnorderedAccessViews(0,bindCount,u,nullptr);
   mark(L"GENESIS projection/setup");dispatch(prep.Get(),z::groups(a.c.count));c->CSSetUnorderedAccessViews(0,6,un,nullptr);
   if(z::compact(a)){c->CSSetUnorderedAccessViews(0,6,u,nullptr);dispatch(finish.Get(),1);c->CSSetUnorderedAccessViews(0,6,un,nullptr);}end();stamp(2);
   auto replay=[&](ID3D11ComputeShader* sh){c->CSSetUnorderedAccessViews(0,bindCount,u,nullptr);if(z::compact(a)){c->CSSetShader(sh,nullptr,0);c->DispatchIndirect(argsB.Get(),0);}else dispatch(sh,z::groups(uint64_t(a.c.count)*a.c.lanes));c->CSSetUnorderedAccessViews(0,6,un,nullptr);};
   mark(L"GENESIS depth");replay(dep.Get());end();stamp(3);
   mark(L"GENESIS owner");replay(own.Get());end();stamp(4);stamp(5);
  }else{
   stamp(2);stamp(3);stamp(4);mark(a.mode=="depth"?L"DX depth-only":L"DX raster visibility");
   ID3D11RenderTargetView* rt[]={depth.rt.Get(),owner.rt.Get()};c->OMSetRenderTargets(a.mode=="depth"?0:2,a.mode=="depth"?nullptr:rt,dsv.Get());
   c->VSSetShader(vs.Get(),nullptr,0);c->VSSetConstantBuffers(0,1,&constant);c->VSSetShaderResources(0,1,&vv);if(z::filtered(a)){auto id=idsrv.Get();c->VSSetShaderResources(3,1,&id);}c->PSSetShader(a.mode=="depth"?nullptr:ps.Get(),nullptr,0);
   if(z::instanced(a))c->DrawInstanced(3,submitted,0,0);else c->Draw(submitted*3,0);c->OMSetRenderTargets(0,nullptr,nullptr);c->VSSetShaderResources(0,1,nulls);c->VSSetShaderResources(3,1,nulls);end();stamp(5);
  }
  if(a.mode!="depth"){
   mark(L"Common diagnostic shade");ID3D11ShaderResourceView* srv[]={depth.sr.Get(),owner.sr.Get()};c->CSSetShaderResources(1,2,srv);auto u=out.u.Get();c->CSSetUnorderedAccessViews(3,1,&u,nullptr);c->CSSetConstantBuffers(0,1,&constant);c->CSSetShader(shade.Get(),nullptr,0);c->Dispatch((a.c.width+7)/8,(a.c.height+7)/8,1);c->CSSetUnorderedAccessViews(3,1,un,nullptr);c->CSSetShaderResources(0,3,nulls);end();
  }
  stamp(6);c->End(stats.Get());c->End(dis.Get());D3D11_QUERY_DATA_TIMESTAMP_DISJOINT freq{};wait(dis.Get(),&freq,sizeof(freq));std::array<UINT64,7> t{};for(unsigned i=0;i<7;++i)wait(ts[i].Get(),&t[i],8);
  D3D11_QUERY_DATA_PIPELINE_STATISTICS st{};wait(stats.Get(),&st,sizeof(st));
  std::array<double,7> ms;ms.fill(-1);bool valid=!freq.Disjoint&&freq.Frequency&&std::is_sorted(t.begin(),t.end());
  if(valid){auto m=[&](unsigned i,unsigned j){return double(t[j]-t[i])*1000./double(freq.Frequency);};ms[0]=m(0,6);ms[6]=m(0,1);if(z::compute(a)){ms[1]=m(1,2);ms[2]=m(2,3);ms[3]=m(3,4);}else ms[5]=m(4,5);if(a.mode!="depth")ms[4]=m(5,6);}
  if(f>=a.warmup)z::row(csv,"DX11",name,a,f-a.warmup,ms,{st.IAPrimitives,st.VSInvocations,st.CPrimitives,st.PSInvocations,st.CSInvocations},true,valid,submitted,filterMs);
 }
 if(z::compact(a)){D3D11_BUFFER_DESC b{};b.ByteWidth=4;b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ComPtr<ID3D11Buffer> rb;ck(d->CreateBuffer(&b,nullptr,&rb),"count staging");c->CopyResource(rb.Get(),countB.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(c->Map(rb.Get(),0,D3D11_MAP_READ,0,&m),"count map");uint32_t n=*(const uint32_t*)m.pData;c->Unmap(rb.Get(),0);std::ofstream f(a.prefix+".compacted.txt");f<<n<<"\n";if(!n||n>a.c.count)throw std::runtime_error("Invalid compact count");}
 if(a.mode!="depth"){
  D3D11_TEXTURE2D_DESC st{};owner.p->GetDesc(&st);st.Usage=D3D11_USAGE_STAGING;st.BindFlags=0;st.CPUAccessFlags=D3D11_CPU_ACCESS_READ;ComPtr<ID3D11Texture2D> rb;ck(d->CreateTexture2D(&st,nullptr,&rb),"readback");c->CopyResource(rb.Get(),owner.p.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(c->Map(rb.Get(),0,D3D11_MAP_READ,0,&m),"map");std::ofstream raw(a.prefix+".owner.bin",std::ios::binary);uint64_t visible=0;for(unsigned y=0;y<a.c.height;++y){auto p=(const uint32_t*)((const char*)m.pData+y*m.RowPitch);raw.write((const char*)p,a.c.width*4);for(unsigned x=0;x<a.c.width;++x){if(p[x]>a.c.count)throw std::runtime_error("owner out of range");visible+=p[x]!=0;}}c->Unmap(rb.Get(),0);std::cout<<"Visible pixels: "<<visible<<"\n";if(!visible)throw std::runtime_error("Empty visibility");
 }
 std::cout<<"Completed "<<name<<"\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
