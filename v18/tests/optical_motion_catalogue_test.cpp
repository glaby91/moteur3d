#ifdef NDEBUG
#undef NDEBUG
#endif
#include "m3d_zreflect_catalog.h"
#include <cassert>

using namespace m3d;

namespace {
void quad(v16::Runtime& rt,const char* id,const char* material,float x) {
    auto& scene=rt.renderScene;
    const int first=int(scene.obj.size());
    const V a{x,0,0},b{x,0,4},c{x+4,0,0},d{x+4,0,4};
    for(const auto& points:std::array<std::array<V,3>,2>{{{{a,b,c}},{{c,b,d}}}}) {
        Obj t;t.kind=Kind::Triangle;t.a=points[0];t.b=points[1];t.c=points[2];
        t.n0=t.n1=t.n2={0,1,0};t.mat=uint8_t(rt.objects.size());
        t.mn={std::min({t.a.x,t.b.x,t.c.x}),0,std::min({t.a.z,t.b.z,t.c.z})};
        t.mx={std::max({t.a.x,t.b.x,t.c.x}),0,std::max({t.a.z,t.b.z,t.c.z})};
        scene.obj.push_back(t);
    }
    v16::ObjectInfo object;object.id=id;object.material=material;
    object.firstTriangle=first;object.triangleCount=2;rt.objects.push_back(object);
}
void compare(const std::vector<OpticalPlane>& a,const std::vector<OpticalPlane>& b) {
    assert(a.size()==b.size());
    for(size_t i=0;i<a.size();++i) {
        assert(a[i].offset==b[i].offset && a[i].area==b[i].area &&
               a[i].side==b[i].side && a[i].forced==b[i].forced);
        assert(a[i].normal.x==b[i].normal.x && a[i].normal.y==b[i].normal.y &&
               a[i].normal.z==b[i].normal.z && a[i].triangles==b[i].triangles);
        assert(a[i].lo.x==b[i].lo.x && a[i].lo.y==b[i].lo.y && a[i].lo.z==b[i].lo.z &&
               a[i].hi.x==b[i].hi.x && a[i].hi.y==b[i].hi.y && a[i].hi.z==b[i].hi.z);
    }
}
}

int main() {
    v16::Runtime rt;
    Material mirror;mirror.name="mirror";mirror.metallic=1;
    Material water;water.name="water";water.waterSurface=true;
    Material matte;matte.name="matte";
    rt.renderScene.mat={mirror,water,matte};
    quad(rt,"a","mirror",0);quad(rt,"b","water",10);quad(rt,"c","matte",20);
    quad(rt,"d","mirror",30);
    for(int i=0;i<2;++i)rt.renderScene.obj[rt.objects[3].firstTriangle+i].mat=0;
    rt.renderScene.obj[rt.objects[3].firstTriangle+1].c.y=3;
    v16::SceneDatabase db;v16::Sector sector;
    v16::Resource materials,instances;
    materials.data.insert("materials",QJsonArray{
        QJsonObject{{"id","mirror"},{"roughness",0.05},{"opticalMirror",true}},
        QJsonObject{{"id","water"},{"roughness",0.05}},
        QJsonObject{{"id","matte"},{"roughness",0.9}}});
    instances.data.insert("instances",QJsonArray{QJsonObject{{"id","a"}},
        QJsonObject{{"id","b"}},QJsonObject{{"id","c"}}});
    sector.resources["materials"].push_back(materials);
    sector.resources["instances"].push_back(instances);db.sectors.push_back(sector);
    zreflect::RuntimeCatalogue cache;cache.initialize(rt,db,{});
    assert(cache.candidate(0) && cache.candidate(1) && !cache.candidate(2));
    std::vector<OpticalPlane> planes;
    assert(cache.update(rt,{},planes) && planes.size()==1);
    // Both horizontal surfaces initially share one plane.
    bool changed=false;
    for(int i=0;i<2;++i) {
        auto& t=rt.renderScene.obj[rt.objects[1].firstTriangle+i];
        const auto rotate=[](V v){return V{v.x,-v.z,v.y};};
        t.a=rotate(t.a);t.b=rotate(t.b);t.c=rotate(t.c);
    }
    assert(cache.update(rt,{1},planes,&changed) && changed);
    assert(planes.size()==1 && planes[0].triangles.size()==2);
    zreflect::RuntimeCatalogue fresh;fresh.initialize(rt,db,{});
    std::vector<OpticalPlane> reference;assert(fresh.update(rt,{},reference));
    compare(planes,reference);
    changed=true;
    assert(cache.update(rt,{2},planes,&changed) && !changed);
    changed=true;
    assert(cache.update(rt,{3},planes,&changed) && !changed); // curved mirror stays ineligible
    for(int i=0;i<2;++i) {
        auto& t=rt.renderScene.obj[rt.objects[1].firstTriangle+i];
        const auto unrotate=[](V v){return V{v.x,v.z,-v.y};};
        t.a=unrotate(t.a);t.b=unrotate(t.b);t.c=unrotate(t.c);
    }
    assert(cache.update(rt,{1},planes,&changed) && changed);
    assert(planes.size()==1 && planes[0].triangles.size()==4); // water becomes horizontal again
    rt.renderScene.obj[rt.objects[3].firstTriangle+1].c.y=0;
    assert(cache.update(rt,{3},planes,&changed,false) && changed); // non-rigid changes recheck eligibility
    assert(planes.size()==1 && planes[0].triangles.size()==6);
    assert(!cache.update(rt,{99},planes,&changed));
    return 0;
}
