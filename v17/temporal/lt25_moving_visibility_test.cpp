#include "m3d_lt2_visibility.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
int main(){
 using namespace m3d;using namespace m3d::lt2;using Clock=std::chrono::steady_clock;
 std::mt19937 rng(173);std::uniform_real_distribution<float> p(-100,100),r(.01f,3.f);
 auto cat=std::make_shared<Catalogue>();
 for(unsigned i=0;i<4096;++i){V a{p(rng),p(rng),p(rng)},d{r(rng),r(rng),r(rng)};cat->opaque.push_back({a-d,a+d});}
 cat->opaque[0]={{0,0,.08f},{0,0,.08f}};cat->opaque[1]={{0,0,10000},{0,0,10000}};
 cat->boxes=cat->opaque;MovingVisibility memo;double original=0,candidate=0;
 for(unsigned i=0;i<1000;++i){
  float t=float(i)*.005f;Camera c{};c.eye={std::sin(t)*3,0,std::cos(t)*3};c.f={std::sin(t),0,std::cos(t)};c.r={std::cos(t),0,-std::sin(t)};c.u={0,1,0};c.tanHalf=1;c.aspect=16.f/9.f;
  if(i==500){auto changed=std::make_shared<Catalogue>(*cat);changed->opaque[0]={{10,10,10},{12,12,12}};cat=changed;}
  auto a=Clock::now();auto old=prepare(c,cat);original+=std::chrono::duration<double,std::milli>(Clock::now()-a).count();
  a=Clock::now();auto next=memo.prepare(c,cat);candidate+=std::chrono::duration<double,std::milli>(Clock::now()-a).count();
  assert(next.lt25FastVisibility&&old.opaque==next.opaque&&old.boxes==next.boxes&&next.catalogue==cat);
 }
 std::cout<<"PASS 8192000 moving visibility decisions reference_ms="<<original<<" candidate_ms="<<candidate<<'\n';
}
