#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_generic_instances.h"
#include <cassert>
#include <cstdlib>

int main(){
    using namespace m3d;
    Scene scene;
    scene.gpuGeometryRevision=1;
    scene.obj.resize(4);
    SourceMeshBatch batch;
    batch.prototype.resize(2);
    for(uint32_t i=0;i<2;++i){
        SourceMeshInstance instance;
        instance.firstTriangle=i*2;instance.triangleCount=2;
        instance.mn={float(i),0,0};instance.mx={float(i+1),1,1};
        batch.instances.push_back(instance);
        SourceObject obj;obj.firstTriangle=i*2;obj.triangleCount=2;
        scene.sourceObjects.push_back(obj);
    }
    scene.sourceMeshBatches.push_back(batch);
    GenericInstances plan;
    std::vector<uint8_t> skip;
    if(!plan.prepare(scene,skip)||skip.size()!=4||plan.batches.size()!=1)return 1;
    uint32_t draws=0,instances=0;
    plan.draw([](V,V){return true;},[&](uint32_t first,uint32_t vertices,uint32_t start,uint32_t count){
        if(first!=0||vertices!=6||start!=0)std::abort();
        ++draws;instances+=count;
    });
    if(draws!=1||instances!=2)return 2;
    scene.gpuGeometryRevision=2;
    scene.sourceObjects[1].transformRevision=2;
    scene.sourceMeshBatches[0].instances[1].transformRevision=2;
    scene.sourceMeshBatches[0].instances[1].transform.world[0][3]=7;
    uint32_t uploads=0;
    if(!plan.update(scene,[&](uint32_t slot,const InstanceTransform& t){
        if(slot!=1||t.world[0][3]!=7)std::abort();
        ++uploads;
    })||uploads!=1)return 3;
    scene.gpuGeometryRevision=3;
    SourceObject other;other.firstTriangle=9;other.transformRevision=3;
    scene.sourceObjects.push_back(other);
    if(plan.update(scene,[&](uint32_t,const InstanceTransform&){std::abort();}))return 4;
    return 0;
}
