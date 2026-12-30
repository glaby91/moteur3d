#include "../../engine/scene/scene_rotation_script.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cmath>

using namespace cse::warp::scene;
int main() {
    RotationTrack track;
    Transform rest;
    rest.translation={2.,3.,4.};
    rest.rotation={0.,std::sin(rotationPi/4.),0.,std::cos(rotationPi/4.)};
    assert(!initializeRotationTrack(track,"x",rest,{0,0,0},.2,10.,0.));
    assert(!initializeRotationTrack(track,"x",rest,{0,1,0},.2,0.,0.));
    assert(!initializeRotationTrack(track,"x",rest,{0,1,0},4.,10.,0.));
    assert(initializeRotationTrack(track,"leaf",rest,{0,0,2},.2,10.,0.));
    assert(advanceRotationTrack(track,2.5));
    assert(std::abs(track.angle-.2)<1.e-12);
    assert(track.pose.translation.x==2. && track.pose.translation.y==3.);
    assert(std::abs(track.pose.rotation.z)>0.);
    track.playing=false;
    assert(!advanceRotationTrack(track,1.) && track.elapsed==2.5);
    track.playing=true;
    assert(advanceRotationTrack(track,7.5));
    assert(std::abs(track.angle)<1.e-12);
    assert(initializeRotationTrack(track,"other",rest,{1,0,0},.3,1.,1.4));
    for(int i=0;i<10000;++i) {
        advanceRotationTrack(track,.017);
        assert(std::abs(track.angle)<=.3+1.e-12);
        assert(validTransform(track.pose));
    }
    const double elapsed=track.elapsed;
    assert(!advanceRotationTrack(track,-1.) && track.elapsed==elapsed);
}
