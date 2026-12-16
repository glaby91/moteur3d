// Z-FLOW 026: actual CSPaths transcript parity, layered optical scene.
#include "zflow_021_dx11.h"
#include <iomanip>
struct Path{Ray initial;U receiver,quota,offset,maxCrossings;};
struct Optical{float n0[3];U owner;float n1[3],transmission,n2[3],pad0,geometric[3],pad1;};
static_assert(sizeof(Path)==48&&sizeof(Optical)==64);
int main(int argc,char** argv){
 try{
  const bool warp=argc==2&&std::string(argv[1])=="--warp";
  const U count=warp?259u:4099u;
  Device g(warp);Scene layer;layer.build(0,0,32);
  Scene s;s.nodes.emplace_back();std::vector<Optical> optical;
  Node root{};root.children=3;U roots[3]{};
  for(U k=0;k<3;++k){
   U no=U(s.nodes.size()),to=U(s.triangles.size());roots[k]=no;
   for(auto n:layer.nodes){
    n.lo[2]+=4.f*k;n.hi[2]+=4.f*k;
    if(n.children){n.c0+=no;n.c1+=no;n.c2+=no;n.c3+=no;}else n.first+=to;
    n.pad+=no;s.nodes.push_back(n);
   }
   for(U j=0;j<layer.triangles.size();++j){
    auto t=layer.triangles[j];t.a[2]+=4.f*k;t.b[2]+=4.f*k;t.c[2]+=4.f*k;
    s.triangles.push_back(t);s.order.push_back(to+layer.order[j]);
    float tilt=float(int(j%7)-3)*.035f;
    float trans=k==1?0.f:(j%13==0?0.f:k==0?.8f:.55f);
    optical.push_back({{tilt,0,1},k+1,{0,tilt,1},trans,{-tilt,0,1},0,{0,0,1},0});
   }
  }
  root.c0=roots[0];root.c1=roots[1];root.c2=roots[2];
  for(int a=0;a<3;++a){root.lo[a]=s.nodes[roots[0]].lo[a];root.hi[a]=s.nodes[roots[2]].hi[a];}
  s.nodes[0]=root;
  const U cap=count*13;
  auto nb=g.buffer(U(s.nodes.size()),sizeof(Node),D3D11_BIND_SHADER_RESOURCE,s.nodes.data());
  auto ob=g.buffer(U(s.order.size()),4,D3D11_BIND_SHADER_RESOURCE,s.order.data());
  auto tb=g.buffer(U(s.triangles.size()),sizeof(Triangle),D3D11_BIND_SHADER_RESOURCE,s.triangles.data());
  auto ab=g.buffer(U(optical.size()),sizeof(Optical),D3D11_BIND_SHADER_RESOURCE,optical.data());
  auto pb=g.buffer(count,sizeof(Path),D3D11_BIND_SHADER_RESOURCE);
  auto nv=g.srv(nb.Get(),U(s.nodes.size())),ov=g.srv(ob.Get(),U(s.order.size())),tv=g.srv(tb.Get(),U(s.triangles.size())),av=g.srv(ab.Get(),U(optical.size())),pv=g.srv(pb.Get(),count);
  auto eb=g.buffer(cap,sizeof(Hit),D3D11_BIND_UNORDERED_ACCESS);
  D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=cap;
  ComPtr<ID3D11UnorderedAccessView> ev;ck(g.d->CreateUnorderedAccessView(eb.Get(),&ud,&ev),"event uav");
  D3D11_BUFFER_DESC rd{};rd.ByteWidth=cap*sizeof(Hit);rd.Usage=D3D11_USAGE_STAGING;rd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;ck(g.d->CreateBuffer(&rd,nullptr,&read),"readback");
  auto cb=g.buffer(1,16,D3D11_BIND_CONSTANT_BUFFER,nullptr,false);
  U params[]={count,U(s.nodes.size()),U(s.triangles.size()),U(s.order.size())};g.c->UpdateSubresource(cb.Get(),0,nullptr,params,0,0);
  auto dis=g.query(D3D11_QUERY_TIMESTAMP_DISJOINT),start=g.query(D3D11_QUERY_TIMESTAMP),end=g.query(D3D11_QUERY_TIMESTAMP);
  {std::ofstream f("ZFLOW_021_REFLECTION.csv");f<<"variant,bytes,instructions,temp_registers,temp_arrays,static_flow,dynamic_flow,texture_load,float_instructions,int_instructions,uint_instructions\n";}
  auto ref=g.compile(L"flow-shaders/paths_ref.hlsl"),res=g.compile(L"flow-shaders/paths_residual.hlsl");
  std::vector<Hit> actual(cap);U packed=0;
  auto dispatch=[&](ID3D11ComputeShader* cs,bool timed){
   ID3D11ShaderResourceView* sr[]={nv.Get(),ov.Get(),tv.Get(),nullptr,av.Get(),pv.Get()};ID3D11UnorderedAccessView* ua=ev.Get();ID3D11Buffer* cc=cb.Get();
   g.c->CSSetShader(cs,nullptr,0);g.c->CSSetShaderResources(0,6,sr);g.c->CSSetUnorderedAccessViews(1,1,&ua,nullptr);g.c->CSSetConstantBuffers(0,1,&cc);
   if(timed){g.c->Begin(dis.Get());g.c->End(start.Get());}
   g.c->Dispatch((count+63)/64,1,1);
   if(timed){g.c->End(end.Get());g.c->End(dis.Get());}
   ID3D11ShaderResourceView* nil[6]{};ua=nullptr;g.c->CSSetUnorderedAccessViews(1,1,&ua,nullptr);g.c->CSSetShaderResources(0,6,nil);
   D3D11_BOX box{0,0,0,packed*UINT(sizeof(Hit)),1,1};g.c->CopySubresourceRegion(read.Get(),0,0,0,0,eb.Get(),0,&box);
   D3D11_MAPPED_SUBRESOURCE m{};ck(g.c->Map(read.Get(),0,D3D11_MAP_READ,0,&m),"map");
   std::memcpy(actual.data(),m.pData,packed*sizeof(Hit));g.c->Unmap(read.Get(),0);
   if(!timed)return -1.;
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT di{};UINT64 a=0,b=0;g.get(dis.Get(),di);g.get(start.Get(),a);g.get(end.Get(),b);
   if(di.Disjoint||!di.Frequency||b<=a)throw std::runtime_error("invalid GPU timestamp");
   return 1000.*double(b-a)/double(di.Frequency);
  };
  std::ofstream csv("ZFLOW_026_PATHS.csv");csv<<"pattern,variant,repeat,paths,gpu_ms,events,reflections,transmissions,misses,validated,warp\n"<<std::setprecision(10);
  uint64_t allReflections=0,allTransmissions=0,allMisses=0;
  for(int pattern=0;pattern<3;++pattern){
   std::mt19937 rng(26025+pattern);std::vector<Path> paths(count);U offset=0;
   for(U i=0;i<count;++i){
    U cell=pattern==2?(i/16)%1024:rng()%1024;
    float x=float(cell%32)-15.875f,y=float(cell/32)-15.875f;
    bool reverse=pattern!=0&&(i%2);float dx=pattern==0?0.f:float(int(rng()%5)-2)*.005f,dy=pattern==0?0.f:float(int(rng()%5)-2)*.005f;
    float z=reverse?24.f:0.f;
    Ray r={{x,y,z},.001f,{dx,dy,reverse?-1.f:1.f},0xffffffffu};
    if(i%11==0)r.o[0]+=64.f;
    U quota=pattern==0?12u:2u+rng()%11u;
    U crossings=pattern==0?8u:1u+rng()%8u;
    U receiver=pattern==1?1u+rng()%3u:2u;
    paths[i]={r,receiver,quota,offset,crossings};offset+=quota;
   }
   packed=offset+count;if(packed>cap)throw std::runtime_error("capacity");
   g.c->UpdateSubresource(pb.Get(),0,nullptr,paths.data(),0,0);
   dispatch(ref.Get(),false);const auto expected=actual;
   uint64_t events=0,reflections=0,transmissions=0,misses=0;
   for(U i=0;i<count;++i){
    U base=paths[i].offset+i,flags=expected[base+1][7],used=flags&255u,err=(flags>>8)&255u,secondary=(flags>>16)&255u;
    if(!used||used>paths[i].quota||err||flags>>24||(secondary!=255u&&(!secondary||secondary>used)))throw std::runtime_error("invalid reference transcript");
    events+=used;if(secondary!=255u)++reflections;
    for(U j=0;j<used;++j){
     auto& e=expected[base+1+j];if(e[1]==0)++misses;else if(e[1]!=1||e[0]>=optical.size())throw std::runtime_error("invalid hit");
     else if(j<secondary&&optical[e[0]].owner!=paths[i].receiver&&optical[e[0]].transmission>0)++transmissions;
    }
   }
   allReflections+=reflections;allTransmissions+=transmissions;allMisses+=misses;
   auto verify=[&](){for(U i=0;i<count;++i){U base=paths[i].offset+i,used=expected[base+1][7]&255u;for(U j=0;j<=used;++j)if(actual[base+j]!=expected[base+j])throw std::runtime_error("path transcript mismatch");}};
   dispatch(res.Get(),false);verify();
   for(int rep=0;rep<(warp?1:3);++rep)for(int j=0;j<2;++j){
    bool candidate=(rep+j)%2;double ms=dispatch(candidate?res.Get():ref.Get(),true);verify();
    csv<<pattern<<','<<(candidate?"residual":"ref")<<','<<rep<<','<<count<<','<<ms<<','<<events<<','<<reflections<<','<<transmissions<<','<<misses<<",1,"<<warp<<'\n';csv.flush();
   }
   std::cout<<"PASS pattern="<<pattern<<" events="<<events<<" reflections="<<reflections<<" transmissive_hits="<<transmissions<<" misses="<<misses<<"\n";
  }
  if(!allReflections||!allTransmissions||!allMisses)throw std::runtime_error("insufficient optical coverage");
  std::cout<<"PASS actual CSPaths headers and used events bit exact\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
