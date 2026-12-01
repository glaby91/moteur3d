#include "m3d_zmemory_ray_pack.h"
#include <algorithm>
#include <random>
#include <cstring>
#include <iostream>
#include <numeric>
struct V {float x,y,z;};struct Obj{V a,b,c;};
int main(){using namespace m3d::zmemory;std::mt19937 rng(261201);std::uniform_real_distribution<float> f(-1.e6f,1.e6f);size_t checked=0;for(int trial=0;trial<1000;trial++){size_t n=1+rng()%2048;std::vector<Obj> o(n);for(auto& x:o){x={{f(rng),f(rng),f(rng)},{f(rng),f(rng),f(rng)},{f(rng),f(rng),f(rng)}};}std::vector<uint32_t> order(n);std::iota(order.begin(),order.end(),0u);std::shuffle(order.begin(),order.end(),rng);if(trial%3==0)order.back()=order.front();std::vector<RayTriangle> dst;if(!packOrdered(o,order,dst)||dst.size()!=n)return 1;for(size_t i=0;i<n;++i){const auto& s=o[order[i]];const RayTriangle expected{{s.a.x,s.a.y,s.a.z},{s.b.x,s.b.y,s.b.z},{s.c.x,s.c.y,s.c.z}};if(std::memcmp(&dst[i],&expected,36))return 2;++checked;}order.back()=uint32_t(n);if(packOrdered(o,order,dst))return 3;}std::cout<<"ray configurations 1000; bit-identical records "<<checked<<"\n";}
