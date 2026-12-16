// Z-FLOW 021: real ZE2, coherent ray ordering and independent child preloads.
#include "zflow_021_dx11.h"
#include <numeric>
#include <iomanip>
int main(int argc,char** argv){
 try{
  bool warp=argc>1&&std::string(argv[1])=="--warp";
  const std::string profile=argc==3&&std::string(argv[1])=="--profile"?argv[2]:"";
  const auto root=std::filesystem::absolute("flow-shaders");
  const std::vector<std::string> valid={"ref_random","ref_sorted","prefetch_random","prefetch_sorted","triangle"};
  if(!profile.empty()){
   if(std::find(valid.begin(),valid.end(),profile)==valid.end())throw std::runtime_error("unknown profile");
   auto dir=std::filesystem::path("profiles")/profile;std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
  }
  Device g(warp);Scene s;s.build(0,0,32);
  const U count=warp?259u:8195u;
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
  auto ref=g.compile(root/"trace_ref.hlsl"),pre=g.compile(root/"trace_prefetch.hlsl"),tri=g.compile(root/"triangle.hlsl");
  auto bind=[&](ID3D11ComputeShader* cs){ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};ID3D11UnorderedAccessView* ua=hv.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(cs,nullptr,0);g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);};
  auto unbind=[&](){ID3D11ShaderResourceView* sr[4]{};ID3D11UnorderedAccessView* ua=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetShaderResources(0,4,sr);};
  U active=count;std::vector<Hit> actual(count);
  auto dispatch=[&](ID3D11ComputeShader* cs,bool timed){bind(cs);if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
   g.c->Dispatch((active+63)/64,1,1);if(timed){g.c->End(end.Get());g.c->End(dis.Get());}unbind();
   double ms=-1;if(timed){D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);if(!di.Disjoint&&di.Frequency&&b>=a)ms=1000.*double(b-a)/double(di.Frequency);}
   g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
   std::memcpy(actual.data(),m.pData,active*sizeof(Hit));g.c->Unmap(read.Get(),0);return ms;
  };
  auto profileRun=[&](ID3D11ComputeShader* cs){bind(cs);auto event=g.query(D3D11_QUERY_EVENT);auto until=std::chrono::steady_clock::now()+std::chrono::seconds(15);uint64_t total=0;
   std::cout<<"PROFILE_BEGIN "<<profile<<" rays_per_dispatch="<<active<<std::endl;
   do{for(int j=0;j<16;++j){g.c->Dispatch((active+63)/64,1,1);++total;}g.c->End(event.Get());BOOL done=FALSE;g.get(event.Get(),done);}while(std::chrono::steady_clock::now()<until);
   unbind();std::cout<<"PROFILE_END "<<profile<<" dispatches="<<total<<std::endl;};
  std::ofstream csv("ZFLOW_021_TRACE.csv");csv<<"pattern,variant,repeat,rays,gpu_ms,sort_pack_cpu_ms,upload_submit_cpu_ms,validated,warp\n"<<std::setprecision(10);
  std::mt19937 rng(21025);
  for(int pattern=0;pattern<5;++pattern){
   // Last pattern isolates one triangle intersection per ray; same output
   // must match traversal of the whole non-overlapping scene.
   active=pattern==3?259u:count;
   auto nodes=s.nodes;
   if(pattern==3)for(auto& n:nodes)for(int a=0;a<3;++a){n.lo[a]=s.nodes[0].lo[a];n.hi[a]=s.nodes[0].hi[a];}
   g.c->UpdateSubresource(nb.Get(),0,nullptr,nodes.data(),0,0);
   U params[]={active,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
   std::vector<Ray> rays(active),sorted(active);std::vector<U> keys(active),perm(active);
   for(U i=0;i<active;++i){U cell=rng()%1024u;float x=float(cell%32u)-15.875f,y=float(cell/32u)-15.875f;
    if(pattern==1&&i%3==0)x+=64.f;
    rays[i]={{x,y,0},.001f,{0,0,1},0xffffffffu};
    if(pattern==2)rays[i]={{x-.085f,y-.1275f,0},.001f,{.01f,.015f,1},0xffffffffu};
    if(pattern==4){const auto& t=s.triangles[i%s.triangles.size()];rays[i]={{t.a[0]+.125f,t.a[1]+.125f,0},.001f,{0,0,1},0xffffffffu};}
    // Group by coarse spatial tile, then by cell; preserve ray identity.
    U a=cell%32u,b=cell/32u;keys[i]=((b/4u)*8u+a/4u)*16u+(b%4u)*4u+a%4u;
    if(pattern==1&&i%3==0)keys[i]+=1024u;
   }
   using Clock=std::chrono::steady_clock;auto begin=Clock::now();
   std::iota(perm.begin(),perm.end(),0u);
   std::stable_sort(perm.begin(),perm.end(),[&](U a,U b){return keys[a]<keys[b];});
   for(U i=0;i<active;++i)sorted[i]=rays[perm[i]];
   double sortMs=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
   auto upload=[&](bool ordered){auto now=Clock::now();D3D11_BOX box{0,0,0,active*UINT(sizeof(Ray)),1,1};g.c->UpdateSubresource(rb.Get(),0,&box,ordered?sorted.data():rays.data(),0,0);return std::chrono::duration<double,std::milli>(Clock::now()-now).count();};
   upload(false);dispatch(ref.Get(),false);std::vector<Hit> expected(actual.begin(),actual.begin()+active);
   for(auto& h:expected)if(h[1]>1u)throw std::runtime_error("reference trace error");
   auto verify=[&](bool ordered){for(U i=0;i<active;++i)if(actual[i]!=expected[ordered?perm[i]:i])throw std::runtime_error("trace parity mismatch");};
   if(pattern==4){
    dispatch(tri.Get(),false);verify(false);
    if(profile=="triangle"){profileRun(tri.Get());return 0;}
    for(int rep=0;rep<(warp?1:7);++rep){double uploadMs=upload(false),ms=dispatch(tri.Get(),true);verify(false);csv<<pattern<<",triangle,"<<rep<<','<<active<<','<<ms<<",0,"<<uploadMs<<",1,"<<warp<<'\n';}
    continue;
   }
   struct Variant{const char* name;ID3D11ComputeShader* cs;bool sorted;};
   const Variant v[]={{"ref_random",ref.Get(),false},{"ref_sorted",ref.Get(),true},{"prefetch_random",pre.Get(),false},{"prefetch_sorted",pre.Get(),true}};
   for(auto& x:v){upload(x.sorted);dispatch(x.cs,false);verify(x.sorted);}
   if(!profile.empty()&&profile!="triangle"){
    for(auto& x:v)if(profile==x.name){upload(x.sorted);profileRun(x.cs);return 0;}
   }
   if(!profile.empty())continue;
   for(int rep=0;rep<(warp?1:7);++rep)for(int j=0;j<4;++j){
    auto& x=v[rep%2?3-j:j];double uploadMs=upload(x.sorted),ms=dispatch(x.cs,true);verify(x.sorted);
    csv<<pattern<<','<<x.name<<','<<rep<<','<<active<<','<<ms<<','<<(x.sorted?sortMs:0.)<<','<<uploadMs<<",1,"<<warp<<'\n';csv.flush();
   }
   std::cout<<"pattern "<<pattern<<" PASS exact hits in original ray order\n";
  }
  std::cout<<"PASS 4 trace variants x 4 patterns and isolated triangle parity.\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
