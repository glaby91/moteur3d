#include "m3d_raster_material_cache.h"
#include <iostream>

int main() {
    m3d::Scene scene;
    scene.gpuCacheIdentity=42;
    scene.mat.resize(2);
    scene.mat[0].name="lamp";
    scene.mat[1].name="glass";
    m3d::raster_material::PreparedCache cache;
    auto check=[&](bool ok,const char* message) {
        if(!ok)std::cerr<<message<<'\n';
        return ok;
    };
    bool ok=true;
    ok&=check(!cache.update(scene,.5f,true),"initial preparation");
    ok&=check(cache.update(scene,.5f,true),"unchanged scene must hit");
    const auto expected=m3d::raster_material::prepare(scene.mat[0],.5f,true);
    ok&=check(cache.material(0).emissionStrength==expected.emissionStrength &&
              cache.material(0).zm.metal==expected.zm.metal &&
              cache.mask(0)==m3d::raster_material::authoredMask(scene.mat[0]),"prepared values");
    scene.markGpuObjectTransformsChanged();
    ok&=check(cache.update(scene,.5f,true),"transform must preserve materials");
    scene.mat[0].rasterAmbient=.77f;
    scene.markGpuParametersChanged();
    ok&=check(!cache.update(scene,.5f,true)&&cache.material(0).diffuseBase==.77f &&
              (cache.mask(0)&1u),"parameter invalidation");
    scene.markGpuMaterialsChanged();
    ok&=check(!cache.update(scene,.5f,true),"material invalidation");
    scene.markGpuContentChanged();
    ok&=check(!cache.update(scene,.5f,true),"content invalidation");
    ok&=check(!cache.update(scene,.75f,true),"lamp change");
    ok&=check(!cache.update(scene,.75f,false),"Z material change");
    ok&=check(!cache.update(scene,.75f,false,false),"disabled cache");
    ok&=check(!cache.update(scene,.75f,false),"reenabled cache");
    scene.gpuCacheIdentity=0;
    ok&=check(!cache.update(scene,.75f,false)&&!cache.update(scene,.75f,false),"untracked scene");
    scene.gpuCacheIdentity=43;
    scene.mat.resize(257);
    ok&=check(!cache.update(scene,.75f,false)&&cache.update(scene,.75f,false),"bounded materials");
    return ok?0:1;
}
