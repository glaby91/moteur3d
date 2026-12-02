#include "backend_policy.h"
#include <iostream>
#include <limits>
#include <vector>
#define CHECK(e) do{if(!(e)){std::cerr<<"FAIL line "<<__LINE__<<"\n";return 1;}++checks;}while(false)
int main(){
    using namespace cse::backends;
    unsigned checks=0;uint32_t pixels[16]{};
    for(unsigned i=0;i<1000;++i){
        CseBackendFrame f{};f.struct_size=sizeof(f);f.width=4;f.height=4;f.samples=1;f.target[2]=1;f.fov=55;f.render_hour=12;f.shadow_hour=12;
        CseBackendOutput o{};o.struct_size=sizeof(o);o.pixels=pixels;o.pixel_capacity=16;
        CHECK(validName("cpu"));CHECK(validName("d3d11_compute"));CHECK(!validName("../cpu"));CHECK(!validName("CPU"));
        CHECK(validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));
        f.flags=CSE_BACKEND_FRAME_GI;CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));CHECK(validFrame(f,o,CSE_BACKEND_CAP_PREVIEW|CSE_BACKEND_CAP_CPU_GI));
        f.flags=CSE_BACKEND_FRAME_EDGE_AA;CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));CHECK(validFrame(f,o,CSE_BACKEND_CAP_PREVIEW|CSE_BACKEND_CAP_EDGE_AA));
        f.flags=CSE_BACKEND_FRAME_DENOISE;CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));CHECK(validFrame(f,o,CSE_BACKEND_CAP_PREVIEW|CSE_BACKEND_CAP_DENOISE));
        f.flags=UINT32_C(128);CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));
        f.flags=0;f.width=UINT32_MAX;CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));f.width=4;
        f.fov=std::numeric_limits<float>::quiet_NaN();CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));f.fov=55;
        o.pixel_capacity=15;CHECK(!validFrame(f,o,CSE_BACKEND_CAP_PREVIEW));o.pixel_capacity=16;
        o.pixels_written=15;CHECK(!validResult(f,o,pixels,16));o.pixels_written=16;CHECK(validResult(f,o,pixels,16));
        const std::string_view payload="CSE_SCENE_PATH_V1\n/test/scene.json";
        CHECK(validPayload(reinterpret_cast<const uint8_t*>(payload.data()),payload.size()));
        CHECK(!validPayload(reinterpret_cast<const uint8_t*>(payload.data()),payload.size()+1));
        CHECK(!validPayload(nullptr,100));
    }
    std::cout<<checks<<" checks passed\n";
}
