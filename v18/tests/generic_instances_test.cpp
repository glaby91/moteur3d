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
    // A regular raster object can move in the same frame as an instance.
    scene.sourceObjects[0].transformRevision=3;
    scene.sourceMeshBatches[0].instances[0].transformRevision=3;
    unsigned mixedUploads=0;
    if(!plan.covers(scene.sourceObjects[0])||plan.covers(other)||
       !plan.update(scene,[&](uint32_t slot,const InstanceTransform&){
           if(slot!=0)std::abort();
           ++mixedUploads;
       },true)||mixedUploads!=1)return 11;
    // A unique moving mesh uses the same transform-only submission path.
    Scene single;
    single.gpuGeometryRevision=1;
    single.obj.resize(1);
    SourceMeshBatch unique;unique.prototype.resize(1);
    SourceMeshInstance instance;instance.firstTriangle=0;instance.triangleCount=1;
    unique.instances.push_back(instance);
    single.sourceMeshBatches.push_back(unique);
    SourceObject source;source.firstTriangle=0;source.triangleCount=1;
    single.sourceObjects.push_back(source);
    GenericInstances uniquePlan;
    std::vector<uint8_t> uniqueSkip;
    if(!uniquePlan.prepare(single,uniqueSkip)||uniqueSkip.size()!=1||!uniqueSkip[0])return 5;
    single.gpuGeometryRevision=2;
    single.sourceObjects[0].transformRevision=2;
    single.sourceMeshBatches[0].instances[0].transformRevision=2;
    unsigned uniqueUploads=0;
    if(!uniquePlan.update(single,[&](uint32_t slot,const InstanceTransform&){
        if(slot!=0)std::abort();
        ++uniqueUploads;
    })||uniqueUploads!=1)return 6;
    // Optical instances carry a receiver per instance, and reject a batch
    // whose triangles cannot share one receiver without changing the image.
    scene.escargotReceiverIds={12,12,24,24};
    GenericInstances optical;
    std::vector<uint8_t> opticalSkip;
    if(!optical.prepare(scene,opticalSkip,true)||!optical.optical||
       optical.receiverIds!=std::vector<uint32_t>{12,24}||
       opticalSkip!=std::vector<uint8_t>{1,1,1,1})return 7;
    if(optical.update(scene,[&](uint32_t,const InstanceTransform&){std::abort();}))return 8;
    scene.gpuGeometryRevision=4;
    scene.sourceMeshBatches[0].instances[0].transformRevision=4;
    unsigned opticalUploads=0;
    if(!optical.update(scene,[&](uint32_t slot,const InstanceTransform&){
        if(slot!=0)std::abort();
        ++opticalUploads;
    },true)||opticalUploads!=1)return 12;
    scene.gpuGeometryRevision=5;scene.gpuParametersRevision=1;
    if(!optical.canUpdate(scene,true))return 13;
    scene.escargotReceiverIds[3]=25;
    if(optical.canUpdate(scene,true))return 15;
    scene.escargotReceiverIds[3]=24;
    scene.gpuParametersRevision=0;
    scene.sourceMeshBatches[0].instances[0].transformRevision=5;
    scene.escargotReceiverIds[1]=13;
    if(optical.canUpdate(scene,true))return 14;
    scene.escargotReceiverIds[1]=12;
    scene.sourceMeshBatches[0].instances[0].firstTriangle=1;
    if(optical.canUpdate(scene,true))return 16;
    scene.sourceMeshBatches[0].instances[0].firstTriangle=0;
    scene.escargotReceiverIds[1]=13;
    std::vector<uint8_t> fallback;
    if(optical.prepare(scene,fallback,true)||!fallback.empty())return 9;
    scene.escargotReceiverIds={12,12,24,24};
    scene.sourceMeshBatches[0].instances[1].firstTriangle=1;
    scene.escargotReceiverIds={12,12,12,24};
    if(optical.prepare(scene,fallback,true)||!fallback.empty())return 10;
    return 0;
}
