// Z-FLOW 023: bounded in-flight queue, occupancy and useful throughput.
#include "zflow_021_dx11.h"
#include <numeric>
#include <iterator>
#include <iomanip>
#include <cmath>
using Clock=std::chrono::steady_clock;
static double elapsed(Clock::time_point t){return std::chrono::duration<double>(Clock::now()-t).count();}
int main(int argc,char** argv){
 try{
  bool warp=argc>1&&std::string(argv[1])=="--warp";
  const std::string profile=argc==5&&std::string(argv[1])=="--profile"?argv[2]:"";
  U profGroup=profile.empty()?64u:U(std::stoul(argv[3])),profCount=profile.empty()?8195u:U(std::stoul(argv[4]));
  const auto root=std::filesystem::absolute("flow-shaders");
  if(!profile.empty()){
   if(profile!="legacy"&&profile!="queue_random"&&profile!="queue_sorted"&&profile!="alu")throw std::runtime_error("profile");
   if(profGroup!=16&&profGroup!=32&&profGroup!=64&&profGroup!=128)throw std::runtime_error("group");
   if(profCount!=8195&&profCount!=32771&&profCount!=65539)throw std::runtime_error("count");
   auto dir=std::filesystem::path("profiles")/(profile+"_g"+std::to_string(profGroup)+"_n"+std::to_string(profCount));
   std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
  }
  Device g(warp);Scene s;s.build(0,0,32);
  const U maxCount=warp?259u:65539u;
  auto nb=g.buffer(U(s.nodes.size()),sizeof(Node),D3D11_BIND_SHADER_RESOURCE,s.nodes.data());
  auto ob=g.buffer(U(s.order.size()),4,D3D11_BIND_SHADER_RESOURCE,s.order.data());
  auto tb=g.buffer(U(s.triangles.size()),sizeof(Triangle),D3D11_BIND_SHADER_RESOURCE,s.triangles.data());
  auto rb=g.buffer(maxCount,sizeof(Ray),D3D11_BIND_SHADER_RESOURCE);
  auto nv=g.srv(nb.Get(),U(s.nodes.size())),ov=g.srv(ob.Get(),U(s.order.size())),tv=g.srv(tb.Get(),U(s.triangles.size())),rv=g.srv(rb.Get(),maxCount);
  auto hb=g.buffer(maxCount,sizeof(Hit),D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=maxCount;
  ComPtr<ID3D11UnorderedAccessView> hv;ck(g.d->CreateUnorderedAccessView(hb.Get(),&ud,&hv),"hit uav");
  D3D11_BUFFER_DESC rd{};rd.ByteWidth=maxCount*sizeof(Hit);rd.Usage=D3D11_USAGE_STAGING;rd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&rd,nullptr,&read),"readback");
  auto ab=g.buffer(maxCount,16,D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> av;ck(g.d->CreateUnorderedAccessView(ab.Get(),&ud,&av),"alu uav");
  rd.ByteWidth=maxCount*16;ComPtr<ID3D11Buffer> aread;ck(g.d->CreateBuffer(&rd,nullptr,&aread),"alu readback");
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  {std::ofstream f("ZFLOW_021_REFLECTION.csv");f<<"variant,bytes,instructions,temp_registers,temp_arrays,static_flow,dynamic_flow,texture_load,float_instructions,int_instructions,uint_instructions\n";}
  const U groups[]={16,32,64,128};
  std::array<ComPtr<ID3D11ComputeShader>,4> shaders;
  for(int j=0;j<4;++j)shaders[j]=g.compile(root/("trace_g"+std::to_string(groups[j])+".hlsl"));
  auto alu=g.compile(root/"alu.hlsl");
  U active=maxCount;
  std::vector<Hit> actual(maxCount);
  auto bind=[&](ID3D11ComputeShader* cs,bool isAlu=false){
   ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};
   ID3D11UnorderedAccessView* ua=isAlu?av.Get():hv.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(cs,nullptr,0);if(!isAlu)g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
  };
  auto unbind=[&](){ID3D11ShaderResourceView* sr[4]{};ID3D11UnorderedAccessView* ua=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetShaderResources(0,4,sr);};
  auto readHits=[&](){g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
   std::memcpy(actual.data(),m.pData,active*sizeof(Hit));g.c->Unmap(read.Get(),0);};
  auto dispatch=[&](int gi,bool timed){
   bind(shaders[gi].Get());if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
   g.c->Dispatch((active+groups[gi]-1)/groups[gi],1,1);
   if(timed){g.c->End(end.Get());g.c->End(dis.Get());}unbind();readHits();
   if(!timed)return -1.;
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);
   if(di.Disjoint||!di.Frequency||b<=a)throw std::runtime_error("invalid GPU timestamp");
   return 1000.*double(b-a)/double(di.Frequency);
  };
  auto upload=[&](const Ray* p){D3D11_BOX box{0,0,0,active*UINT(sizeof(Ray)),1,1};g.c->UpdateSubresource(rb.Get(),0,&box,p,0,0);};
  auto verifyAlu=[&](){
   unbind();g.c->CopyResource(aread.Get(),ab.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(aread.Get(),0,D3D11_MAP_READ,0,&m),"alu map");
   auto p=static_cast<const float*>(m.pData);bool ok=true;
   for(U i=0;i<active&&ok;++i){float a[]={float(i&255u)*.001f,.25f,.5f,.75f};
    const float mul[]={.99931f,.99873f,.99791f,.99683f},add[]={.00017f,.00031f,.00047f,.00061f};
    for(int k=0;k<256;++k)for(int j=0;j<4;++j)a[j]=a[j]*mul[j]+add[j];
    for(int j=0;j<4;++j)ok=ok&&std::isfinite(p[i*4+j])&&std::abs(p[i*4+j]-a[j])<.0005f;
   }g.c->Unmap(aread.Get(),0);if(!ok)throw std::runtime_error("ALU parity");
  };
  // Three bounded in-flight batches. No Sleep(1) on new path. Separate
  // legacy run keeps the prior pacing. Same output buffer, no new caches.
  auto runProfile=[&](int gi,bool isAlu){
   U group=isAlu?64u:groups[gi];auto cs=isAlu?alu.Get():shaders[gi].Get();
   const bool legacy=profile=="legacy";const U batches=legacy?1u:3u;
   // For large dispatches cap batch length to keep each queue bounded.
   const U perBatch=legacy||active<=8195u?16u:std::max(2u,std::min(16u,131072u/active));
   std::array<ComPtr<ID3D11Query>,3> events;for(auto& e:events)e=g.query(D3D11_QUERY_EVENT);
   auto wait=[&](ID3D11Query* e){
    BOOL done=FALSE;
    if(legacy){g.get(e,done);if(!done)throw std::runtime_error("event");return;}
    auto t=Clock::now();
    for(;;){HRESULT hr=g.c->GetData(e,&done,sizeof(done),D3D11_ASYNC_GETDATA_DONOTFLUSH);
     if(hr==S_OK&&done)return;ck(hr,"queue event");
     if(elapsed(t)>10.)throw std::runtime_error("queue timeout");
     SwitchToThread();
    }
   };
   bind(cs,isAlu);
   uint64_t submitted=0,retired=0;U inflight=0,head=0;double waitSeconds=0.;
   std::cout<<"PROFILE_BEGIN "<<profile<<" group="<<group<<" rays="<<active<<" dispatches_per_batch="<<perBatch<<" inflight="<<batches<<std::endl;
   auto t=Clock::now();
   while(elapsed(t)<9.){
    if(inflight==batches){auto w=Clock::now();wait(events[head].Get());waitSeconds+=elapsed(w);retired+=perBatch;head=(head+1)%batches;--inflight;}
    U slot=(head+inflight)%batches;
    for(U j=0;j<perBatch;++j){g.c->Dispatch((active+group-1)/group,1,1);++submitted;}
    g.c->End(events[slot].Get());if(!legacy)g.c->Flush();++inflight;
   }
   while(inflight){wait(events[head].Get());retired+=perBatch;head=(head+1)%batches;--inflight;}
   double seconds=elapsed(t);unbind();
   if(retired!=submitted)throw std::runtime_error("incomplete queue");
   std::cout<<"PROFILE_END "<<profile<<" dispatches="<<retired<<" seconds="<<seconds<<" rays_per_second="<<double(retired)*active/seconds<<" wait_seconds="<<waitSeconds<<std::endl;
  };
  if(profile=="alu"){
   active=profCount;U params[]={active,256,0,0};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
   bind(alu.Get(),true);g.c->Dispatch((active+63)/64,1,1);verifyAlu();
   runProfile(2,true);verifyAlu();return 0;
  }
  std::ofstream csv("ZFLOW_023.csv");csv<<"rays,group,order,repeat,gpu_ms,rays_per_second,validated,warp\n"<<std::setprecision(10);
  const std::vector<U> sizes=warp?std::vector<U>{259}:profile.empty()?std::vector<U>{8195,32771,65539}:std::vector<U>{profCount};
  for(U size:sizes){
   active=size;U params[]={active,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
   std::vector<Ray> rays(active),sorted(active);std::vector<U> perm(active),keys(active);
   std::mt19937 rng(23025);
   for(U i=0;i<active;++i){U cell=rng()%1024u;float x=float(cell%32u)-15.875f,y=float(cell/32u)-15.875f;
    float dx=float(int(rng()%9u)-4)*.03f,dy=float(int(rng()%9u)-4)*.03f;bool reverse=(i%2)!=0;
    Ray r={{x-dx*(reverse?11.5f:8.5f),y-dy*(reverse?11.5f:8.5f),reverse?20.f:0.f},.001f,{dx,dy,reverse?-1.f:1.f},0xffffffffu};
    if(i%5==0)r.o[0]+=64.f;
    rays[i]=r;int a=int(std::floor(r.o[0]+16)),b=int(std::floor(r.o[1]+16));keys[i]=512;
    if(a>=0&&a<32&&b>=0&&b<32)keys[i]=(U(b/4)*8+U(a/4))*8+U(dx>=0)+2u*U(dy>=0)+4u*U(!reverse);
   }
   std::iota(perm.begin(),perm.end(),0u);std::stable_sort(perm.begin(),perm.end(),[&](U a,U b){return keys[a]<keys[b];});
   for(U i=0;i<active;++i)sorted[i]=rays[perm[i]];
   upload(rays.data());dispatch(2,false);std::vector<Hit> expected(actual.begin(),actual.begin()+active);
   for(auto& h:expected)if(h[1]>1u)throw std::runtime_error("reference error");
   auto check=[&](bool order){for(U i=0;i<active;++i)if(actual[i]!=expected[order?perm[i]:i])throw std::runtime_error("trace parity");};
   if(!profile.empty()){
    int gi=int(std::find(std::begin(groups),std::end(groups),profGroup)-std::begin(groups));
    bool order=profile=="queue_sorted";upload(order?sorted.data():rays.data());dispatch(gi,false);check(order);
    runProfile(gi,false);readHits();check(order);return 0;
   }
   for(int v=0;v<8;++v){bool order=v>=4;upload(order?sorted.data():rays.data());dispatch(v%4,false);check(order);}
   for(int rep=0;rep<(warp?1:3);++rep)for(int j=0;j<8;++j){
    int v=(rep%2?7-j+rep:j+rep)%8;bool order=v>=4;int gi=v%4;
    upload(order?sorted.data():rays.data());double ms=dispatch(gi,true);check(order);
    csv<<active<<','<<groups[gi]<<','<<(order?"sorted":"random")<<','<<rep<<','<<ms<<','<<1000.*active/ms<<",1,"<<warp<<'\n';csv.flush();
   }
   std::cout<<"PASS size="<<active<<" groups=16/32/64/128, same rays, exact output\n";
  }
  if(warp){active=259;U params[]={active,256,0,0};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);bind(alu.Get(),true);g.c->Dispatch((active+63)/64,1,1);verifyAlu();}
  std::cout<<"PASS Z-FLOW 023\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
