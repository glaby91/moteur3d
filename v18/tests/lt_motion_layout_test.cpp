#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_motion_layout.h"
#include <cstdio>
#include <chrono>
#include <random>

using namespace m3d;
static bool reference(const Scene& scene,uint32_t index,const std::vector<uint32_t>& mapping,
                      const std::vector<uint32_t>& transparent,size_t vertices,
                      size_t transparentCount,size_t opticalCount) {
    if(index>=scene.sourceObjects.size())return false;
    const auto& o=scene.sourceObjects[index];
    const uint64_t end=uint64_t(o.firstTriangle)+o.triangleCount;
    if(!o.triangleCount || end>scene.obj.size() || end>mapping.size() ||
       end>transparent.size() || end>opticalCount)return false;
    for(uint32_t j=0;j<o.triangleCount;++j) {
        const size_t i=size_t(o.firstTriangle)+j;
        if(scene.obj[i].kind!=Kind::Triangle)return false;
        const uint32_t v=mapping[i];
        if(v==0xffffffffu ? transparent[i]>=transparentCount : uint64_t(v)*3u+3u>vertices)
            return false;
    }
    return true;
}
int main() {
    std::mt19937 rng(18062);
    LumaTraceMotionLayout cache;
    size_t accepted=0,rejected=0;
    for(unsigned pass=0;pass<5000;++pass) {
        Scene scene;
        const size_t n=1+rng()%180;
        scene.obj.resize(n);
        scene.sourceObjects.resize(2);
        scene.gpuGeometryLayoutRevision=pass+1;
        auto& o=scene.sourceObjects[0];
        o.firstTriangle=uint32_t(rng()%n);
        o.triangleCount=1+uint32_t(rng()%(n-o.firstTriangle));
        scene.sourceObjects[1]=o;
        std::vector<uint32_t> mapping(n),transparent(n);
        for(size_t i=0;i<n;++i) {
            scene.obj[i].kind=Kind::Triangle;
            mapping[i]=(rng()%4==0)?0xffffffffu:uint32_t(i);
            transparent[i]=uint32_t(i);
        }
        const size_t vertices=n*3,transparentCount=n,opticalCount=n;
        switch(pass%9) {
        case 0: scene.obj[o.firstTriangle].kind=Kind::Box;break;
        case 1: mapping[o.firstTriangle]=uint32_t(n);break;
        case 2: mapping[o.firstTriangle]=0xffffffffu;transparent[o.firstTriangle]=uint32_t(n);break;
        case 3: o.triangleCount=0;break;
        case 4: o.firstTriangle=0xffffffffu;o.triangleCount=8;break;
        default: break;
        }
        const size_t optical=(pass%9==5)?size_t(o.firstTriangle):opticalCount;
        cache.begin(scene,mapping,transparent,vertices,transparentCount,optical);
        for(uint32_t index=0;index<3;++index) {
            const bool expected=reference(scene,index,mapping,transparent,vertices,transparentCount,optical);
            const bool actual=cache.valid(index,scene,mapping,transparent);
            const bool again=cache.valid(index,scene,mapping,transparent);
            if(expected!=actual || expected!=again) {
                std::fprintf(stderr,"motion layout mismatch at pass %u index %u\n",pass,index);return 1;
            }
            expected?++accepted:++rejected;
        }
        LumaTraceMotionBounds bounds;
        uint32_t first=0xffffffffu,last=0;
        V mn{INF,INF,INF},mx{-INF,-INF,-INF};
        for(size_t i=0;i<n;++i) {
            auto& tri=scene.obj[i];
            tri.mn={float(int(rng()%100)-50),float(int(rng()%100)-50),float(int(rng()%100)-50)};
            tri.mx=tri.mn+V{1,2,3};
            if(mapping[i]==0xffffffffu || mapping[i]>=n)continue;
            bounds.include(tri,mapping[i]);
            first=std::min(first,mapping[i]*3u);last=std::max(last,mapping[i]*3u+3u);
            mn={std::min(mn.x,tri.mn.x),std::min(mn.y,tri.mn.y),std::min(mn.z,tri.mn.z)};
            mx={std::max(mx.x,tri.mx.x),std::max(mx.y,tri.mx.y),std::max(mx.z,tri.mx.z)};
        }
        if(bounds.first!=first || bounds.last!=last ||
           bounds.mn.x!=mn.x || bounds.mn.y!=mn.y || bounds.mn.z!=mn.z ||
           bounds.mx.x!=mx.x || bounds.mx.y!=mx.y || bounds.mx.z!=mx.z)return 3;
        // A layout revision must invalidate a previous successful check even
        // when all vectors retain their addresses.
        if(reference(scene,0,mapping,transparent,vertices,transparentCount,optical)) {
            scene.obj[scene.sourceObjects[0].firstTriangle].kind=Kind::Box;
            ++scene.gpuGeometryLayoutRevision;
            cache.begin(scene,mapping,transparent,vertices,transparentCount,optical);
            if(cache.valid(0,scene,mapping,transparent))return 2;
        }
    }
    std::printf("5000 motion layouts: %zu accepted, %zu rejected, bounds and invalidation OK\n",accepted,rejected);
    Scene large;large.obj.resize(10000);large.sourceObjects.resize(1);
    large.sourceObjects[0].triangleCount=uint32_t(large.obj.size());
    std::vector<uint32_t> mapping(large.obj.size()),transparent(large.obj.size(),0xffffffffu);
    for(size_t i=0;i<mapping.size();++i)mapping[i]=uint32_t(i);
    cache.begin(large,mapping,transparent,mapping.size()*3,0,mapping.size());
    if(!cache.valid(0,large,mapping,transparent))return 4;
    for(bool cached:{false,true}) {
        unsigned count=0;const auto begin=std::chrono::steady_clock::now();
        for(unsigned pass=0;pass<5000;++pass)
            count+=cached?cache.valid(0,large,mapping,transparent):
                          reference(large,0,mapping,transparent,mapping.size()*3,0,mapping.size());
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
        if(count!=5000)return 5;
        std::printf("5000 validations, 10000 triangles, %s: %.3f ms total\n",cached?"cached":"reference",ms);
    }
}
