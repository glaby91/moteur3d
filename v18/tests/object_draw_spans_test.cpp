#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_object_draw_spans.h"
#include <iostream>

int main() {
    using namespace m3d;
    Scene scene;
    scene.obj.resize(5);
    scene.sourceObjects={
        {7,0,2,{},{},{-1,-1,-1},{1,1,1}},
        {7,2,1,{},{},{-1,-1,-1},{1,1,1}},
        {8,3,2,{},{},{2,2,2},{3,3,3}}
    };
    ObjectDrawSpans draws(scene,true);
    draws.before(0,0);draws.before(1,3);draws.before(2,6);
    draws.before(3,9);draws.before(4,9); // third item is transparent or instanced
    const auto spans=draws.finish(9);
    if(spans.size()!=1 || spans[0].first!=0 || spans[0].count!=9 ||
       spans[0].mn.x!=-1 || spans[0].mx.x!=1) {
        std::cerr<<"Object spans did not merge or excluded instances incorrectly\n";return 1;
    }
    scene.sourceObjects[1].firstTriangle=3;
    ObjectDrawSpans invalid(scene,true);
    invalid.before(0,0);invalid.before(3,9);
    if(!invalid.finish(15).empty())return 2;
    ObjectDrawSpans disabled(scene,false);
    disabled.before(0,0);
    if(!disabled.finish(15).empty())return 3;
    return 0;
}
