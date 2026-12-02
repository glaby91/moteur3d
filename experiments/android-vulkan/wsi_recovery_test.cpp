#include "wsi_recovery.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace cse::android_wsi;
    unsigned checks=0;
    for(int i=0;i<1000;++i){
        Recovery r;
        for(auto s:{"Qt Android Vulkan surface unavailable","Vulkan swapchain became out of date before presentation","Acquire native Vulkan display image: -1000001004","Acquire native Vulkan display image: -1000000000"}){assert(transient(s));++checks;}
        for(auto s:{"","Device lost","Acquire native Vulkan display image: -4","Vulkan swapchain became out of date before presentation extra"}){assert(!transient(s));++checks;}
        for(unsigned n=0;n<Recovery::limit;++n){assert(r.retry());++checks;}
        assert(!r.retry());++checks;r.reset();assert(r.retry());++checks;
    }
    std::cout<<checks<<" assertions passed\n";
}
