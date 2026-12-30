#include "m3d_raster_light_pack.h"
#include <cstdio>
#include <cstring>

namespace m3d { float daylight=1.f, lampFactor=0.f; }

int main() {
    using namespace m3d;
    using namespace m3d::raster_lights;
    bool ok=true;
    const auto check=[&](bool value,const char* message){
        if(!value){std::fprintf(stderr,"%s\n",message);ok=false;}
    };
    Scene scene;
    scene.gpuCacheIdentity=42;
    for(unsigned i=0;i<300;++i){
        Light light{};
        light.p={float(i),float(i%7),float(i%11)};
        light.radius=2.f+float(i%3);light.intensity=.25f+float(i%5);
        light.color={float(i%255),128.f,255.f};
        light.exterior=(i%3)==0;
        light.emissionDirection={0.f,1.f,0.f};light.coneCos=.4f;
        scene.lights.push_back(light);
    }
    m3d::daylight=.35f;m3d::lampFactor=.7f;
    PackedCache cache;
    auto referenceMatches=[&](){
        PackedLights reference{};
        uint32_t cursor=0;
        reference.count=forEachReference(scene,[&](const Light& light,float scale){
            const auto i=cursor++;
            pack(light,scale,reference.position[i],reference.color[i],reference.cone[i]);
        });
        const auto& actual=cache.data();
        return actual.count==reference.count &&
            !std::memcmp(actual.position,reference.position,sizeof(actual.position)) &&
            !std::memcmp(actual.color,reference.color,sizeof(actual.color)) &&
            !std::memcmp(actual.cone,reference.cone,sizeof(actual.cone));
    };
    check(!cache.update(scene),"first pack must miss");
    check(cache.data().count==maxLights && referenceMatches(),"reference ordering and cap");
    check(cache.update(scene),"stable input must hit");
    const auto revision=scene.gpuCacheRevision;
    scene.markGpuObjectTransformsChanged();
    check(cache.update(scene),"object transforms do not change lights");
    scene.lights[0].intensity=12.f;scene.markGpuLightsChanged();
    check(!cache.update(scene) && referenceMatches(),"light revision invalidation");
    check(scene.gpuCacheRevision==revision+1,"light change must not invalidate geometry");
    m3d::daylight=.8f;
    check(!cache.update(scene) && referenceMatches(),"daylight invalidation");
    m3d::lampFactor=.2f;
    check(!cache.update(scene) && referenceMatches(),"lamp factor invalidation");
    scene.lights.resize(2);scene.markGpuContentChanged();
    check(!cache.update(scene) && referenceMatches(),"shorter list clears old entries");
    scene.gpuCacheIdentity=43;
    check(!cache.update(scene) && referenceMatches(),"identity invalidation");
    check(!cache.update(scene,false) && referenceMatches(),"disabled cache");
    check(!cache.update(scene) && cache.update(scene),"reenabling cache");
    scene.gpuCacheIdentity=0;
    check(!cache.update(scene) && !cache.update(scene) && referenceMatches(),"untracked scenes");
    scene.lights.clear();
    check(!cache.update(scene) && referenceMatches(),"empty list");
    return ok?0:1;
}
