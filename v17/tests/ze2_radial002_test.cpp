#include "../escargot/ze2_radial002.h"
#include <iostream>
#include <random>
int main(){using namespace m3d::escargot::ze2::radial002;std::mt19937 r(1729);for(int i=0;i<10000;++i){int w=320+r()%1600,h=240+r()%840,x=r()%w,y=r()%h;unsigned q=level(x,y,1,1,w,h);if(q!=25&&q!=35&&q!=50&&q!=75)return 1;if(precision(double(i)/10000)<.25)return 2;}if(level(959,539,2,2,1920,1080)!=75)return 3;std::cout<<"10000 radial allocation cases passed\n";}
