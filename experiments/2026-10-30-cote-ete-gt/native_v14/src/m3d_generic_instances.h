#pragma once
#include "../m3d_engine.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace m3d {
// Backend-neutral submission plan. Geometry stays in the scene for ray queries.
struct GenericInstances {
    struct Batch { uint32_t firstVertex=0,vertexCount=0,firstInstance=0,instanceCount=0; };
    struct Bounds { V mn{},mx{}; };
    std::vector<Batch> batches;
    std::vector<InstanceTransform> transforms;
    std::vector<Bounds> bounds;
    std::vector<size_t> sourceBatches;
    std::vector<uint32_t> receiverIds;
    std::vector<uint32_t> instanceFirst;
    std::vector<std::pair<uint32_t,uint32_t>> rangesByFirst;
    bool optical=false;
    uint64_t revision=0,parameterRevision=0;
    const uint32_t* receiverData=nullptr;
    size_t receiverCount=0;
    void clear(){batches.clear();transforms.clear();bounds.clear();sourceBatches.clear();receiverIds.clear();instanceFirst.clear();rangesByFirst.clear();optical=false;revision=parameterRevision=0;receiverData=nullptr;receiverCount=0;}
    bool covers(const SourceObject& object) const {
        const auto it=std::lower_bound(rangesByFirst.begin(),rangesByFirst.end(),object.firstTriangle,
            [](const auto& range,uint32_t first){return range.first<first;});
        return it!=rangesByFirst.end()&&it->first==object.firstTriangle&&it->second==object.triangleCount;
    }
    bool prepare(const Scene& scene,std::vector<uint8_t>& skip,bool withOptics=false){
        clear();
        const char* opt=std::getenv("CSE_WARP_GENERIC_INSTANCING");
        if((opt&&std::strcmp(opt,"0")==0)||scene.sourceMeshBatches.empty())return false;
        if(withOptics && !scene.escargotReceiverIds.empty() &&
           scene.escargotReceiverIds.size()!=scene.obj.size())return false;
        uint64_t vertices=0,instances=0;
        std::vector<uint8_t> occupied=skip;
        if(occupied.empty())occupied.assign(scene.obj.size(),0);
        // Optical draws may share a prototype only when each instance has
        // one receiver ID. Ineligible batches retain their exact world mesh.
        for(size_t bi=0;bi<scene.sourceMeshBatches.size();++bi){
            const auto& batch=scene.sourceMeshBatches[bi];
            bool valid=!batch.prototype.empty()&&!batch.instances.empty()&&
                batch.prototype.size()<=(12000000u-vertices)/3u &&
                batch.instances.size()<=std::numeric_limits<uint32_t>::max()/sizeof(InstanceTransform)-instances;
            std::vector<std::pair<size_t,size_t>> ranges;
            for(const auto& inst:batch.instances){
                if(!valid)break;
                valid=inst.triangleCount && uint64_t(inst.firstTriangle)+inst.triangleCount<=scene.obj.size() &&
                    inst.triangleCount==batch.prototype.size();
                if(!valid)break;
                ranges.emplace_back(inst.firstTriangle,size_t(inst.firstTriangle)+inst.triangleCount);
                const uint32_t receiver=withOptics&&!scene.escargotReceiverIds.empty()
                    ?scene.escargotReceiverIds[inst.firstTriangle]:0u;
                for(uint32_t j=0;j<inst.triangleCount;++j){
                    const size_t k=size_t(inst.firstTriangle)+j;
                    if(occupied[k] || (withOptics&&!scene.escargotReceiverIds.empty() &&
                                       scene.escargotReceiverIds[k]!=receiver)){valid=false;break;}
                }
            }
            if(valid){
                std::sort(ranges.begin(),ranges.end());
                for(size_t i=1;i<ranges.size();++i)
                    if(ranges[i-1].second>ranges[i].first){valid=false;break;}
            }
            if(!valid){if(withOptics)continue;clear();return false;}
            for(const auto& inst:batch.instances)
                std::fill_n(occupied.begin()+inst.firstTriangle,inst.triangleCount,uint8_t(1));
            sourceBatches.push_back(bi);
            vertices+=uint64_t(batch.prototype.size())*3;instances+=batch.instances.size();
        }
        if(sourceBatches.empty())return false;
        if(skip.empty())skip.assign(scene.obj.size(),0);
        uint32_t firstVertex=0;
        for(const auto bi:sourceBatches){
            const auto& source=scene.sourceMeshBatches[bi];
            Batch b{firstVertex,uint32_t(source.prototype.size()*3),uint32_t(transforms.size()),uint32_t(source.instances.size())};
            batches.push_back(b);firstVertex+=b.vertexCount;
            for(const auto& inst:source.instances){
                transforms.push_back(inst.transform);bounds.push_back({inst.mn,inst.mx});
                instanceFirst.push_back(inst.firstTriangle);
                rangesByFirst.emplace_back(inst.firstTriangle,inst.triangleCount);
                receiverIds.push_back(withOptics&&!scene.escargotReceiverIds.empty()
                    ?scene.escargotReceiverIds[inst.firstTriangle]:0u);
                std::fill_n(skip.begin()+inst.firstTriangle,inst.triangleCount,uint8_t(1));
            }
        }
        std::sort(rangesByFirst.begin(),rangesByFirst.end());
        optical=withOptics;
        revision=scene.gpuGeometryRevision;parameterRevision=scene.gpuParametersRevision;
        receiverData=scene.escargotReceiverIds.data();receiverCount=scene.escargotReceiverIds.size();
        return true;
    }
    // Partial updates are used only after the caller validates the other
    // streams. Optical receiver IDs must remain unchanged.
    bool canUpdate(const Scene& scene,bool partial=false) const {
        if(optical&&!partial)return false;
        if(batches.empty()||batches.size()!=sourceBatches.size()||
           scene.gpuGeometryRevision<=revision)return false;
        if(optical&&!scene.escargotReceiverIds.empty()&&scene.escargotReceiverIds.size()!=scene.obj.size())return false;
        if(optical&&(receiverData!=scene.escargotReceiverIds.data()||receiverCount!=scene.escargotReceiverIds.size()))return false;
        size_t slot=0;bool changed=false;
        for(size_t b=0;b<batches.size();++b){
            if(sourceBatches[b]>=scene.sourceMeshBatches.size())return false;
            const auto& src=scene.sourceMeshBatches[sourceBatches[b]];
            if(src.instances.size()!=batches[b].instanceCount||
               src.prototype.size()*3!=batches[b].vertexCount)return false;
            for(const auto& inst:src.instances){
                if(slot>=transforms.size()||slot>=instanceFirst.size()||instanceFirst[slot]!=inst.firstTriangle||
                   uint64_t(inst.triangleCount)*3!=batches[b].vertexCount)return false;
                if(optical&&(inst.transformRevision>revision||parameterRevision!=scene.gpuParametersRevision)){
                    if(slot>=receiverIds.size()||uint64_t(inst.firstTriangle)+inst.triangleCount>scene.obj.size())return false;
                    for(uint32_t j=0;j<inst.triangleCount;++j){
                        const uint32_t id=scene.escargotReceiverIds.empty()?0u:scene.escargotReceiverIds[inst.firstTriangle+j];
                        if(id!=receiverIds[slot])return false;
                    }
                }
                changed|=inst.transformRevision>revision;
                ++slot;
            }
        }
        if(slot!=transforms.size())return false;
        if(!partial){
            if(!changed)return false;
            for(const auto& obj:scene.sourceObjects)
                if(obj.transformRevision>revision&&!covers(obj))return false;
        }
        return true;
    }
    template<class Upload>
    bool update(const Scene& scene,Upload upload,bool partial=false){
        if(!canUpdate(scene,partial))return false;
        size_t slot=0;
        for(const auto bi:sourceBatches)for(const auto& inst:scene.sourceMeshBatches[bi].instances){
            if(inst.transformRevision>revision){
                transforms[slot]=inst.transform;bounds[slot]={inst.mn,inst.mx};
                upload(uint32_t(slot),inst.transform);
            }
            ++slot;
        }
        revision=scene.gpuGeometryRevision;parameterRevision=scene.gpuParametersRevision;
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
