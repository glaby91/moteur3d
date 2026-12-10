#include "backend_catalog.h"
#include <iostream>
using namespace cse::v17render;
static_assert(resolveBackendId("vulkan",0)==int(Backend::Vulkan));
static_assert(resolveBackendId("missing",0)==int(Backend::Invalid));
static_assert(resolveBackendId("",6)==int(Backend::LumaTrace));
static_assert(isCpu(int(Backend::Cpu))&&isCpu(int(Backend::CpuGi))&&
              isCpu(int(Backend::CpuGiExtended)));
static_assert(isGi(int(Backend::Cpu))&&isGi(int(Backend::CpuGi))&&
              isGi(int(Backend::CpuGiExtended)));
static_assert(!isGpu(int(Backend::Cpu))&&isRaster(int(Backend::D3D11Raster)));
int main(){
    unsigned checks=0;
    for(const auto& d:backendCatalog){
        if(backendByName(d.key)!=&d||backendById(int(d.id))!=&d||
           resolveBackendId(d.key,-1)!=int(d.id)||backendKey(int(d.id))!=d.key)return 1;
        checks+=4;
        for(const auto& e:backendCatalog)if(&d!=&e&&d.key==e.key)return 2;
    }
    std::cout<<checks<<" catalog roundtrip checks passed\n";
}
