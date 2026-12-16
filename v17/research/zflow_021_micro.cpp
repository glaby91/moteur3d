// Z-FLOW 021: isolated workloads, CPU output validation, native GPU timestamps.
#include "zflow_021_dx11.h"
#include <cmath>
#include <iomanip>
using Result=std::array<U,4>;
static U mix(U x){return (x^(x>>13))*1664525u+1013904223u;}
static float asfloat(U x){float f;std::memcpy(&f,&x,4);return f;}
int main(int argc,char** argv){
 try{
  bool warp=argc>1&&std::string(argv[1])=="--warp";
  std::string profile=argc==3&&std::string(argv[1])=="--profile"?argv[2]:"";
  const auto root=std::filesystem::absolute("flow-shaders");
  const std::vector<std::string> names={"alu_serial","alu_interleave","chase_serial","chase_interleave","linear","random","texture","lighting"};
  if(!profile.empty()){
   if(std::find(names.begin(),names.end(),profile)==names.end())throw std::runtime_error("unknown profile");
   auto dir=std::filesystem::path("profiles")/profile;std::filesystem::create_directories(dir);std::filesystem::current_path(dir);
  }
  Device g(warp);
  const U count=warp?259u:32771u,steps=warp?8u:32u,size=1u<<20,mask=size-1u,seed=21025u;
  std::vector<U> data(size);for(U i=0;i<size;++i)data[i]=mix(i+seed);
  auto db=g.buffer(size,4,D3D11_BIND_SHADER_RESOURCE,data.data());auto dv=g.srv(db.Get(),size);
  D3D11_TEXTURE2D_DESC td{};td.Width=1024;td.Height=1024;td.MipLevels=1;td.ArraySize=1;td.Format=DXGI_FORMAT_R32_UINT;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_IMMUTABLE;td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
  D3D11_SUBRESOURCE_DATA init{};init.pSysMem=data.data();init.SysMemPitch=4096;
  ComPtr<ID3D11Texture2D> tex;ck(g.d->CreateTexture2D(&td,&init,&tex),"texture");
  ComPtr<ID3D11ShaderResourceView> tv;ck(g.d->CreateShaderResourceView(tex.Get(),nullptr,&tv),"texture srv");
  auto output=g.buffer(count,16,D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=count;
  ComPtr<ID3D11UnorderedAccessView> ov;ck(g.d->CreateUnorderedAccessView(output.Get(),&ud,&ov),"output uav");
  D3D11_BUFFER_DESC rd{};rd.ByteWidth=count*16;rd.Usage=D3D11_USAGE_STAGING;rd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&rd,nullptr,&read),"readback");
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);U params[]={count,mask,steps,seed};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  struct Test{std::string name;ComPtr<ID3D11ComputeShader> cs;std::vector<Result> expected;};
  std::vector<Test> tests;
  {std::ofstream f("ZFLOW_021_REFLECTION.csv");f<<"variant,bytes,instructions,temp_registers,temp_arrays,static_flow,dynamic_flow,texture_load,float_instructions,int_instructions,uint_instructions\n";}
  for(auto& name:names){
   if(!profile.empty()&&name!=profile)continue;
   Test t{name,g.compile(root/(name+".hlsl")),std::vector<Result>(count)};
   for(U i=0;i<count;++i){
    auto& r=t.expected[i];for(U j=0;j<4;++j)r[j]=(i*4u+seed+j)&mask;
    if(name=="lighting"){
     float px=float(i&255u)*.01f,py=float((i>>8)&255u)*.01f,sum=0;
     for(U k=0;k<steps;++k){U q=data[(i+k)&mask];float x=float(q&255u)*.02f-px,y=float((q>>8)&255u)*.02f-py,z=1.5f;
      float r2=x*x+y*y+z*z,atten=std::max(0.f,std::min(1.f,1.f-std::sqrt(r2)*.1f));
      sum+=atten*atten*std::max(0.f,std::min(1.f,z/std::sqrt(std::max(r2,.01f))));
     }
     float vals[]={sum*.75f,sum*.5f,sum*.25f};std::memcpy(r.data(),vals,12);r[3]=steps;
    }else if(name.rfind("alu_",0)==0||name.rfind("chase_",0)==0){
     for(U k=0;k<steps;++k)for(U j=0;j<4;++j)r[j]=name.rfind("alu_",0)==0?mix(r[j]):data[r[j]]&mask;
    }else{
     for(U k=0;k<steps;++k){U p=name=="random"?mix(i*4u+k*256u+seed)&mask:(i*4u+k*256u)&mask;
      for(U j=0;j<4;++j)r[j]+=data[(p+j)&mask];}
    }
   }
   tests.push_back(std::move(t));
  }
  auto bind=[&](Test& t){ID3D11ShaderResourceView* sr[]={dv.Get(),tv.Get()};ID3D11UnorderedAccessView* ua=ov.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(t.cs.Get(),nullptr,0);g.c->CSSetShaderResources(0,2,sr);g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);};
  auto unbind=[&](){ID3D11ShaderResourceView* sr[2]{};ID3D11UnorderedAccessView* ua=nullptr;g.c->CSSetUnorderedAccessViews(0,1,&ua,nullptr);g.c->CSSetShaderResources(0,2,sr);};
  auto verify=[&](Test& t){g.c->CopyResource(read.Get(),output.Get());D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
   bool ok=true;auto p=static_cast<const Result*>(m.pData);
   for(U i=0;i<count&&ok;++i){
    if(t.name!="lighting"){ok=p[i]==t.expected[i];continue;}
    ok=p[i][3]==steps;
    for(U j=0;j<3&&ok;++j){float a=asfloat(p[i][j]),b=asfloat(t.expected[i][j]);ok=std::isfinite(a)&&std::abs(a-b)<=.0005f*std::max(1.f,std::abs(b));}
   }
   g.c->Unmap(read.Get(),0);if(!ok)throw std::runtime_error("output validation "+t.name);
  };
  auto dispatch=[&](Test& t,bool timed){bind(t);if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
   g.c->Dispatch((count+63)/64,1,1);if(timed){g.c->End(end.Get());g.c->End(dis.Get());}unbind();
   double ms=-1;if(timed){D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);if(!di.Disjoint&&di.Frequency&&b>=a)ms=1000.*double(b-a)/double(di.Frequency);}
   verify(t);return ms;
  };
  for(auto& t:tests)dispatch(t,false);
  if(!profile.empty()){
   auto& t=tests.front();bind(t);auto event=g.query(D3D11_QUERY_EVENT);auto until=std::chrono::steady_clock::now()+std::chrono::seconds(15);uint64_t total=0;
   std::cout<<"PROFILE_BEGIN "<<profile<<" invocations="<<count<<" steps="<<steps<<std::endl;
   do{for(int j=0;j<8;++j){g.c->Dispatch((count+63)/64,1,1);++total;}g.c->End(event.Get());BOOL done=FALSE;g.get(event.Get(),done);}while(std::chrono::steady_clock::now()<until);
   unbind();verify(t);std::cout<<"PROFILE_END "<<profile<<" dispatches="<<total<<std::endl;return 0;
  }
  std::ofstream csv("ZFLOW_021_MICRO.csv");csv<<"kernel,repeat,invocations,steps,logical_items,working_set_bytes,gpu_ms,validated,warp\n"<<std::setprecision(10);
  for(int rep=0;rep<(warp?1:7);++rep)for(size_t j=0;j<tests.size();++j){
   auto& t=tests[rep%2?tests.size()-1-j:j];double ms=dispatch(t,true);
   const bool light=t.name=="lighting",alu=t.name.rfind("alu_",0)==0;
   csv<<t.name<<','<<rep<<','<<count<<','<<steps<<','<<uint64_t(count)*steps*(light?1u:4u)<<','<<(alu?0:size*4u)<<','<<ms<<",1,"<<warp<<'\n';csv.flush();
  }
  std::cout<<"PASS "<<tests.size()<<" microkernels; integer outputs exact, lighting checked against CPU tolerance.\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
