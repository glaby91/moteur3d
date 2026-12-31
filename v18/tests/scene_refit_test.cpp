#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../backends/scene_refit.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <numeric>
#include <random>

using namespace m3d;
static bool same(V a,V b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
static void extend(V& lo,V& hi,V a,V b){
    lo={std::min(lo.x,a.x),std::min(lo.y,a.y),std::min(lo.z,a.z)};
    hi={std::max(hi.x,b.x),std::max(hi.y,b.y),std::max(hi.z,b.z)};
}
// Independent full-tree reference, using the same fixed topology.
static void reference(Scene& scene,LumaTraceBvh4& wide){
    for(size_t i=scene.node.size();i>0;--i){
        auto& n=scene.node[i-1];V lo{INF,INF,INF},hi{-INF,-INF,-INF};
        if(n.count)for(int j=0;j<n.count;++j){
            const auto& o=scene.obj[scene.order[size_t(n.start+j)]];extend(lo,hi,o.mn,o.mx);
        } else {
            const auto& a=scene.node[size_t(n.left)];const auto& b=scene.node[size_t(n.right)];
            extend(lo,hi,a.mn,a.mx);extend(lo,hi,b.mn,b.mx);
        }
        n.mn=lo;n.mx=hi;
    }
    for(size_t i=wide.nodes.size();i>0;--i){
        auto& n=wide.nodes[i-1];V lo{INF,INF,INF},hi{-INF,-INF,-INF};
        if(!n.childCount)for(uint32_t j=0;j<n.primitiveCount;++j){
            const auto& o=scene.obj[scene.order[n.firstPrimitive+j]];extend(lo,hi,o.mn,o.mx);
        }else{
            const uint32_t children[]={n.child0,n.child1,n.child2,n.child3};
            for(unsigned j=0;j<n.childCount;++j){
                const auto& c=wide.nodes[children[j]];
                extend(lo,hi,{c.minX,c.minY,c.minZ},{c.maxX,c.maxY,c.maxZ});
            }
        }
        n.minX=lo.x;n.minY=lo.y;n.minZ=lo.z;n.maxX=hi.x;n.maxY=hi.y;n.maxZ=hi.z;
    }
}
int main(){
    std::mt19937 rng(18064);
    for(unsigned pass=0;pass<5000;++pass){
        const unsigned n=1u<<(2u*(1u+rng()%4u)); // Complete 4-way tree.
        Scene scene;scene.obj.resize(n);scene.order.resize(n);scene.root=0;
        std::iota(scene.order.begin(),scene.order.end(),0u);
        std::shuffle(scene.order.begin(),scene.order.end(),rng);
        auto move=[&](unsigned i){
            V lo{float(int(rng()%1000)-500),float(int(rng()%1000)-500),float(int(rng()%1000)-500)};
            scene.obj[i].mn=lo;scene.obj[i].mx=lo+V{1,2,3};
        };
        for(unsigned i=0;i<n;++i)move(i);
        scene.node.resize(2*n-1);
        for(unsigned i=0;i<n-1;++i){
            scene.node[i].left=int(2*i+1);scene.node[i].right=int(2*i+2);
        }
        for(unsigned i=0;i<n;++i){scene.node[n-1+i].start=int(i);scene.node[n-1+i].count=1;}
        LumaTraceBvh4 wide;const unsigned internal=(n-1)/3;wide.nodes.resize(internal+n);
        wide.primitiveCount=n;
        for(unsigned i=0;i<internal;++i){
            auto& w=wide.nodes[i];w.childCount=4;
            w.child0=4*i+1;w.child1=4*i+2;w.child2=4*i+3;w.child3=4*i+4;
        }
        for(unsigned i=0;i<n;++i){auto& w=wide.nodes[internal+i];w.firstPrimitive=i;w.primitiveCount=1;}
        cse::warp::v18backends::SceneRefitIndex index;
        assert(index.initialize(scene,wide));
        reference(scene,wide);
        for(unsigned frame=0;frame<4;++frame){
            std::vector<std::pair<int,int>> ranges;
            for(unsigned j=0,limit=1+rng()%6;j<limit;++j){
                const unsigned first=rng()%n,count=1+rng()%(n-first);
                ranges.emplace_back(int(first),int(count));
                for(unsigned k=first;k<first+count;++k)move(k);
            }
            Scene expected=scene;auto expectedWide=wide;reference(expected,expectedWide);
            assert(!index.refit(scene,wide,{{-1,1}}));
            assert(!index.refit(scene,wide,{{int(n),1}}));
            assert(index.refit(scene,wide,ranges));
            for(size_t i=0;i<scene.node.size();++i)
                assert(same(scene.node[i].mn,expected.node[i].mn)&&same(scene.node[i].mx,expected.node[i].mx));
            for(size_t i=0;i<wide.nodes.size();++i){
                const auto& a=wide.nodes[i];const auto& b=expectedWide.nodes[i];
                assert(a.minX==b.minX&&a.minY==b.minY&&a.minZ==b.minZ&&
                       a.maxX==b.maxX&&a.maxY==b.maxY&&a.maxZ==b.maxZ);
            }
        }
    }
    std::puts("5000 trees, 20000 sparse/dense refits against full reference: OK");
}
