#pragma once
#include "m3d_lumatrace2_shared_edges.h"
#include "m3d_lumatrace2_limits.h"
namespace m3d::lumatrace2 {
// Passive level-1 receivers reference existing incident-radiance slots.
// No extra sample, token, work item, shader binding, or geometric primitive.
constexpr uint32_t maxIncidentReceivers=32768u;
struct IncidentLink {
    uint32_t id=0;
    std::array<uint32_t,3> slots{{missingSlot,missingSlot,missingSlot}};
};
struct IncidentReceiver {
    uint32_t id=0;
    RasterState state{{missingSlot,missingSlot,missingSlot,0u}};
};
inline bool incidentReceiverEligible(const Scene& scene,size_t i){
    const uint8_t value=i<scene.lumaTraceSamples.size()?scene.lumaTraceSamples[i]:255;
    // Preserve explicit author opt-out, and only attach implicit area-level 1.
    if(value==1||(value>4&&value!=255))return false;
    const auto& o=scene.obj[i];
    return o.kind==Kind::Triangle&&safePosition(o.a)&&safePosition(o.b)&&safePosition(o.c)&&
        safeNormalValue(o.n0)&&safeNormalValue(o.n1)&&safeNormalValue(o.n2)&&p4AreaBand(o)==0;
}
inline std::vector<IncidentReceiver> collectIncidentReceivers(
        const Scene& scene,const LumaTraceCpuScene& cpu,
        const std::vector<uint32_t>& map,const std::vector<RasterState>& states,
        size_t slotCount,uint32_t receiverLimit){
    if(!receiverLimit||map.size()!=cpu.triangleCount)return {};
    std::vector<GlobalEdge> edges;
    edges.reserve(size_t(cpu.triangleCount)*3u);
    for(size_t i=0;i<scene.obj.size();++i){
        if(cpu.objectToTriangle[i]==missingSlot)continue;
        const auto& o=scene.obj[i];
        if(o.kind!=Kind::Triangle||!finitePosition(o.a)||!finitePosition(o.b)||!finitePosition(o.c))continue;
        for(unsigned k=0;k<3;++k){
            const V a=cornerPosition(o,k),b=cornerPosition(o,(k+1)%3);
            if(!equalV(a,b))edges.push_back({edgeHash(a,b),i,uint8_t(k)});
        }
    }
    std::sort(edges.begin(),edges.end(),[](const GlobalEdge& a,const GlobalEdge& b){
        if(a.hash!=b.hash)return a.hash<b.hash;
        if(a.objectIndex!=b.objectIndex)return a.objectIndex<b.objectIndex;
        return a.corner<b.corner;
    });
    std::vector<IncidentLink> links;
    const size_t linkLimit=size_t(receiverLimit)*3u;
    links.reserve(linkLimit);
    for(size_t i=0;i<edges.size();){
        size_t j=i+1;while(j<edges.size()&&edges[j].hash==edges[i].hash)++j;
        if(j-i==2){
            const auto& a=edges[i];const auto& b=edges[i+1];
            const uint32_t ma=map[cpu.objectToTriangle[a.objectIndex]],mb=map[cpu.objectToTriangle[b.objectIndex]];
            if((ma!=0)!=(mb!=0)&&a.objectIndex!=b.objectIndex){
                const auto& donor=ma?a:b;const auto& receiver=ma?b:a;
                const uint32_t dm=ma?ma:mb;
                if(dm<=states.size()&&incidentReceiverEligible(scene,receiver.objectIndex)&&
                   compatibleEdge(scene.obj[donor.objectIndex],donor.corner,scene.obj[receiver.objectIndex],receiver.corner)){
                    const uint32_t s0=states[dm-1].slots[donor.corner],s1=states[dm-1].slots[(donor.corner+1u)%3u];
                    if(s0<slotCount&&s1<slotCount&&s0!=s1){
                        if(links.size()>=linkLimit)return {}; // no arbitrary partial coverage
                        IncidentLink link;link.id=cpu.objectToTriangle[receiver.objectIndex];
                        link.slots[receiver.corner]=s1;link.slots[(receiver.corner+1u)%3u]=s0;
                        links.push_back(link);
                    }
                }
            }
        }
        i=j;
    }
    std::sort(links.begin(),links.end(),[](const IncidentLink& a,const IncidentLink& b){return a.id<b.id;});
    std::vector<IncidentReceiver> out;out.reserve(std::min<size_t>(receiverLimit,links.size()));
    for(size_t i=0;i<links.size();){
        IncidentReceiver receiver;receiver.id=links[i].id;size_t j=i;bool conflict=false;
        while(j<links.size()&&links[j].id==receiver.id){
            for(unsigned k=0;k<3;++k){
                const uint32_t s=links[j].slots[k];if(s==missingSlot)continue;
                auto& dst=receiver.state.slots[k];
                if(dst!=missingSlot&&dst!=s)conflict=true;
                else dst=s;
            }
            ++j;
        }
        if(!conflict){
            if(out.size()>=receiverLimit)return {};
            out.push_back(receiver);
        }
        i=j;
    }
    return out;
}
} // namespace m3d::lumatrace2
