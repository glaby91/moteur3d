#include "temporal_core.h"
#include <cassert>
#include <iostream>
#include <random>
using namespace cse::temporal;
int main(){
    Key k{1,2,3,4,5,6,7,8,9,1920,1080}; Entry e{k,10,true};
    auto d=[&](Key a,Scope s=Scope::ViewDependent){return classify(e,a,11,2,s);};
    assert(d(k)==Decision::ExactReuse);
    auto p=k; ++p.pose;
    assert(d(p)==Decision::RevalidateCandidate);
    assert(d(p,Scope::WorldInvariant)==Decision::RevalidateCandidate);
    auto world=e; world.scope=Scope::WorldInvariant;
    assert(classify(world,p,11,2,Scope::WorldInvariant)==Decision::ExactReuse);
    assert(classify(world,p,11,2,Scope::ViewDependent)==Decision::RevalidateCandidate);
    assert(classify(e,k,9,2,Scope::ViewDependent)==Decision::Recompute);
    assert(classify(e,k,13,2,Scope::ViewDependent)==Decision::Recompute);
    assert(classify(e,k,12,2,Scope::ViewDependent)==Decision::ExactReuse);
    auto fake=e; fake.reference=false;
    assert(classify(fake,k,11,2,Scope::ViewDependent)==Decision::Recompute);
    auto zero=k; zero.session=0; assert(d(zero)==Decision::Recompute);
    std::uint64_t Key::* fields[]={&Key::session,&Key::scene,&Key::geometry,&Key::material,
        &Key::lighting,&Key::object,&Key::content,&Key::projection};
    std::mt19937 rng(173);
    for(int i=0;i<10000;++i){
        auto a=k; auto field=fields[rng()%8]; a.*field+=1+rng();
        assert(d(a)==Decision::Recompute);
        assert(d(a,Scope::WorldInvariant)==Decision::Recompute);
    }
    auto resized=k; ++resized.width; assert(d(resized)==Decision::Recompute);
    resized=k; ++resized.height; assert(d(resized)==Decision::Recompute);
    std::cout<<"PASS: 10000 randomized invalidations, 20000 decisions plus edge cases\n";
}
