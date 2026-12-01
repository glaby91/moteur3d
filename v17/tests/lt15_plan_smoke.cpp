#include "src/m3d_lumatrace15_plan.h"
#include <iostream>
using namespace m3d;
using namespace m3d::lumatrace15;
namespace {
Obj tri(V a,V b,V c){Obj o{};o.kind=Kind::Triangle;o.a=a;o.b=b;o.c=c;o.n0=o.n1=o.n2=norm(cross(b-a,c-a));return o;}
struct P{uint32_t counts[4]{};float lights[64][4]{},colors[64][4]{};};
struct Fixture{
 Scene s;LumaTraceCpuScene cpu;LumaTraceBvh4 bvh;P p;
 Fixture(bool reverse=false,bool blocker=false){
  V a{0,0,0},b{4,0,0},c{4,4,0},d{0,4,0};
  if(reverse)s.obj={tri(a,b,d),tri(b,c,d)};else s.obj={tri(a,b,c),tri(a,c,d)};
  if(blocker)s.obj.push_back(tri({1,1,1},{3,1,1},{2,3,1}));
  for(uint32_t i=0;i<s.obj.size();++i){s.order.push_back(i);cpu.objectToTriangle.push_back(i);cpu.primitiveOrder.push_back(i);}
  cpu.triangleCount=uint32_t(s.obj.size());LumaTraceBvh4Node n{};
  n.minX=n.minY=n.minZ=0;n.maxX=n.maxY=4;n.maxZ=blocker?1.f:0.f;n.primitiveCount=cpu.triangleCount;
  bvh.nodes.push_back(n);bvh.primitiveCount=cpu.triangleCount;p.counts[3]=1;
  p.lights[0][0]=p.lights[0][1]=2;p.lights[0][2]=2;p.lights[0][3]=5;
  for(float& x:p.colors[0])x=1;
 }
};
}
int main(){
 constexpr uint64_t mem=32ull*1024*1024;
 Plan a,b;Fixture f,g(true),h(false,true);
 if(!a.build(f.s,f.cpu,mem)||!b.build(g.s,g.cpu,mem)||a.mapped!=2||b.mapped!=2||a.charts.size()!=1||a.map[0]!=a.map[1])return 1;
 if(!a.schedule(f.s,f.cpu,f.bvh,f.p,.2f)||!b.schedule(g.s,g.cpu,g.bvh,g.p,.2f)||a.visibility||b.visibility||a.jobs.size()!=1||b.jobs.size()!=1)return 2;
 for(int k=0;k<4;++k)if(std::abs(a.gpu[0].crop[k]-b.gpu[0].crop[k])>1.e-5f)return 3;
 Plan c;if(!c.build(h.s,h.cpu,mem)||c.mapped!=2||!c.schedule(h.s,h.cpu,h.bvh,h.p,.2f)||c.visibility!=1||c.rayCap!=2||c.visibility>c.rayCap)return 4;
 h.p.lights[0][3]=.1f;if(!c.schedule(h.s,h.cpu,h.bvh,h.p,.2f)||!c.jobs.empty()||c.gpu[0].originK[3]!=0)return 5;
 h.p.lights[0][0]=std::numeric_limits<float>::quiet_NaN();if(c.schedule(h.s,h.cpu,h.bvh,h.p,.2f))return 6;
 Fixture separate;separate.s.escargotReceiverIds={1,2};Plan d;if(d.build(separate.s,separate.cpu,mem))return 7;
 Fixture optout;optout.s.lumaTraceSamples={1,255};if(d.build(optout.s,optout.cpu,mem)||d.build(f.s,f.cpu,1024))return 8;
 // Native lossless pack, including odd tail and upper valid chart IDs.
 const std::vector<uint16_t> chartIds{0,1,1024,17,1023};
 const auto packed=packChartMap(chartIds);
 if(packed.size()!=3||packed.back()!=1023u||!packChartMap({}).empty())return 9;
 for(size_t i=0;i<chartIds.size();++i)
   if(((packed[i>>1u]>>((i&1u)*16u))&65535u)!=chartIds[i])return 10;
 if((a.mappedGroups[0]&1u)==0u)return 11;
 Fixture badRadius;badRadius.p.lights[0][3]=std::numeric_limits<float>::quiet_NaN();
 Plan e;if(!e.build(badRadius.s,badRadius.cpu,mem)||e.schedule(badRadius.s,badRadius.cpu,badRadius.bvh,badRadius.p,.2f))return 12;
 std::cout<<"LT15 topology, diagonal parity, no-blocker proof, visibility cap, zero lights, invalid input and separation checks passed\n";return 0;
}
