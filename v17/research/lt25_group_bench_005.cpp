#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>
struct B{float mn[3],mx[3];};
B unite(B a,const B& b){for(int j=0;j<3;j++){a.mn[j]=std::min(a.mn[j],b.mn[j]);a.mx[j]=std::max(a.mx[j],b.mx[j]);}return a;}
bool finite(const B& b){for(int j=0;j<3;j++)if(!std::isfinite(b.mn[j])||!std::isfinite(b.mx[j])||b.mn[j]>b.mx[j])return false;return true;}
struct Group{B b;bool valid;};
Group build(const std::vector<B>& a,size_t i){Group g{a[i],finite(a[i])};for(size_t k=i+1;k<std::min(a.size(),i+16);k++){g.valid=g.valid&&finite(a[k]);g.b=unite(g.b,a[k]);}return g;}
struct Plane{float n[3],d;};
using Planes=std::array<Plane,6>;
bool visible(const B& b,const Planes& p){if(!finite(b))return true;for(const auto& plane:p){float q=0;for(int j=0;j<3;j++)q+=plane.n[j]*(plane.n[j]>=0?b.mx[j]:b.mn[j]);if(q<plane.d)return false;}return true;}
void eval(const std::vector<B>& a,const std::vector<Group>* pre,const Planes& p,std::vector<uint8_t>& out){out.assign(a.size(),0);for(size_t i=0;i<a.size();i+=16){auto g=pre?(*pre)[i/16]:build(a,i);if(g.valid&&!visible(g.b,p))continue;for(size_t j=i;j<std::min(a.size(),i+16);j++)out[j]=visible(a[j],p);}}
int main(){std::mt19937 gen(2516);std::uniform_real_distribution<float> u(-100,100),e(.01,2),v(-1,1);std::vector<B> a(32768);for(size_t i=0;i<a.size();i+=16){float c[3]={u(gen),u(gen),u(gen)};for(size_t k=i;k<i+16;k++)for(int j=0;j<3;j++){float x=c[j]+v(gen)*5,h=e(gen);a[k].mn[j]=x-h;a[k].mx[j]=x+h;}}
for(size_t i=0;i<a.size();i+=1021)a[i].mn[0]=NAN;
std::vector<Group> groups;for(size_t i=0;i<a.size();i+=16)groups.push_back(build(a,i));
std::vector<Planes> poses(1000);for(auto& p:poses)for(auto& q:p){for(float& x:q.n)x=v(gen);q.d=u(gen)*.6f;}
std::vector<uint8_t> x,y;size_t checks=0,visibleCount=0;for(auto& p:poses){eval(a,nullptr,p,x);eval(a,&groups,p,y);if(x!=y)return 1;checks+=x.size();visibleCount+=std::count(x.begin(),x.end(),1);}
using C=std::chrono::steady_clock;double dt[2]{};uint64_t checksum=0;for(int round=0;round<4;round++)for(int step=0;step<2;step++){int m=(step+round)%2;auto start=C::now();for(const auto& p:poses){eval(a,m?&groups:nullptr,p,x);checksum+=std::count(x.begin(),x.end(),1);}dt[m]+=std::chrono::duration<double>(C::now()-start).count();}
std::cout<<"poses="<<poses.size()<<" checks="<<checks<<" visible="<<visibleCount<<" groups="<<groups.size()<<" bytes="<<groups.size()*sizeof(Group)<<" baseline_s="<<dt[0]<<" precomputed_s="<<dt[1]<<" checksum="<<checksum<<"\n";}
