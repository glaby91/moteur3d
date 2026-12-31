#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../v17/escargot/object_projected.h"
#include <cassert>

using namespace m3d;
using namespace m3d::escargot::projected;

namespace {
bool same(V a,V b) {
    return std::abs(a.x-b.x)<1e-4f && std::abs(a.y-b.y)<1e-4f &&
           std::abs(a.z-b.z)<1e-4f;
}
void quad(v16::Runtime& rt,int index,bool mirror) {
    auto& scene=rt.renderScene;
    const float x=float(index)*3.f;
    const uint32_t first=uint32_t(scene.obj.size());
    const V a{x,0,0},b{x,0,1},c{x+1,0,0},d{x+1,0,1};
    for(const auto& points:std::array<std::array<V,3>,2>{{{{a,b,c}},{{c,b,d}}}}) {
        Obj t;t.kind=Kind::Triangle;t.mat=mirror?0:1;
        t.a=points[0];t.b=points[1];t.c=points[2];t.n0=t.n1=t.n2={0,1,0};
        t.mn={std::min({t.a.x,t.b.x,t.c.x}),0,std::min({t.a.z,t.b.z,t.c.z})};
        t.mx={std::max({t.a.x,t.b.x,t.c.x}),0,std::max({t.a.z,t.b.z,t.c.z})};
        scene.obj.push_back(t);
    }
    v16::ObjectInfo object;object.id=QString::number(index);
    object.material=mirror?"mirror":"matte";
    object.firstTriangle=int(first);object.triangleCount=2;rt.objects.push_back(object);
    SourceObject source;source.id=uint64_t(index)+1;source.firstTriangle=first;
    source.triangleCount=2;source.mn=a;source.mx=d;scene.sourceObjects.push_back(source);
}
void move(Scene& scene,size_t index,V delta,bool rotate=false) {
    auto& source=scene.sourceObjects[index];
    if(!source.transformRevision)scene.gpuMovedObjectIndices.push_back(uint32_t(index));
    source.mn={INF,INF,INF};source.mx={-INF,-INF,-INF};
    for(uint32_t i=source.firstTriangle;i<source.firstTriangle+source.triangleCount;++i) {
        auto& t=scene.obj[i];
        auto transform=[&](V v){return (rotate?V{v.x,-v.z,v.y}:v)+delta;};
        t.a=transform(t.a);t.b=transform(t.b);t.c=transform(t.c);
        t.mn={std::min({t.a.x,t.b.x,t.c.x}),std::min({t.a.y,t.b.y,t.c.y}),std::min({t.a.z,t.b.z,t.c.z})};
        t.mx={std::max({t.a.x,t.b.x,t.c.x}),std::max({t.a.y,t.b.y,t.c.y}),std::max({t.a.z,t.b.z,t.c.z})};
        source.mn={std::min(source.mn.x,t.mn.x),std::min(source.mn.y,t.mn.y),std::min(source.mn.z,t.mn.z)};
        source.mx={std::max(source.mx.x,t.mx.x),std::max(source.mx.y,t.mx.y),std::max(source.mx.z,t.mx.z)};
    }
    source.transformRevision=scene.gpuGeometryRevision+1;
    scene.markGpuObjectTransformsChanged();
}
}

namespace m3d::escargot::projected {
struct SessionTestAccess {
    static void compare(const Session& a,const Session& b) {
        assert(a.valid()&&b.valid());
        assert(a.sources_.size()==b.sources_.size());
        for(size_t i=0;i<a.sources_.size();++i) {
            assert(a.sources_[i].id==b.sources_[i].id);
            assert(same(a.sources_[i].lo,b.sources_[i].lo)&&same(a.sources_[i].hi,b.sources_[i].hi));
            const auto& x=a.blocksFor(a.sources_[i].id);const auto& y=b.blocksFor(b.sources_[i].id);
            assert(x.size()==y.size());
            for(size_t j=0;j<x.size();++j) {
                assert(x[j].draw.first==y[j].draw.first&&x[j].draw.count==y[j].draw.count&&x[j].alpha==y[j].alpha);
                assert(same(x[j].bounds.lo,y[j].bounds.lo)&&same(x[j].bounds.hi,y[j].bounds.hi));
            }
        }
        assert(a.catalogue_.size()==b.catalogue_.size()&&a.patches_.size()==b.patches_.size());
        for(size_t i=0;i<a.catalogue_.size();++i) {
            const auto& x=a.catalogue_[i];const auto& y=b.catalogue_[i];
            assert(x.object==y.object&&x.material==y.material&&same(x.lo,y.lo)&&same(x.hi,y.hi));
        }
        for(size_t i=0;i<a.patches_.size();++i) {
            const auto& x=a.patches_[i];const auto& y=b.patches_[i];
            assert(x.candidate.object==y.candidate.object&&x.plane.valid==y.plane.valid);
            assert(same(x.plane.p,y.plane.p)&&same(x.plane.n,y.plane.n)&&x.plane.side==y.plane.side);
            assert(std::abs(x.area-y.area)<1e-4);
        }
        assert(a.sourceIndex_.empty()==b.sourceIndex_.empty());
        if(!a.sourceIndex_.empty()) {
            assert(same(a.sourceIndex_[0].box.lo,b.sourceIndex_[0].box.lo));
            assert(same(a.sourceIndex_[0].box.hi,b.sourceIndex_[0].box.hi));
            for(const auto& node:a.sourceIndex_)if(node.leaf)
                for(size_t i=node.begin;i<node.end;++i) {
                    const auto& source=a.sources_[a.sourceOrder_[i]];
                    assert(source.lo.x>=node.box.lo.x-1e-4f&&source.hi.x<=node.box.hi.x+1e-4f);
                    assert(source.lo.y>=node.box.lo.y-1e-4f&&source.hi.y<=node.box.hi.y+1e-4f);
                    assert(source.lo.z>=node.box.lo.z-1e-4f&&source.hi.z<=node.box.hi.z+1e-4f);
                }
        }
    }
    static void sharing(const Session& a,const Session& b,uint32_t moved,uint32_t stable) {
        assert(a.sourceBlocks_[stable]==b.sourceBlocks_[stable]);
        assert(a.sourceBlocks_[moved]!=b.sourceBlocks_[moved]);
    }
};
}

int main() {
    qputenv("CSE_WARP_ZE2_HITS","0");
    v16::Runtime rt;auto& scene=rt.renderScene;
    scene.gpuCacheIdentity=scene.gpuCacheRevision=scene.gpuGeometryRevision=1;
    scene.gpuGeometryLayoutRevision=scene.gpuMaterialRevision=scene.gpuParametersRevision=1;
    Material mirror;mirror.name="mirror";mirror.metallic=1;
    Material matte;matte.name="matte";scene.mat={mirror,matte};
    for(int i=0;i<18;++i)quad(rt,i,i==0||i==1);
    v16::SceneDatabase db;v16::Sector sector;v16::Resource materials,instances;
    materials.data.insert("materials",QJsonArray{
        QJsonObject{{"id","mirror"},{"roughness",0.05},{"opticalMirror",true}},
        QJsonObject{{"id","matte"},{"roughness",0.9}}});
    QJsonArray ids;
    for(int i=0;i<18;++i)ids.append(QJsonObject{{"id",QString::number(i)}});
    instances.data.insert("instances",ids);
    sector.resources["materials"].push_back(materials);sector.resources["instances"].push_back(instances);
    db.sectors.push_back(sector);
    zreflect::RuntimeCatalogue optics;optics.initialize(rt,db,{});
    assert(optics.update(rt,{},scene.opticalPlanes));
    Session original(rt,db,true,true,true,true);
    assert(original.valid()&&!Session::canRefresh(original,rt));

    move(scene,4,{2,0,1});
    assert(Session::canRefresh(original,rt));
    Session first(original,rt),fullFirst(rt,db,true,true,true,true);
    SessionTestAccess::compare(first,fullFirst);
    SessionTestAccess::sharing(original,first,5,4);

    // Skip two scene revisions, including rotation of an optical receiver.
    move(scene,0,{0,2,0},true);
    move(scene,4,{-8,0,0});
    bool planesChanged=false;
    assert(optics.update(rt,{0},scene.opticalPlanes,&planesChanged)&&planesChanged);
    ++scene.gpuParametersRevision;
    assert(Session::canRefresh(first,rt));
    Session second(first,rt),fullSecond(rt,db,true,true,true,true);
    SessionTestAccess::compare(second,fullSecond);
    SessionTestAccess::sharing(first,second,1,4);
    // Material policy and layout changes must force a full rebuild.
    scene.mat[1].metallic=1;++scene.gpuParametersRevision;
    assert(!Session::canRefresh(second,rt));
    scene.mat[1].metallic=0;--scene.gpuParametersRevision;
    ++scene.gpuGeometryLayoutRevision;assert(!Session::canRefresh(second,rt));
    --scene.gpuGeometryLayoutRevision;
    scene.gpuObjectTransformsOnly=false;assert(!Session::canRefresh(second,rt));
    return 0;
}
