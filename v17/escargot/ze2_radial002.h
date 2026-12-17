#pragma once
#include <algorithm>
#include <cmath>
namespace m3d::escargot::ze2::radial002 {
inline double precision(double r) noexcept {r=std::clamp(r,0.,1.);return .25+.75*(1.-r)*(1.-r);}
inline unsigned level(int x,int y,int bw,int bh,int w,int h,unsigned previous=0) noexcept {
 if(w<=0||h<=0)return 50;
 const double dx=std::max(0.,std::abs((2.*x+bw)/w-1.)-double(bw)/w);
 const double dy=std::max(0.,std::abs((2.*y+bh)/h-1.)-double(bh)/h);
 const double q=100.*precision(std::hypot(dx,dy)/std::sqrt(2.));
 constexpr unsigned levels[]={25,35,50,75};
 unsigned best=25;for(unsigned v:levels)if(q>=v)best=v;
 if(previous==25||previous==35||previous==50||previous==75){
  if(best>previous&&q<double(best)+3.)return previous;
  if(best<previous&&q>double(previous)-3.)return previous;
 }
 return best;
}
}
