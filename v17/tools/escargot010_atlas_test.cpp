#include "../escargot/atlas010.h"
#include <random>
#include <iostream>
#include <cmath>
using namespace m3d::escargot::atlas010;
int main(){
 std::mt19937 rng(170650);unsigned long long accepted=0,rejected=0;
 for(unsigned round=0;round<1000;++round){
  int w=320+int(rng()%3521),h=180+int(rng()%1981),aw=w*3/4,ah=h*3/4;
  Packer pack(aw,ah);std::vector<Tile> used;
  for(unsigned j=0;j<20;++j){
   int x=int(rng()%w),y=int(rng()%h),rw=1+int(rng()%(w-x)),rh=1+int(rng()%(h-y));Tile t;
   if(!pack.add(x,y,rw,rh,w,h,50,t)){++rejected;continue;}
   ++accepted;
   if(t.x<0||t.y<0||t.w<=0||t.h<=0||t.x+t.w>aw||t.y+t.h>ah)return 1;
   for(const auto& u:used)if(t.x<u.x+u.w&&t.x+t.w>u.x&&t.y<u.y+u.h&&t.y+t.h>u.y)return 2;
   double x0=(x+.5)*t.vw/w+t.ox,x1=(x+rw-.5)*t.vw/w+t.ox;
   double y0=(y+.5)*t.vh/h+t.oy,y1=(y+rh-.5)*t.vh/h+t.oy;
   if(x0<t.x||x1>t.x+t.w||y0<t.y||y1>t.y+t.h)return 3;
   used.push_back(t);
  }
 }
 if(!accepted||!rejected)return 4;
 std::cout<<"Atlas test: "<<accepted<<" accepted, "<<rejected<<" rejected; no overlap or out-of-range mapping\n";
}
