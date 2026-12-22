#include "m3d_zmemory_light_grid.h"
#include <random>
#include <iostream>
#include <limits>
int main(){using namespace m3d::zmemory;std::mt19937 rng(261201);std::uniform_real_distribution<float> U(0.f,1.f);uint64_t before=0,after=0,miss=0,checks=0,enabled=0;float light[256][4]{};std::vector<uint32_t> data;
for(unsigned trial=0;trial<1000;++trial){uint32_t n=8+rng()%249;float extent=trial%5==0?100000.f:trial%5==1?1.f:trial%5==2?20.f:100.f;float base=trial%7==0?500000.f:0.f;for(uint32_t i=0;i<n;++i){for(unsigned a=0;a<3;++a)light[i][a]=base+(U(rng)-.5f)*extent;light[i][3]=i%13==0?0.f:extent*(.005f+U(rng)*(trial%9==0?.85f:.16f));}if(buildLightGrid(light,n,data))++enabled;
for(unsigned j=0;j<160;++j){float p[3];uint32_t k=rng()%n;for(unsigned a=0;a<3;++a)p[a]=j%3==0?light[k][a]:(base+(U(rng)-.5f)*extent*1.2f);if(j%3==0)p[j%3]+=std::nextafter(light[k][3],j%2?0.f:INFINITY);if(j%17==0)p[1]=base+extent*8;auto ids=lightCandidates(data,p,n,true);if(!std::is_sorted(ids.begin(),ids.end())||std::adjacent_find(ids.begin(),ids.end())!=ids.end())return 2;before+=n;after+=ids.size();++checks;for(uint32_t i=0;i<n;++i){float dx=light[i][0]-p[0],dy=light[i][1]-p[1],dz=light[i][2]-p[2];float d=std::sqrt(dx*dx+dy*dy+dz*dz);if(d<light[i][3]&&d>.0001f&&!std::binary_search(ids.begin(),ids.end(),i))++miss;}}
}
light[0][0]=std::numeric_limits<float>::quiet_NaN();if(buildLightGrid(light,256,data)||!data.empty()||buildLightGrid(light,257,data)||buildLightGrid(light,0,data))return 3;
std::cout<<"grid configurations 1000; positions "<<checks<<"; candidate tests "<<before<<" -> "<<after<<"; missed "<<miss<<"\n";return miss?1:0;}
