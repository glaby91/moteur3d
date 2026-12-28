#include "../../engine/scene/object_visibility.h"

int main() {
    using namespace cse::warp::scene;
    Bounds3 box; box.include(Vec3{-.5,-.5,.1}); box.include(Vec3{.5,.5,.9});
    Matrix4 clip;
    if(!cameraMaySee(box,clip))return 1;
    Matrix4 move; move.values[12]=3;
    auto outside=transformBounds(box,move);
    if(cameraMaySee(outside,clip))return 2;
    move.values[12]=1.25;
    if(!cameraMaySee(transformBounds(box,move),clip))return 3;
    move.values[0]=-1; move.values[4]=2; move.values[12]=0;
    auto sheared=transformBounds(box,move);
    if(!sheared.valid || sheared.minimum.x!=-1.5 || sheared.maximum.x!=1.5)return 4;
    Bounds3 unknown; unknown.uncertain=true;
    if(!cameraMaySee(unknown,clip))return 5;
    return 0;
}
