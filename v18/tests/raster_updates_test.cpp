#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_raster_updates.h"
#include <cstdint>

int main() {
    using namespace m3d;
    Scene scene;
    scene.obj.resize(4);
    for(auto& obj:scene.obj)obj.kind=Kind::Triangle;
    scene.sourceObjects.resize(2);
    scene.sourceObjects[0].firstTriangle=0;scene.sourceObjects[0].triangleCount=2;
    scene.sourceObjects[0].transformRevision=2;
    scene.sourceObjects[1].firstTriangle=2;scene.sourceObjects[1].triangleCount=2;
    scene.sourceObjects[1].transformRevision=2;
    scene.gpuMovedObjectIndices={0};
    scene.gpuObjectTransformsOnly=true;scene.gpuGeometryRevision=2;
    RasterUpdates map;map.reset(scene,true);
    map.record(0,0,0,3,0); // opaque
    map.record(1,3,0,3,1); // transparent
    map.record(2,3,1,6,1);
    // Source 3 is instanced or otherwise absent from the vertex stream.
    if(!map.canUpdate(scene,1,6,1) || map.canUpdate(scene,2,6,1) ||
       map.canUpdate(scene,1,2,1) || map.canUpdate(scene,1,6,0))return 1;
    unsigned count=0;
    map.visitChanged(scene,1,[&](const SourceObject& obj){count+=obj.triangleCount;});
    if(count!=2 || RasterUpdates::transparent(map.slot(0)) ||
       !RasterUpdates::transparent(map.slot(1)) || RasterUpdates::offset(map.slot(2))!=3)return 2;
    scene.gpuMovedObjectIndices.push_back(1);
    if(map.canUpdate(scene,1,6,1))return 3;
    // The second object uses an independently validated instance stream.
    const auto covered=[](const SourceObject& obj){return obj.firstTriangle==2&&obj.triangleCount==2;};
    if(!map.canUpdate(scene,1,6,1,covered))return 7;
    scene.sourceObjects[1].triangleCount=3;
    if(map.canUpdate(scene,1,6,1,covered))return 8;
    scene.sourceObjects[1].triangleCount=2;
    scene.gpuMovedObjectIndices.pop_back();
    scene.obj[0].kind=Kind::Box;
    if(map.canUpdate(scene,1,6,1))return 4;
    scene.obj[0].kind=Kind::Triangle;scene.gpuObjectTransformsOnly=false;
    if(map.canUpdate(scene,1,6,1))return 5;
    map.reset(scene,false);
    return map.active()?6:0;
}
