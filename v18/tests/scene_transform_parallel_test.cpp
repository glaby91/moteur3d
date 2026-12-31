#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../backends/cpu_executor.h"
#include "../backends/scene_triangle_transform.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace m3d;
using namespace cse::warp::v18backends;
int main() {
    constexpr size_t n=280000,chunk=4096;
    std::vector<Obj> original(n);
    for(size_t i=0;i<n;++i) {
        const float x=float(i%701)*.125f,y=float(i/701)*.125f;
        assert(triangles::makeTriangle(original[i],{x,y,1},{x+1,y,1},{x,y+1,1},
            {0,0,1},{0,0,1},{0,0,1},{0,0,0},{1,0,0},{0,1,0},3));
    }
    cpu::Executor executor;
    const auto run=[&](unsigned lanes,bool rotate) {
        auto output=original;
        const float m[]={0,1,0,0,-1,0,0,0,0,0,1,0,2,3,4,1};
        triangles::NormalTransform normal;assert(normal.initialize(m));
        auto task=[&](size_t block) {
            for(size_t i=block*chunk;i<std::min(n,(block+1)*chunk);++i) {
                const auto t=original[i];Obj result;
                if(!rotate)assert(triangles::translateTriangle(result,t,{2,3,4}));
                else {
                    V a,b,c;assert(normal.apply(t.n0,a)&&normal.apply(t.n1,b)&&normal.apply(t.n2,c));
                    assert(triangles::makeTriangle(result,triangles::transformPoint(m,t.a),
                        triangles::transformPoint(m,t.b),triangles::transformPoint(m,t.c),
                        a,b,c,t.uv0,t.uv1,t.uv2,t.mat));
                }
                output[i]=result;
            }
        };
        auto timing=executor.run((n+chunk-1)/chunk,lanes,task,true);
        return std::make_pair(std::move(output),timing);
    };
    for(bool rotate:{false,true}) {
        auto reference=run(1,rotate);
        auto parallel=run(4,rotate);
        // Compare fields rather than padding bytes in Obj.
        for(size_t i=0;i<n;++i) {
            const auto& a=reference.first[i];const auto& b=parallel.first[i];
            assert(a.kind==b.kind&&a.mat==b.mat);
            for(auto pair:{std::make_pair(a.a,b.a),{a.b,b.b},{a.c,b.c},{a.n0,b.n0},
                           {a.n1,b.n1},{a.n2,b.n2},{a.mn,b.mn},{a.mx,b.mx},
                           {a.uv0,b.uv0},{a.uv1,b.uv1},{a.uv2,b.uv2},{a.center,b.center},{a.core,b.core}})
                assert(pair.first.x==pair.second.x&&pair.first.y==pair.second.y&&pair.first.z==pair.second.z);
            assert(a.len2==b.len2);
        }
        std::printf("%s: serial %.2f ms, parallel %.2f ms, lanes %u (synthetic CPU only)\n",
            rotate?"rotation":"translation",reference.second.wallMs,parallel.second.wallMs,parallel.second.lanes);
    }
}
