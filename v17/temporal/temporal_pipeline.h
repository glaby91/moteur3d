#pragma once
#include "visibility_region.h"
#include "temporal_core.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <limits>
namespace cse::temporal {
namespace region {
using Box=std::array<Interval,3>;
inline Interval product(Interval a,Interval b){
    const std::array<float,4> v{a.lo*b.lo,a.lo*b.hi,a.hi*b.lo,a.hi*b.hi};
    for(float x:v)if(!std::isfinite(x))return {NAN,NAN};
    return {*std::min_element(v.begin(),v.end()),*std::max_element(v.begin(),v.end())};
}
inline Box box(Vec p,float d){return {{{p.x-d,p.x+d},{p.y-d,p.y+d},{p.z-d,p.z+d}}};}
inline bool in(Vec p,const Box& b){return finite(b[0])&&finite(b[1])&&finite(b[2])&&p.x>=b[0].lo&&p.x<=b[0].hi&&p.y>=b[1].lo&&p.y<=b[1].hi&&p.z>=b[2].lo&&p.z<=b[2].hi;}
inline Interval dotbox(const Box& a,const Box& b){return add(add(product(a[0],b[0]),product(a[1],b[1])),product(a[2],b[2]));}
struct MotionRegion {
    Camera anchor; Box eye,f,r,u;
    static MotionRegion around(Camera c,float translation,float basis){return {c,box(c.eye,translation),box(c.f,basis),box(c.r,basis),box(c.u,basis)};}
    bool contains(Camera c)const{return c.h==anchor.h&&c.v==anchor.v&&in(c.eye,eye)&&in(c.f,f)&&in(c.r,r)&&in(c.u,u);}
};
inline Result classify(Sphere s,const MotionRegion& a){
    const auto c=a.anchor;
    if(!a.contains(c)||!std::isfinite(s.radius)||s.radius<0||!std::isfinite(c.h)||!std::isfinite(c.v)||c.h<=0||c.v<=0)return Result::Uncertain;
    const Box q{{sub(point(s.center.x),a.eye[0]),sub(point(s.center.y),a.eye[1]),sub(point(s.center.z),a.eye[2])}};
    const auto z=dotbox(q,a.f),x=absval(dotbox(q,a.r)),y=absval(dotbox(q,a.u));
    const auto near=add(z,point(s.radius)),far=sub(z,point(s.radius));
    const auto h=add(mul(z,c.h),point(s.radius*std::sqrt(1.f+c.h*c.h))),v=add(mul(z,c.v),point(s.radius*std::sqrt(1.f+c.v*c.v)));
    if(!finite(z)||!finite(x)||!finite(y)||!finite(near)||!finite(far)||!finite(h)||!finite(v))return Result::Uncertain;
    if(near.hi<.08f||far.lo>10000.f||x.lo>h.hi||y.lo>v.hi)return Result::Outside;
    if(near.lo>=.08f&&far.hi<=10000.f&&x.hi<=h.lo&&y.hi<=v.lo)return Result::Inside;
    return Result::Uncertain;
}
}
// Caller supplies complete dependency tokens and only stores genuine results.
// Direct mapped, bounded, no allocation or collision-based acceptance.
template<class Value,std::size_t N> class ExactCache {
    static_assert(N>0,"nonempty cache");
    struct Slot { Entry entry; Value value; };
    std::array<std::optional<Slot>,N> slots_{};
    static std::size_t index(const Key& k){return std::size_t((k.object*11400714819323198485ull)^k.content)%N;}
public:
    const Value* get(const Key& k,std::uint64_t frame,std::uint64_t age,Scope scope)const{
        const auto& s=slots_[index(k)];return s&&classify(s->entry,k,frame,age,scope)==Decision::ExactReuse?&s->value:nullptr;
    }
    void put(Entry e,const Value& v){if(e.reference&&e.frame&&valid(e.key)){
        auto& slot=slots_[index(e.key)]; slot.reset();
        slot.emplace(Slot{e,v});
    }}
    void clear(){for(auto& s:slots_)s.reset();}
};
// No optical approximation: moving/specular/transparent pixels require an
// independent genuine reference; a candidate is never an exact hit.
enum class Surface { Diffuse, Specular, Transparent, Unknown };
inline bool exactLighting(const Entry& e,const Key& k,std::uint64_t frame,std::uint64_t age,Surface s,bool worldInvariant){
    if(s!=Surface::Diffuse&&s!=Surface::Specular&&s!=Surface::Transparent)return false;
    return classify(e,k,frame,age,s==Surface::Diffuse&&worldInvariant?Scope::WorldInvariant:Scope::ViewDependent)==Decision::ExactReuse;
}
// Tile dependencies must cover all inputs and the complete footprint, including
// neighbours/secondary rays. Missing data, reactive or synthetic => dirty.
struct Tile { Entry entry; bool complete=false,reactive=true; };
inline bool dirty(const Tile& t,const Key& k,std::uint64_t frame,std::uint64_t age){
    return !t.complete||t.reactive||classify(t.entry,k,frame,age,Scope::ViewDependent)!=Decision::ExactReuse;
}
// Budget only optional preparation. Mandatory rendering never capped or skipped.
struct Budget { std::uint64_t limit=0,used=0; bool reserve(std::uint64_t n){if(used>limit||n>limit-used)return false;used+=n;return true;} };
inline std::uint64_t optionalBudget(std::uint64_t target,std::uint64_t mandatory,std::uint64_t safety){
    if(mandatory>=target)return 0;
    const auto remain=target-mandatory;return safety>=remain?0:remain-safety;
}
}
