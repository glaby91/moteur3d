// Z-FLOW 025: real trace and independent division A/B, exact normal IEEE oracle.
#include "zflow_021_dx11.h"
#include <cmath>
#include <iomanip>
static float asFloat(U u){float f;std::memcpy(&f,&u,4);return f;}
static U bits(float f){U u;std::memcpy(&u,&f,4);return u;}
static bool nanBits(U x){return (x&0x7fffffffu)>0x7f800000u;}
int main(int argc,char** argv){
 try{
  const bool warp=argc==2&&std::string(argv[1])=="--warp";
  const U count=warp?259u:32771u;
  Device g(warp);Scene s;s.build(0,0,32);
  // Varied triangle edge lengths, inside existing conservative leaf bounds.
  for(U i=0;i<s.triangles.size();++i){auto& t=s.triangles[i];t.b[0]=t.a[0]+.25f+float(i%11)*.0625f;t.c[1]=t.a[1]+.25f+float(i%9)*.0625f;}
  auto nb=g.buffer(U(s.nodes.size()),sizeof(Node),D3D11_BIND_SHADER_RESOURCE,s.nodes.data());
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
  const char* names[]={"ref","residual","power","combined"};
  std::array<ComPtr<ID3D11ComputeShader>,4> trace,divide;
  for(int i=0;i<4;++i){
   trace[i]=g.compile(std::filesystem::path("flow-shaders")/(std::string("trace_")+names[i]+".hlsl"));
   divide[i]=g.compile(std::filesystem::path("flow-shaders")/(std::string("divide_")+names[i]+".hlsl"));
  }
  std::vector<Hit> actual(count);
  U params[]={count,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
  auto dispatch=[&](ID3D11ComputeShader* cs,bool timed){
   ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),rv.Get()};
   ID3D11UnorderedAccessView* ua=hv.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(cs,nullptr,0);g.c->CSSetShaderResources(0,4,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
   if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
   g.c->Dispatch((count+15)/16,1,1);
   if(timed){g.c->End(end.Get());g.c->End(dis.Get());}
   ID3D11ShaderResourceView* nullSrv[4]{};ua=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetShaderResources(0,4,nullSrv);
   g.c->CopyResource(read.Get(),hb.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
   std::memcpy(actual.data(),m.pData,count*sizeof(Hit));g.c->Unmap(read.Get(),0);
   if(!timed)return -1.;
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);
   if(di.Disjoint||!di.Frequency||b<=a)throw std::runtime_error("invalid GPU timestamp");
   return 1000.*double(b-a)/double(di.Frequency);
  };
  std::ofstream csv("ZFLOW_025.csv");if(!csv)throw std::runtime_error("CSV");
  csv<<"workload,variant,repeat,items,gpu_ms,normal_cpu_checks,power_denominators,validated,warp\n"<<std::setprecision(10);
  const char* workloads[]={"parallel","mixed","coherent","divide_power","divide_general","divide_edges"};
  for(int pattern=0;pattern<6;++pattern){
   const bool iso=pattern>=3;std::mt19937 rng(25025u+U(pattern)*101u);
   std::vector<Ray> rays(count);U cpuChecks=0,powers=0;
   for(U i=0;i<count;++i){
    if(!iso){
     U cell=pattern==2?(i/32)%1024u:rng()%1024u;
     float x=float(cell%32u)-15.875f,y=float(cell/32u)-15.875f;
     float dx=pattern==0?0.f:float(int(rng()%9)-4)*.03f,dy=pattern==0?0.f:float(int(rng()%9)-4)*.03f;
     bool reverse=pattern!=0&&(i%2)!=0;float z=reverse?20.f:0.f,dist=reverse?11.5f:8.5f;
     Ray r={{x-dx*dist,y-dy*dist,z},.001f,{dx,dy,reverse?-1.f:1.f},0xffffffffu};
     if(pattern==1&&i%5==0)r.o[0]+=64.f;
     rays[i]=r;
    }else{
     Ray r{};
     for(int k=0;k<3;++k){
      U ea=1u+rng()%254u,eb=1u+rng()%254u,ma=rng()&0x7fffffu,mb=rng()&0x7fffffu;
      if(pattern==3&&(i+k)%4!=0)mb=0;
      if(pattern==5){if(i%7==0)ea=0;if(i%11==0)eb=0;if(i%13==0)ea=255;if(i%17==0)eb=255;
       if(i%19==0)ma=0;if(i%23==0)mb=0;if(i%29==0)ma=0x7fffffu;if(i%31==0)mb=0x7fffffu;}
      U a=(rng()&0x80000000u)|(ea<<23)|ma,b=(rng()&0x80000000u)|(eb<<23)|mb;
      r.o[k]=asFloat(a);r.d[k]=asFloat(b);
      int exponent=int(ea)-int(eb)+127-int(ma<mb);
      if(ea&&eb&&ea<255&&eb<255&&exponent>0&&exponent<254){++cpuChecks;if(mb==0)++powers;}
     }rays[i]=r;
    }
   }
   g.c->UpdateSubresource(rb.Get(),0,nullptr,rays.data(),0,0);
   auto& set=iso?divide:trace;
   dispatch(set[0].Get(),false);const auto expected=actual;
   if(!iso){for(auto& h:expected)if(h[1]>1)throw std::runtime_error("reference trace error");}
   else for(U i=0;i<count;++i)for(int k=0;k<3;++k){
    U a=bits(rays[i].o[k]),b=bits(rays[i].d[k]),ea=(a>>23)&255u,eb=(b>>23)&255u;
    int e=int(ea)-int(eb)+127-int((a&0x7fffffu)<(b&0x7fffffu));
    if(ea&&eb&&ea<255&&eb<255&&e>0&&e<254){
     volatile float numerator=rays[i].o[k],denominator=rays[i].d[k];float q=numerator/denominator;
     if(expected[i][2+k]!=bits(q))throw std::runtime_error("reference CPU division mismatch");
    }
   }
   auto verify=[&](){for(U i=0;i<count;++i)for(int k=0;k<8;++k)
    if(actual[i][k]!=expected[i][k]&&!(iso&&k>=2&&k<=4&&nanBits(actual[i][k])&&nanBits(expected[i][k])))throw std::runtime_error("candidate parity mismatch");};
   for(int v=0;v<4;++v){dispatch(set[v].Get(),false);verify();}
   for(int rep=0;rep<(warp?1:3);++rep)for(int j=0;j<4;++j){
    int v=(rep%2?3-j+rep:j+rep)%4;double ms=dispatch(set[v].Get(),true);verify();
    csv<<workloads[pattern]<<','<<names[v]<<','<<rep<<','<<count<<','<<ms<<','<<cpuChecks<<','<<powers<<",1,"<<warp<<'\n';csv.flush();
   }
   std::cout<<"PASS "<<workloads[pattern]<<" items="<<count<<" normal_cpu_checks="<<cpuChecks<<" power_denominators="<<powers<<"\n";
  }
  std::cout<<"PASS Z-FLOW 025; trace bit exact, division exact except NaN payload class\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
