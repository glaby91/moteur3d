#include "wsi_recovery.h"
#include "presentation_epoch.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace cse::android_wsi;
    unsigned checks=0;
    for(int i=0;i<1000;++i){
        Recovery r;
        PresentationEpoch gate;
        const auto old=gate.snapshot();assert(gate.accepts(old));++checks;
        gate.setForeground(true);assert(gate.snapshot()==old);++checks;
        gate.setForeground(false);assert(!gate.accepts(old));++checks;
        const auto paused=gate.snapshot();assert(!gate.accepts(paused));++checks;
        gate.setForeground(false);assert(gate.snapshot()==paused);++checks;
        gate.setForeground(true);assert(!gate.accepts(old));++checks;
        assert(gate.accepts(gate.snapshot()));++checks;
        for(auto s:{"Android presentation interrupted by lifecycle","Qt Android Vulkan surface unavailable","Vulkan swapchain became out of date before presentation","Acquire native Vulkan display image: -1000001004","Acquire native Vulkan display image: -1000000000"}){assert(transient(s));++checks;}
        for(auto s:{"","Device lost","Acquire native Vulkan display image: -4","Vulkan swapchain became out of date before presentation extra"}){assert(!transient(s));++checks;}
        for(unsigned n=0;n<Recovery::limit;++n){assert(r.retry());++checks;}
        assert(!r.retry());++checks;r.reset();assert(r.retry());++checks;
    }
    std::cout<<checks<<" assertions passed\n";
}
