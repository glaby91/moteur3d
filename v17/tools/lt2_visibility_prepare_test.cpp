#include "m3d_lt2_visibility.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <random>
#include <iostream>
#include <thread>
#include <atomic>

using namespace m3d;
using namespace m3d::lt2;
// Independent snapshot of the pre-patch predicate.
static bool legacy(const ChunkBounds& chunk,const Camera& camera){
    const V center=(chunk.mn+chunk.mx)*.5f;
    const float radius=length(chunk.mx-chunk.mn)*.5f + .01f;
    const V q=center-camera.eye;
    const float z=dot(q,camera.f);
    if(z+radius<.08f||z-radius>10000.f)return false;
    const float x=dot(q,camera.r),y=dot(q,camera.u);
    const float h=std::max(.001f,camera.tanHalf);
    const float v=h/std::max(.001f,camera.aspect);
    if(std::abs(x)>z*h+radius*std::sqrt(1.f+h*h))return false;
    if(std::abs(y)>z*v+radius*std::sqrt(1.f+v*v))return false;
    return true;
}
int main(){
    std::mt19937 rng(20261211);
    std::uniform_real_distribution<float> p(-250.f,250.f),r(.01f,40.f),u(-1.f,1.f);
    auto mutableCatalogue=std::make_shared<Catalogue>();
    for(size_t i=0;i<8192;++i){
        V a{p(rng),p(rng),p(rng)},b=a+V{r(rng),r(rng),r(rng)};
        (i%5?mutableCatalogue->opaque:mutableCatalogue->boxes).push_back({a,b});
    }
    const std::shared_ptr<const Catalogue> catalogue=mutableCatalogue;
    mutableCatalogue.reset();
    size_t comparisons=0;
    for(int view=0;view<32;++view){
        Camera c{};c.eye={p(rng),p(rng),p(rng)};
        c.f=norm(V{u(rng),u(rng),u(rng)});
        c.r=norm(cross(c.f,V{0,1,0}));c.u=norm(cross(c.r,c.f));
        c.tanHalf=.45f+float(view%9)*.13f;c.aspect=1.f+float(view%4)*.3f;
        const auto frame=prepare(c,catalogue);
        assert(usable(&frame,catalogue,c,catalogue->opaque.size(),catalogue->boxes.size()));
        for(size_t i=0;i<frame.opaque.size();++i){assert(bool(frame.opaque[i])==legacy(catalogue->opaque[i],c));++comparisons;}
        for(size_t i=0;i<frame.boxes.size();++i){assert(bool(frame.boxes[i])==legacy(catalogue->boxes[i],c));++comparisons;}
        Camera moved=c;moved.eye.x+=.125f;
        assert(!usable(&frame,catalogue,moved,frame.opaque.size(),frame.boxes.size()));
        auto sameCounts=std::make_shared<Catalogue>(*catalogue);
        assert(!usable(&frame,sameCounts,c,frame.opaque.size(),frame.boxes.size()));
        assert(!usable(&frame,catalogue,c,frame.opaque.size()+1,frame.boxes.size()));
        assert(!usable(nullptr,catalogue,c,frame.opaque.size(),frame.boxes.size()));
    }
    MovingVisibility moving;
    for(int i=0;i<500;++i){
        Camera c{};c.eye={p(rng),p(rng),p(rng)};
        c.f=norm(V{u(rng),u(rng),u(rng)});c.r=norm(cross(c.f,V{0,1,0}));c.u=norm(cross(c.r,c.f));
        c.tanHalf=.45f+float(i%9)*.13f;c.aspect=1.f+float(i%4)*.3f;
        const auto ref=prepare(c,catalogue);const auto candidate=moving.prepare(c,catalogue);
        assert(ref.opaque==candidate.opaque&&ref.boxes==candidate.boxes);
        if(m3d::zm006::enabled("CSE_WARP_ZMEMORY006_WORKING_SET")||m3d::zm006::enabled("CSE_WARP_ZMEMORY007_PERSISTENT"))assert(candidate.zMemory006WorkingSet);
    }
    // Same-size replacement must rebuild the persistent layout; no stale masks.
    auto replacement=std::make_shared<Catalogue>(*catalogue);
    for(auto& c:replacement->opaque){c.mn.x+=500.f;c.mx.x+=500.f;}
    Camera replacementCamera{};replacementCamera.f={0,0,1};replacementCamera.r={1,0,0};replacementCamera.u={0,1,0};replacementCamera.tanHalf=1.f;replacementCamera.aspect=1.77f;
    const auto replacementRef=prepare(replacementCamera,replacement);
    const auto replacementNew=moving.prepare(replacementCamera,replacement);
    assert(replacementNew.opaque==replacementRef.opaque&&replacementNew.boxes==replacementRef.boxes);
    Exchange exchange;
    std::atomic<bool> done{false};
    std::thread producer([&]{
        for(int i=0;i<10000;++i)exchange.publish(i%2?catalogue:nullptr);
        done=true;
    });
    while(!done.load()){auto snapshot=exchange.snapshot();assert(!snapshot||snapshot==catalogue);}
    producer.join();
    assert(exchange.snapshot()==catalogue);
    std::cout<<"LT2 visibility preparation PASS: "<<comparisons<<" exact comparisons\n";
}
