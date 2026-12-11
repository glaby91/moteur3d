#include "prepared_footprint.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <set>
#include <vector>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
namespace m3d {
struct V {float x=0,y=0,z=0;V operator+(V b)const{return{x+b.x,y+b.y,z+b.z};}V operator-(V b)const{return{x-b.x,y-b.y,z-b.z};}V operator*(float s)const{return{x*s,y*s,z*s};}V operator/(float s)const{return{x/s,y/s,z/s};}};
inline float dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline V norm(V a){float l=std::sqrt(dot(a,a));return l>1e-20f?a/l:V{0,1,0};}
struct Camera{V eye,f,r,u;float tanHalf,aspect;};
struct Rect{int x,y,w,h;};struct Box{V lo,hi;};
bool finite(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
// Exact pre-patch predicate, copied from object_projected.h.
bool legacy(Box b,const Camera& c,Rect r,int w,int h,float marginPixels){
    if(!finite(b.lo)||!finite(b.hi))return false;
    if(c.eye.x>=b.lo.x&&c.eye.x<=b.hi.x&&c.eye.y>=b.lo.y&&c.eye.y<=b.hi.y&&c.eye.z>=b.lo.z&&c.eye.z<=b.hi.z)return false;
    const V lo=b.lo-c.eye,hi=b.hi-c.eye;
    const float scale=1.f+std::max({std::abs(lo.x),std::abs(lo.y),std::abs(lo.z),std::abs(hi.x),std::abs(hi.y),std::abs(hi.z)});
    auto outside=[&](V n,float threshold){
        const V q{n.x>=0?hi.x:lo.x,n.y>=0?hi.y:lo.y,n.z>=0?hi.z:lo.z};
        const float guard=1e-4f*scale*(1.f+std::abs(n.x)+std::abs(n.y)+std::abs(n.z));
        return dot(q,n)<threshold-guard;
    };
    const float pad=std::max(2.f,marginPixels);
    const float left=(2.f*(float(r.x)-pad)/float(w)-1.f)*c.tanHalf,right=(2.f*(float(r.x+r.w)+pad)/float(w)-1.f)*c.tanHalf;
    const float top=(1.f-2.f*(float(r.y)-pad)/float(h))*c.tanHalf/c.aspect,bottom=(1.f-2.f*(float(r.y+r.h)+pad)/float(h))*c.tanHalf/c.aspect;
    return outside(c.f,.08f)||outside(c.r-c.f*left,0)||outside(c.f*right-c.r,0)||outside(c.f*top-c.u,0)||outside(c.u-c.f*bottom,0);
}
}
int main(){
    using namespace m3d;
    using m3d::escargot::projected::PreparedFootprint;
    using Clock=std::chrono::steady_clock;
    std::mt19937 rng(20261211);
    std::uniform_real_distribution<float> p(-1000.f,1000.f),v(-1.f,1.f),small(-.2f,.2f),ext(.001f,80.f);
    uint64_t comparisons=0,selectionChecks=0,rejected=0;
    double oldMs=0,newMs=0;
    for(int pass=0;pass<1000;++pass){
        Camera c{};c.eye={p(rng),p(rng),p(rng)};c.f=norm({v(rng),v(rng),v(rng)});c.r=norm(cross(c.f,{0,1,0}));c.u=norm(cross(c.r,c.f));
        c.tanHalf=.15f+float(rng()%240)*.01f;c.aspect=.5f+float(rng()%250)*.01f;
        const int w=320+int(rng()%3521),h=200+int(rng()%1961),x=int(rng()%w),y=int(rng()%h);
        const Rect rect{x,y,1+int(rng()%(w-x)),1+int(rng()%(h-y))};
        std::array<Box,256> boxes{};
        for(size_t i=0;i<boxes.size();++i){V a=c.eye+V{p(rng),p(rng),p(rng)};if(i%4==0)a=c.eye+V{small(rng),small(rng),small(rng)};boxes[i]={a,a+V{ext(rng),ext(rng),ext(rng)}};}
        boxes[0]={c.eye-V{1,1,1},c.eye+V{1,1,1}};
        boxes[1].lo.x=std::numeric_limits<float>::quiet_NaN();
        for(float margin:{2.f,float(std::clamp(std::min(w,h)/48,8,24))}){
            std::array<bool,256> baseline{},candidate{};
            auto start=Clock::now();for(size_t i=0;i<boxes.size();++i)baseline[i]=legacy(boxes[i],c,rect,w,h,margin);
            oldMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            start=Clock::now();PreparedFootprint<V> f(c,rect,w,h,margin);for(size_t i=0;i<boxes.size();++i)candidate[i]=f.outside(boxes[i]);
            newMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            for(size_t i=0;i<boxes.size();++i){assert(baseline[i]==candidate[i]);++comparisons;rejected+=candidate[i];}
        }
        // Same sorted retained prefix, original ordering, and exact cost cap.
        std::vector<uint32_t> prior,visible;std::array<uint32_t,256> cost{};
        for(uint32_t i=0;i<256;++i){cost[i]=1+rng()%32;if(rng()%3==0)prior.push_back(i);if(rng()%2)visible.push_back(i);}
        const unsigned cap=rng()%4097;std::set<uint32_t> legacySet;std::vector<uint32_t> optimized,oldDraw,newDraw;unsigned a=0,b=0;
        for(uint32_t i:prior)if(std::binary_search(visible.begin(),visible.end(),i)&&cost[i]<=cap-a){legacySet.insert(i);oldDraw.push_back(i);a+=cost[i];optimized.push_back(i);newDraw.push_back(i);b+=cost[i];}
        const size_t retained=optimized.size();
        for(uint32_t i:visible){if(legacySet.count(i)||cost[i]>cap-a)continue;legacySet.insert(i);oldDraw.push_back(i);a+=cost[i];}
        for(uint32_t i:visible){if(std::binary_search(optimized.begin(),optimized.begin()+retained,i)||cost[i]>cap-b)continue;optimized.push_back(i);newDraw.push_back(i);b+=cost[i];}
        std::sort(optimized.begin(),optimized.end());assert(a==b&&a<=cap&&oldDraw==newDraw&&std::vector<uint32_t>(legacySet.begin(),legacySet.end())==optimized);++selectionChecks;
    }
    std::cout<<"PASS 1000 seeds, "<<comparisons<<" exact footprint comparisons, "<<selectionChecks<<" block-budget cases, "<<rejected<<" rejects\n";
    std::cout<<"Synthetic predicate time legacy="<<oldMs<<" ms cached="<<newMs<<" ms (not engine FPS)\n";
}
