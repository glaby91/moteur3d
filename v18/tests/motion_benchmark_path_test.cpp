#include "../app/motion_benchmark_path.h"
#include <cmath>
#include <iostream>

using namespace cse::warp;
using namespace cse::warp::viewer::motion;
#define CHECK(x) do { if(!(x)) { std::cerr << "Failed at " << __LINE__ << "\n"; return 1; } } while(false)
int main() {
    render::CameraView a,b;
    a.position={0,0,0}; a.target={0,0,-2};
    b.position={10,0,0}; b.target={10,0,3};
    CHECK(valid(a,b));
    CHECK(std::abs(phase(0,60))<1.e-9 && std::abs(phase(30,60)-1)<1.e-9);
    CHECK(std::abs(phase(60,60))<1.e-9 && std::abs(phase(15,60)-phase(45,60))<1.e-9);
    const auto middle=cameraAt(a,b,.5);
    CHECK(std::abs(middle.position.x-5)<1.e-9);
    CHECK(std::abs(length(sub(middle.target,middle.position))-2.5)<1.e-9);
    CHECK(std::abs(dot(unit(sub(middle.target,middle.position)),middle.up))<1.e-9);
    CHECK(std::abs(cameraAt(a,b,1).target.z-3)<1.e-9);
    const auto wide=horizontal(a,2.);
    CHECK(wide.fieldOfViewAxis==render::FieldOfViewAxis::Horizontal);
    CHECK(wide.fieldOfViewDegrees>a.fieldOfViewDegrees);
    b.fieldOfViewAxis=render::FieldOfViewAxis::Horizontal;
    CHECK(!valid(a,b));
    b.fieldOfViewAxis=a.fieldOfViewAxis; b.target=b.position;
    CHECK(!valid(a,b));
    CHECK(tickAt(1.5)==90 && tickAt(-1)==0);
    const auto batch=ticks(10,250,120);
    CHECK(batch.first==130 && batch.end==250 && batch.dropped==120);
    const auto slow=ticks(0,tickAt(8));
    CHECK(slow.first==0 && slow.end==480 && slow.dropped==0);
    const auto stall=ticks(0,1800);
    CHECK(stall.first==600 && stall.end==1800 && stall.dropped==600);
    const auto backward=ticks(12,2);
    CHECK(backward.first==12 && backward.end==12 && backward.dropped==0);
}
