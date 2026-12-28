#include "../../engine/atmosphere/weather.h"
#include "../../engine/atmosphere/z_atmosphere.h"
#include <cmath>
#include <limits>
#include <cstdio>

int main() {
    using namespace cse::warp::atmosphere;
    int failures=0;
    auto check=[&](bool ok,const char* name){if(!ok){std::fprintf(stderr,"FAIL %s\n",name);++failures;}};
    check(rainStrength(0,1,true,23)==0,"off");
    check(rainStrength(1,.7,false,12)==.7,"manual");
    check(rainStrength(2,1,false,23)==0,"auto without clouds");
    check(rainStrength(2,1,true,23)>rainStrength(2,1,true,12),"night boost");
    check(rainStrength(2,std::numeric_limits<double>::quiet_NaN(),true,12)==0,"invalid intensity");
    check(validated({true,1.f}).grainGain<=.0066f,"gain bound");
    check(gpuPassAvailable,"GPU pass registered");
    return failures?1:0;
}
