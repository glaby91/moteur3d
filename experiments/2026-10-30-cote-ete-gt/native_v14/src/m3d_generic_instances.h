#pragma once
#include "../m3d_engine.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <vector>

namespace m3d {
// Backend-neutral submission plan. Geometry stays in the scene for ray queries.
struct GenericInstances {
    struct Batch { uint32_t firstVertex=0,vertexCount=0,firstInstance=0,instanceCount=0; };
    struct Bounds { V mn{},mx{}; };
    std::vector<Batch> batches;
    std::vector<InstanceTransform> transforms;
    std::vector<Bounds> bounds;
    uint64_t revision=0;
    void clear(){batches.clear();transforms.clear();bounds.clear();revision=0;}
    bool prepare(const Scene& scene,std::vector<uint8_t>& skip){
        clear();
        const char* opt=std::getenv("CSE_WARP_GENERIC_INSTANCING");
        if((opt&&std::strcmp(opt,"0")==0)||scene.sourceMeshBatches.empty())return false;
        uint64_t vertices=0,instances=0;
        for(const auto& batch:scene.sourceMeshBatches){
            if(batch.prototype.empty()||batch.instances.size()<2)return false;
            vertices+=uint64_t(batch.prototype.size())*3;instances+=batch.instances.size();
            if(vertices>12000000u||instances>std::numeric_limits<uint32_t>::max()/sizeof(InstanceTransform))return false;
            for(const auto& inst:batch.instances){
                if(!inst.triangleCount||uint64_t(inst.firstTriangle)+inst.triangleCount>scene.obj.size()||
                   inst.triangleCount!=batch.prototype.size())return false;
            }
        }
        if(skip.empty())skip.assign(scene.obj.size(),0);
        for(const auto& batch:scene.sourceMeshBatches)
            for(const auto& inst:batch.instances)
                for(uint32_t j=0;j<inst.triangleCount;++j)
                    if(skip[inst.firstTriangle+j])return false;
        uint32_t firstVertex=0;
        for(const auto& source:scene.sourceMeshBatches){
            Batch b{firstVertex,uint32_t(source.prototype.size()*3),uint32_t(transforms.size()),uint32_t(source.instances.size())};
            batches.push_back(b);firstVertex+=b.vertexCount;
            for(const auto& inst:source.instances){
                transforms.push_back(inst.transform);bounds.push_back({inst.mn,inst.mx});
                std::fill_n(skip.begin()+inst.firstTriangle,inst.triangleCount,uint8_t(1));
            }
        }
        revision=scene.gpuGeometryRevision;
        return true;
    }
    // Validate the entire change set before modifying GPU or CPU storage.
    template<class Upload>
    bool update(const Scene& scene,Upload upload){
        if(batches.empty()||batches.size()!=scene.sourceMeshBatches.size()||
           scene.gpuGeometryRevision<=revision)return false;
        std::unordered_set<uint32_t> changed;
        size_t slot=0;
        for(size_t b=0;b<batches.size();++b){
            const auto& src=scene.sourceMeshBatches[b];
            if(src.instances.size()!=batches[b].instanceCount||
               src.prototype.size()*3!=batches[b].vertexCount)return false;
            for(const auto& inst:src.instances){
                if(slot>=transforms.size())return false;
                if(inst.transformRevision>revision)changed.insert(inst.firstTriangle);
                ++slot;
            }
        }
        if(slot!=transforms.size())return false;
        for(const auto& obj:scene.sourceObjects)
            if(obj.transformRevision>revision && !changed.count(obj.firstTriangle))return false;
        if(changed.empty())return false;
        slot=0;
        for(const auto& batch:scene.sourceMeshBatches)for(const auto& inst:batch.instances){
            if(inst.transformRevision>revision){
                transforms[slot]=inst.transform;bounds[slot]={inst.mn,inst.mx};
                upload(uint32_t(slot),inst.transform);
            }
            ++slot;
        }
        revision=scene.gpuGeometryRevision;
        return true;
    }
    template<class Visible,class Draw>
    void draw(Visible visible,Draw submit)const{
        for(const auto& batch:batches){
            uint32_t start=0,count=0;
            const auto flush=[&]{if(count){submit(batch.firstVertex,batch.vertexCount,start,count);count=0;}};
            for(uint32_t j=0;j<batch.instanceCount;++j){
                const uint32_t i=batch.firstInstance+j;
                if(!visible(bounds[i].mn,bounds[i].mx)){flush();continue;}
                if(!count)start=i;
                ++count;
            }
            flush();
        }
    }
};
}
