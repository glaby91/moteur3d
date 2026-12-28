#include "../nru/nru_render.h"
#include <array>
#include <cstdint>
#include <iostream>

using namespace cse::warp::nru;
int main() {
    Bank bank;
    Master master; master.count=1; bank.masters.push_back(master);
    Point p{}; p.position[2]=-2; p.normal[2]=1;
    p.base[0]=1; p.roughness=1; p.radius=.7f; bank.points.push_back(p);
    Instance item; item.meshFromMaster={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const std::array<float,16> identity=item.meshFromMaster;
    if(!setTransform(item,identity.data())) return 1;
    auto singular=identity;singular[0]=0;
    if(setTransform(item,singular.data())) return 2;
    CseWarpFrameV1 frame{};frame.camera.target[2]=-1;frame.camera.up[1]=1;
    frame.camera.field_of_view_radians=1;frame.camera.near_plane=.1f;frame.camera.far_plane=100;
    frame.exposure=1;frame.lighting.ambient_color[0]=1;frame.lighting.ambient_intensity=1;
    uint8_t pixels[3*3*4]{};
    CseWarpOutputV1 out{};out.width=3;out.height=3;out.pixel_format=CSE_WARP_PIXEL_RGBA8;
    out.row_stride_bytes=12;out.pixels=pixels;
    CseWarpFrameResultV1 result{};
    if(compose(bank,{item},frame,out,result)!=CSE_WARP_BACKEND_OK ||
       pixels[16]==0 || pixels[17]!=0 || pixels[19]!=255 || result.draw_calls!=1) return 3;
    frame.is_cancelled=[](void*,uint64_t)->uint32_t{return 1;};
    if(compose(bank,{item},frame,out,result)!=CSE_WARP_BACKEND_CANCELLED) return 4;
    std::cout << "NRU reference checks passed\n";
}
