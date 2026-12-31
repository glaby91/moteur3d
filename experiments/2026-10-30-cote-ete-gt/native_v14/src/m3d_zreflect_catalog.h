#pragma once
// Optical catalogue for offline diagnostics and the runtime renderer.
#include "m3d_v16_bridge.h"
#include "m3d_zreflect_geometry.h"
#include "m3d_zreflect_index.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <set>
namespace m3d::zreflect {
inline QJsonArray vec(V v){return {v.x,v.y,v.z};}
inline Permission permission(const QJsonValue& value){
    if(value.isUndefined())return Permission::Unspecified;
    const auto s=value.toString();
    if(s=="enabled")return Permission::Enabled;
    if(s=="disabled")return Permission::Disabled;
    if(s=="auto")return Permission::Auto;
    return Permission::Invalid;
}
inline Permission resolvePermission(const QJsonObject& object,const QJsonObject& material,const QJsonObject& manifest){
    const auto rule=manifest.value("zReflectAuthorPolicy").toObject().value("materialRules").toObject().value(material.value("id").toString()).toObject();
    for(const auto& o:{object,rule,material,manifest}){
        auto p=permission(o.value("planarReflection"));if(p!=Permission::Unspecified)return p;
    }
    return Permission::Unspecified;
}
inline QString permissionName(Permission p){
    switch(p){case Permission::Disabled:return "disabled";case Permission::Enabled:return "enabled";
        case Permission::Auto:return "auto";case Permission::Invalid:return "invalid";default:return "unspecified";}
}
inline QHash<QString,QJsonObject> authored(const v16::SceneDatabase& db,const QString& kind){
    QHash<QString,QJsonObject> out;
    for(const auto& sector:db.sectors)for(const auto& file:sector.resources.value(kind))
        for(const auto& value:file.data.value(kind).toArray()){
            auto item=value.toObject();out.insert(item.value("id").toString(),item);
        }
    return out;
}
struct Group{Patch patch;std::set<int> objects;bool explicitEnable=false;};
inline void mergePatch(std::map<PlaneKey,std::vector<Group>>& groups,const Scene& scene,
                       const Patch& p,int objectIndex,bool enabled){
    const auto k=key(p.normal,p.offset);
    Group* g=neighboringMatch(groups,k,[&](const Group& item){
        if(item.patch.side!=p.side||dot(item.patch.normal,p.normal)<.999999f)return false;
        // Extraction already proved every member against this exact plane.
        if(item.patch.normal.x==p.normal.x&&item.patch.normal.y==p.normal.y&&
           item.patch.normal.z==p.normal.z&&item.patch.offset==p.offset)
            return !p.triangles.empty()&&samePlane(item.patch,scene.obj[p.triangles.front()],p.normal);
        for(auto id:p.triangles)if(!samePlane(item.patch,scene.obj[id],p.normal))return false;
        return true;
    });
    if(!g){auto& bucket=groups[k];bucket.emplace_back();g=&bucket.back();g->patch.normal=p.normal;g->patch.offset=p.offset;g->patch.side=p.side;}
    g->patch.bounds.add(p.bounds.lo);g->patch.bounds.add(p.bounds.hi);
    g->patch.area+=p.area;g->patch.triangles.insert(g->patch.triangles.end(),p.triangles.begin(),p.triangles.end());
    g->objects.insert(objectIndex);g->explicitEnable|=enabled;
}

// Keep the extraction per authored draw item. Rigid motion only changes the
// patches of the affected items; grouping is repeated in original item order
// so the result follows the same policy as the full catalogue.
class RuntimeCatalogue {
    struct Entry {
        bool candidate=false,water=false,enabled=false,rigidIneligible=false;
        std::vector<Patch> patches;
    };
    std::vector<Entry> entries_;
    Policy policy_{};
public:
    bool candidate(size_t index) const noexcept {
        return index<entries_.size() && entries_[index].candidate;
    }
    void initialize(const v16::Runtime& rt,const v16::SceneDatabase& db,
                    const QJsonObject& manifest,const Policy& policy={}) {
        policy_=policy;
        const auto instances=authored(db,"instances"),materials=authored(db,"materials");
        const auto& scene=rt.renderScene;
        entries_.assign(rt.objects.size(),{});
        for(size_t i=0;i<rt.objects.size();++i) {
            const auto& object=rt.objects[i];
            const auto src=instances.value(object.id),matSrc=materials.value(object.material);
            const auto perm=resolvePermission(src,matSrc,manifest);
            if(perm==Permission::Disabled||perm==Permission::Invalid)continue;
            const int first=object.firstTriangle,count=object.triangleCount;
            if(first<0||count<=0||size_t(first)>scene.obj.size()||
               size_t(count)>scene.obj.size()-size_t(first))continue;
            const auto id=scene.obj[size_t(first)].mat;
            if(id>=scene.mat.size())continue;
            const auto& mat=scene.mat[id];
            const bool water=mat.waterSurface||(!mat.surfaceAuthored&&mat.name=="cse_pool_water");
            const double rough=matSrc.value("roughness").toDouble(.72);
            const bool mirror=matSrc.value("opticalMirror").toBool(false);
            const bool smoothMetal=std::isfinite(rough)&&rough>=0&&rough<=.35&&mat.metallic>=.50f;
            if((!water&&!mirror&&!smoothMetal&&mat.transmissionPercent==0)||
               !(water||mirror||smoothMetal||perm==Permission::Auto||perm==Permission::Enabled))continue;
            if(!opticalEligible(water,mirror,double(mat.transmissionPercent)/100.,
                                mat.metallic,rough,perm,policy_)&&!(water||smoothMetal))continue;
            auto& entry=entries_[i];
            entry.candidate=true;entry.water=water;entry.enabled=perm==Permission::Enabled;
            entry.patches=extractSlab(scene,first,count,water,entry.enabled,policy_);
            // A rigid transform cannot turn a curved object into a slab.
            // Water may become horizontal later, so test its shape separately.
            entry.rigidIneligible=entry.patches.empty()&&(!water||
                extractSlab(scene,first,count,false,entry.enabled,policy_).empty());
        }
    }
    bool update(const v16::Runtime& rt,const std::vector<size_t>& changed,
                std::vector<OpticalPlane>& planes,bool* planesChanged=nullptr,bool rigid=true) {
        if(entries_.size()!=rt.objects.size())return false;
        for(size_t i:changed)if(i>=entries_.size())return false;
        const auto& scene=rt.renderScene;
        bool affected=false;
        for(size_t i:changed) {
            auto& entry=entries_[i];
            if(!entry.candidate)continue;
            if(rigid&&entry.rigidIneligible)continue;
            const auto& object=rt.objects[i];
            affected|=!entry.patches.empty();
            entry.patches=extractSlab(scene,object.firstTriangle,object.triangleCount,
                                     entry.water,entry.enabled,policy_);
            if(!rigid)entry.rigidIneligible=entry.patches.empty()&&(!entry.water||
                extractSlab(scene,object.firstTriangle,object.triangleCount,false,entry.enabled,policy_).empty());
            affected|=!entry.patches.empty();
        }
        if(planesChanged) {
            *planesChanged=affected;
            if(!affected)return true;
        }
        std::map<PlaneKey,std::vector<Group>> groups;
        for(size_t i=0;i<entries_.size();++i)
            for(const auto& patch:entries_[i].patches)
                mergePatch(groups,scene,patch,int(i),entries_[i].enabled);
        std::vector<OpticalPlane> result;
        for(const auto& bucket:groups)for(const auto& group:bucket.second) {
            const auto& p=group.patch;
            result.push_back({p.normal,p.bounds.lo,p.bounds.hi,p.offset,p.area,p.side,
                              group.explicitEnable,p.triangles});
        }
        planes.swap(result);
        return true;
    }
};

inline QJsonObject catalogue(const v16::Runtime& rt,const v16::SceneDatabase& db,
                            const QJsonObject& manifest,const Policy& policy={},std::vector<OpticalPlane>* runtimePlanes=nullptr){
    if(runtimePlanes) {
        RuntimeCatalogue cache;
        cache.initialize(rt,db,manifest,policy);
        cache.update(rt,{},*runtimePlanes);
        return {};
    }
    const auto instances=authored(db,"instances"),materials=authored(db,"materials");
    const auto& scene=rt.renderScene;QJsonArray objects,planes,lights,diagnostics,cameras;
    std::map<PlaneKey,std::vector<Group>> groups;int optical=0,rejectedGeometry=0,refused=0;
    for(const auto& object:rt.objects){
        const auto src=instances.value(object.id),matSrc=materials.value(object.material);
        const auto perm=resolvePermission(src,matSrc,manifest);
        if(perm==Permission::Disabled||perm==Permission::Invalid){++refused;continue;}
        int first=object.firstTriangle,count=object.triangleCount;
        if(first<0||count<=0||size_t(first)>scene.obj.size()||size_t(count)>scene.obj.size()-size_t(first))continue;
        const auto id=scene.obj[size_t(first)].mat;if(id>=scene.mat.size())continue;
        const auto& mat=scene.mat[id];
        const bool water=mat.waterSurface||(!mat.surfaceAuthored&&mat.name=="cse_pool_water");
        // Nominal source roughness is not roughnessScale or sampled texture roughness.
        double rough=matSrc.value("roughness").toDouble(.72);
        const bool mirror=matSrc.value("opticalMirror").toBool(false);
        if(!opticalEligible(water,mirror,double(mat.transmissionPercent)/100.,mat.metallic,rough,perm,policy))continue;
        ++optical;
        auto patches=extractSlab(scene,first,count,water,perm==Permission::Enabled,policy);
        if(patches.empty()){
            ++rejectedGeometry;diagnostics.append(QJsonObject{{"objectId",object.id},{"reason","non-planar-or-small"}});
            continue;
        }
        Bounds bounds;for(const auto& patch:patches){bounds.add(patch.bounds.lo);bounds.add(patch.bounds.hi);}
        const int objectIndex=int(objects.size());
        // Unspecified objects remain hypothetical candidates only; production
        // authorization is not granted by this diagnostic.
        objects.append(QJsonObject{{"objectId",object.id},{"zoneHint",object.parent},{"material",object.material},
            {"permission",permissionName(perm)},{"authorized",perm==Permission::Auto||perm==Permission::Enabled||water||mirror},
            {"firstTriangle",first},{"triangleCount",count},{"min",vec(bounds.lo)},{"max",vec(bounds.hi)},
            {"ior",mat.refractiveIndex},{"dielectricF0",dielectricF0(mat.refractiveIndex)},
            {"reflectivityPercent",int(mat.reflectivityPercent)},{"transmissionPercent",int(mat.transmissionPercent)},
            {"metallic",mat.metallic},{"roughnessNominal",rough},{"roughnessScale",mat.roughnessScale},{"waterSurface",water}});
        for(const auto& patch:patches)mergePatch(groups,scene,patch,objectIndex,perm==Permission::Enabled);
    }
    std::vector<const Group*> ordered;
    std::vector<IndexedPlane> descriptors;
    for(const auto& kv:groups)for(const auto& g:kv.second){
        descriptors.push_back({uint32_t(ordered.size()),g.patch.bounds});ordered.push_back(&g);
        const auto& p=g.patch;QJsonArray refs,triangles;for(int i:g.objects)refs.append(i);
        for(auto id:p.triangles)triangles.append(int(id));
        int slot=int(planes.size());planes.append(QJsonObject{{"cameraId",slot},{"bufferId",-1},{"state","DORMANT"},
            {"normal",vec(p.normal)},{"offset",p.offset},{"side",p.side},{"min",vec(p.bounds.lo)},{"max",vec(p.bounds.hi)},
            {"area",p.area},{"objects",refs},{"triangles",triangles},{"sun",true},{"sky",true},
            {"lightDependency","all-authored-conservative"}});
    }
    // Real sparse query first; exhaustive reference is OFFLINE ONLY for regression.
    SpatialIndex index;index.build(descriptors);std::vector<uint32_t> shortlist;
    for(const auto& preset:rt.cameras){
        const Camera c=v16::makeCamera(preset,1280,720);
        const auto stats=index.query(c,shortlist);
        QJsonArray projections,selectedIds;int visible=0,selected=0;bool parity=true;
        std::vector<double> indexedAreas(ordered.size(),0.);
        for(uint32_t id:shortlist){
            const auto& g=*ordered[id];const double area=projectedPatch(scene,g.patch,c);indexedAreas[id]=area;
            if(area>0){++visible;if(area>=policy.minProjected||g.explicitEnable){++selected;selectedIds.append(int(id));}}
        }
        // Compare against full reference only in the precompiler's diagnostic report.
        for(size_t id=0;id<ordered.size();++id){
            const auto& g=*ordered[id];const double area=projectedPatch(scene,g.patch,c);
            if(std::abs(area-indexedAreas[id])>1.e-10)parity=false;
            projections.append(QJsonObject{{"cameraId",int(id)},{"projectedFraction",area},
                {"selected",area>0&&(area>=policy.minProjected||g.explicitEnable)}});
        }
        cameras.append(QJsonObject{{"id",preset.id},{"visible",visible},{"selectedUncapped",selected},
            {"activePlaneIds",selectedIds},{"projections",projections},{"indexParity",parity},
            {"indexNodeVisits",int(stats.nodeVisits)},{"indexPlaneTests",int(stats.planeTests)},{"indexCandidates",int(stats.candidates)}});
    }
    for(const auto& l:scene.lights)lights.append(QJsonObject{{"position",vec(l.p)},{"radius",l.radius},
        {"intensity",l.intensity},{"color",vec(l.color)},{"exterior",l.exterior}});
    return {{"schema",1},{"catalogRevision",4},{"authorPolicy",manifest.value("zReflectAuthorPolicy").toObject()},{"revision",db.revision},{"status","diagnostic-only"},
        {"objects",objects},{"planes",planes},{"lights",lights},{"rejected",diagnostics},{"cameraSimulation",cameras},
        {"policy",QJsonObject{{"maxNominalRoughness",policy.maxNominalRoughness},{"minArea",policy.minArea},
            {"minProjected",policy.minProjected},{"futureCameraLimit",int(policy.futureCameraLimit)},{"cameraLimitApplied",false}}},
        {"counts",QJsonObject{{"totalObjects",int(rt.objects.size())},{"opticalCandidates",optical},
            {"rejectedGeometry",rejectedGeometry},{"authorRefused",refused},{"eligibleObjects",int(objects.size())},{"planes",int(planes.size())}}}};
}
}
