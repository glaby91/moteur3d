// Z-FLOW 024: saturation and CPU cost of queue retirement.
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
  const bool queueTest=warp;
  U profGroup=profile.empty()?64u:U(std::stoul(argv[3])),profCount=profile.empty()?8195u:U(std::stoul(argv[4]));
  const auto root=std::filesystem::absolute("flow-shaders");
  if(!profile.empty()){
   if(profile!="yield1"&&profile!="yield3"&&profile!="map3"&&profile!="map6")throw std::runtime_error("profile");
   if(profGroup!=16&&profGroup!=64)throw std::runtime_error("group");
   if(profCount!=65539&&profCount!=131075&&profCount!=262147)throw std::runtime_error("count");
   auto dir=std::filesystem::path("profiles")/(profile+"_g"+std::to_string(profGroup)+"_n"+std::to_string(profCount));
   std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
  }
  Device g(warp);Scene s;s.build(0,0,32);
  const U maxCount=warp?259u:profile.empty()?262147u:profCount;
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
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  {std::ofstream f("ZFLOW_021_REFLECTION.csv");f<<"variant,bytes,instructions,temp_registers,temp_arrays,static_flow,dynamic_flow,texture_load,float_instructions,int_instructions,uint_instructions\n";}
  const U groups[]={16,64};
  std::array<ComPtr<ID3D11ComputeShader>,2> shaders;
  for(int j=0;j<2;++j)shaders[j]=g.compile(root/("trace_g"+std::to_string(groups[j])+".hlsl"));
  U active=maxCount;
  std::vector<Hit> actual(maxCount);
  auto bind=[&](ID3D11ComputeShader* cs){
   ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};
   ID3D11UnorderedAccessView* ua=hv.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(cs,nullptr,0);g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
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
  auto processCpu=[](){
   FILETIME create{},exit{},kernel{},user{};
   if(!GetProcessTimes(GetCurrentProcess(),&create,&exit,&kernel,&user))throw std::runtime_error("GetProcessTimes");
   auto ticks=[](FILETIME f){ULARGE_INTEGER u{};u.LowPart=f.dwLowDateTime;u.HighPart=f.dwHighDateTime;return u.QuadPart;};
   return double(ticks(kernel)+ticks(user))*1.e-7;
  };
  auto runProfile=[&](int gi,const std::string& mode,bool test){
   const U group=groups[gi],depth=mode=="yield1"?1u:mode=="map6"?6u:3u;
   const bool useMap=mode=="map3"||mode=="map6";
   const U perBatch=2;
   struct Slot{ComPtr<ID3D11Query> event;ComPtr<ID3D11Buffer> staging;};
   std::array<Slot,6> slots;
   D3D11_BUFFER_DESC d{};d.ByteWidth=sizeof(Hit);d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
   for(U j=0;j<depth;++j){slots[j].event=g.query(D3D11_QUERY_EVENT);ck(g.d->CreateBuffer(&d,nullptr,&slots[j].staging),"marker staging");}
   D3D11_BOX first{0,0,0,UINT(sizeof(Hit)),1,1};
   uint64_t submitted=0,retired=0;U inflight=0,head=0;double waitSeconds=0.;
   // Both paths copy the same first hit and insert the same event. Only
   // retirement differs: yield polling versus blocking map, no dummy ALU.
   bind(shaders[gi].Get());
   auto retire=[&](Slot& slot){
    auto t=Clock::now();
    if(!useMap){
     BOOL done=FALSE;
     for(;;){HRESULT hr=g.c->GetData(slot.event.Get(),&done,sizeof(done),D3D11_ASYNC_GETDATA_DONOTFLUSH);
      if(hr==S_OK&&done)break;ck(hr,"queue event");
      if(elapsed(t)>10.)throw std::runtime_error("queue timeout");
      SwitchToThread();
     }
    }
    D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(slot.staging.Get(),0,D3D11_MAP_READ,0,&m),"marker map");
    Hit marker{};std::memcpy(&marker,m.pData,sizeof(marker));g.c->Unmap(slot.staging.Get(),0);
    // Compare each copied marker with the warmed reference for this order.
    if(marker!=actual[0])throw std::runtime_error("marker parity");
    // Map proves the preceding copy finished, not necessarily event
    // completion; do not reuse a pending event object.
    if(useMap){BOOL done=FALSE;for(;;){HRESULT hr=g.c->GetData(slot.event.Get(),&done,sizeof(done),D3D11_ASYNC_GETDATA_DONOTFLUSH);
      if(hr==S_OK&&done)break;ck(hr,"marker event");if(elapsed(t)>10.)throw std::runtime_error("marker event timeout");SwitchToThread();}}
    waitSeconds+=elapsed(t);retired+=perBatch;
   };
   std::cout<<"PROFILE_BEGIN "<<mode<<" group="<<group<<" rays="<<active<<" dispatches_per_batch="<<perBatch<<" inflight="<<depth<<std::endl;
   double cpuStart=processCpu();auto t=Clock::now();
   while(test?submitted<24:elapsed(t)<7.){
    if(inflight==depth){retire(slots[head]);head=(head+1)%depth;--inflight;}
    auto& slot=slots[(head+inflight)%depth];
    for(U j=0;j<perBatch;++j){g.c->Dispatch((active+group-1)/group,1,1);++submitted;}
    ID3D11UnorderedAccessView* nullUav=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&nullUav,nullptr);
    g.c->CopySubresourceRegion(slot.staging.Get(),0,0,0,0,hb.Get(),0,&first);
    ID3D11UnorderedAccessView* ua=hv.Get();g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);
    g.c->End(slot.event.Get());g.c->Flush();++inflight;
   }
   while(inflight){retire(slots[head]);head=(head+1)%depth;--inflight;}
   double seconds=elapsed(t),cpu=processCpu()-cpuStart;unbind();
   if(retired!=submitted||seconds<=0.)throw std::runtime_error("incomplete queue");
   std::cout<<"PROFILE_END "<<mode<<" dispatches="<<retired<<" seconds="<<seconds<<" rays_per_second="<<double(retired)*active/seconds<<" cpu_seconds="<<cpu<<" cpu_core_equivalent="<<cpu/seconds<<" wait_seconds="<<waitSeconds<<std::endl;
  };
  std::ofstream csv("ZFLOW_024.csv");csv<<"rays,group,order,repeat,gpu_ms,rays_per_second,validated,warp\n"<<std::setprecision(10);
  const std::vector<U> sizes=warp?std::vector<U>{259}:profile.empty()?std::vector<U>{8195,65539,131075,262147}:std::vector<U>{profCount};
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
   upload(rays.data());dispatch(1,false);std::vector<Hit> expected(actual.begin(),actual.begin()+active);
   for(auto& h:expected)if(h[1]>1u)throw std::runtime_error("reference error");
   auto check=[&](bool order){for(U i=0;i<active;++i)if(actual[i]!=expected[order?perm[i]:i])throw std::runtime_error("trace parity");};
   if(!profile.empty()){
    int gi=int(std::find(std::begin(groups),std::end(groups),profGroup)-std::begin(groups));
    bool order=true;upload(sorted.data());dispatch(gi,false);check(order);
    runProfile(gi,profile,false);readHits();check(order);return 0;
   }
   for(int v=0;v<4;++v){bool order=v>=2;upload(order?sorted.data():rays.data());dispatch(v%2,false);check(order);}
   for(int rep=0;rep<(warp?1:3);++rep)for(int j=0;j<4;++j){
    int v=(rep%2?3-j+rep:j+rep)%4;bool order=v>=2;int gi=v%2;
    upload(order?sorted.data():rays.data());double ms=dispatch(gi,true);check(order);
    csv<<active<<','<<groups[gi]<<','<<(order?"sorted":"random")<<','<<rep<<','<<ms<<','<<1000.*active/ms<<",1,"<<warp<<'\n';csv.flush();
   }
   if(queueTest){upload(sorted.data());dispatch(0,false);check(true);for(const char* mode:{"yield1","yield3","map3","map6"}){runProfile(0,mode,true);readHits();check(true);}}
   std::cout<<"PASS size="<<active<<" groups=16/64, same rays, exact output\n";
  }
  std::cout<<"PASS Z-FLOW 024\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
