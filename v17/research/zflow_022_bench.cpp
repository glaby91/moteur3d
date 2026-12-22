// Z-FLOW 022: short reproducible paired benchmark, complete CPU/GPU turnaround.
#include "zflow_021_dx11.h"
#include <numeric>
#include <iomanip>
#include <cmath>
int main(int argc,char** argv){
 try{
  bool warp=argc>1&&std::string(argv[1])=="--warp";
  const std::string profile=argc==3&&std::string(argv[1])=="--profile"?argv[2]:"";
  const auto root=std::filesystem::absolute("flow-shaders");
  const std::vector<std::string> valid={"ref_random","bucket_tile","bucket_direction","bucket_cell"};
  if(!profile.empty()){
   if(std::find(valid.begin(),valid.end(),profile)==valid.end())throw std::runtime_error("unknown profile");
   auto dir=std::filesystem::path("profiles")/profile;std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
  }
  std::cout<<"Z-FLOW 022b: timestamp polling outside roundtrip\n";
  Device g(warp);Scene s;s.build(0,0,32);
  const U count=warp?259u:8195u;
  const int repeats=warp?1:7;
  auto nb=g.buffer(U(s.nodes.size()),sizeof(Node),D3D11_BIND_SHADER_RESOURCE);
  auto ob=g.buffer(U(s.order.size()),4,D3D11_BIND_SHADER_RESOURCE,s.order.data());
  auto tb=g.buffer(U(s.triangles.size()),sizeof(Triangle),D3D11_BIND_SHADER_RESOURCE,s.triangles.data());
  auto rb=g.buffer(count,sizeof(Ray),D3D11_BIND_SHADER_RESOURCE);
  auto nv=g.srv(nb.Get(),U(s.nodes.size())),ov=g.srv(ob.Get(),U(s.order.size())),tv=g.srv(tb.Get(),U(s.triangles.size())),rv=g.srv(rb.Get(),count);
  auto hb=g.buffer(count,sizeof(Hit),D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> hv;ck(g.d->CreateUnorderedAccessView(hb.Get(),&ud,&hv),"hit uav");
  D3D11_BUFFER_DESC rd{};rd.ByteWidth=count*sizeof(Hit);rd.Usage=D3D11_USAGE_STAGING;rd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&rd,nullptr,&read),"readback");
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  {std::ofstream f("ZFLOW_021_REFLECTION.csv");f<<"variant,bytes,instructions,temp_registers,temp_arrays,static_flow,dynamic_flow,texture_load,float_instructions,int_instructions,uint_instructions\n";}
  auto ref=g.compile(root/"trace_ref.hlsl");
  auto bind=[&](ID3D11ComputeShader* cs){ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};ID3D11UnorderedAccessView* ua=hv.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(cs,nullptr,0);g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);};
  auto unbind=[&](){ID3D11ShaderResourceView* sr[4]{};ID3D11UnorderedAccessView* ua=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetShaderResources(0,4,sr);};
  U active=count;std::vector<Hit> actual(count);
  auto dispatch=[&](ID3D11ComputeShader* cs,bool timed){bind(cs);if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
   g.c->Dispatch((active+63)/64,1,1);if(timed){g.c->End(end.Get());g.c->End(dis.Get());}unbind();
   g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
   std::memcpy(actual.data(),m.pData,active*sizeof(Hit));g.c->Unmap(read.Get(),0);
  };
  auto readGpuMs=[&](){
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;
   g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);
   return !di.Disjoint&&di.Frequency&&b>=a?1000.*double(b-a)/double(di.Frequency):-1.;
  };
  auto profileRun=[&](ID3D11ComputeShader* cs){bind(cs);auto event=g.query(D3D11_QUERY_EVENT);auto until=std::chrono::steady_clock::now()+std::chrono::seconds(12);uint64_t total=0;
   std::cout<<"PROFILE_BEGIN "<<profile<<" rays_per_dispatch="<<active<<std::endl;
   do{for(int j=0;j<16;++j){g.c->Dispatch((active+63)/64,1,1);++total;}g.c->End(event.Get());BOOL done=FALSE;g.get(event.Get(),done);}while(std::chrono::steady_clock::now()<until);
   unbind();std::cout<<"PROFILE_END "<<profile<<" dispatches="<<total<<std::endl;};
  std::ofstream csv("ZFLOW_022.csv");if(!csv)throw std::runtime_error("CSV");
  csv<<"pattern,seed,variant,repeat,rays,gpu_ms,group_cpu_ms,restore_cpu_ms,wall_ms,validated,warp\n"<<std::setprecision(10);
  using Clock=std::chrono::steady_clock;
  auto elapsed=[](Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();};
  for(int pattern=0;pattern<5;++pattern){
   const U seed=22025u+U(pattern)*101u;
   std::mt19937 rng(seed);
   active=pattern==4?259u:count;
   auto nodes=s.nodes;
   if(pattern==4)for(auto& n:nodes)for(int a=0;a<3;++a){n.lo[a]=s.nodes[0].lo[a];n.hi[a]=s.nodes[0].hi[a];}
   g.c->UpdateSubresource(nb.Get(),0,nullptr,nodes.data(),0,0);
   U params[]={active,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
   std::vector<Ray> rays(active),packed(active);
   std::vector<U> perm(active);std::vector<Hit> restored(active);
   std::vector<U> hist(1025),cursor(1025),keys(active);
   for(U i=0;i<active;++i){
    U cell=rng()%1024u;float x=float(cell%32u)-15.875f,y=float(cell/32u)-15.875f;
    Ray r={{x,y,0},.001f,{0,0,1},0xffffffffu};
    if(pattern==1&&i%3==0)r.o[0]+=64.f;
    if(pattern==2||pattern==3){
     float dx=float(int(rng()%9u)-4)*.03f,dy=float(int(rng()%9u)-4)*.03f;
     r.d[0]=dx;r.d[1]=dy;r.o[0]-=dx*8.5f;r.o[1]-=dy*8.5f;
    }
    if(pattern==3&&i%2){r.o[2]=20;r.d[2]=-1;r.o[0]=x-r.d[0]*11.5f;r.o[1]=y-r.d[1]*11.5f;}
    rays[i]=r;
   }
   auto upload=[&](const Ray* p){D3D11_BOX box{0,0,0,active*UINT(sizeof(Ray)),1,1};g.c->UpdateSubresource(rb.Get(),0,&box,p,0,0);};
   upload(rays.data());dispatch(ref.Get(),false);
   const std::vector<Hit> expected(actual.begin(),actual.begin()+active);
   for(auto& h:expected)if(h[1]>1u)throw std::runtime_error("reference trace error");
   auto group=[&](int mode){
    // No comparison sort, allocations or intersection predictions.
    const U bins=mode==1?65u:mode==2?513u:1025u;
    std::fill_n(hist.begin(),bins,0u);
    for(U i=0;i<active;++i){
     const auto& r=rays[i];
     int x=int(std::floor(r.o[0]+16)),y=int(std::floor(r.o[1]+16));
     U key=bins-1;
     if(x>=0&&x<32&&y>=0&&y<32){
      U tile=U(y/4)*8u+U(x/4);
      if(mode==1)key=tile;
      else if(mode==2){
       U dir=U(r.d[0]>=0)+2u*U(r.d[1]>=0)+4u*U(r.d[2]>=0);
       key=tile*8u+dir;
      }else key=tile*16u+U(y%4)*4u+U(x%4);
     }
     keys[i]=key;++hist[key];
    }
    U sum=0;for(U k=0;k<bins;++k){cursor[k]=sum;sum+=hist[k];}
    for(U i=0;i<active;++i){U dst=cursor[keys[i]]++;packed[dst]=rays[i];perm[dst]=i;}
   };
   auto sample=[&](int mode,int rep,bool record){
    auto wall=Clock::now();double groupMs=0,restoreMs=0;
    if(mode){auto t=Clock::now();group(mode);groupMs=elapsed(t);}
    upload(mode?packed.data():rays.data());
    dispatch(ref.Get(),record);
    if(mode){auto t=Clock::now();for(U i=0;i<active;++i)restored[perm[i]]=actual[i];restoreMs=elapsed(t);}
    double wallMs=elapsed(wall);
    // Query polling is deliberately outside round-trip timing.
    double gpu=record?readGpuMs():-1.;
    const auto& result=mode?restored:actual;
    if(!std::equal(expected.begin(),expected.end(),result.begin()))throw std::runtime_error("exact parity failure");
    if(record){
     if(gpu<=0)throw std::runtime_error("invalid GPU timestamp");
     csv<<pattern<<','<<seed<<','<<valid[mode]<<','<<rep<<','<<active<<','<<gpu<<','<<groupMs<<','<<restoreMs<<','<<wallMs<<",1,"<<warp<<'\n';csv.flush();
    }
   };
   for(int mode=0;mode<4;++mode)sample(mode,0,false);
   if(!profile.empty()){
    if(pattern!=0)continue;
    int mode=int(std::find(valid.begin(),valid.end(),profile)-valid.begin());
    if(mode)group(mode);upload(mode?packed.data():rays.data());profileRun(ref.Get());return 0;
   }
   // Rotate and reverse order across blocks: all four variants share identical rays.
   for(int rep=0;rep<repeats;++rep)for(int j=0;j<4;++j)sample((rep%2?3-j+rep:j+rep)%4,rep,true);
   std::cout<<"pattern "<<pattern<<" PASS "<<active<<" rays, exact original order\n";
  }
  std::cout<<"PASS 4 variants x 5 deterministic workloads; all outputs exact.\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
