#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../engine/render/temporal_contract.h"
#include "../../v17/temporal/temporal_core.h"
#include "../../v17/temporal/visibility_memo.h"
#include <cassert>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using namespace cse::warp::temporal;
struct Catalogue { unsigned value=0; };
struct Camera { int pose=0,other=0; };
struct Frame {
    Camera camera;
    std::shared_ptr<const Catalogue> catalogue;
    std::vector<unsigned char> opaque,boxes;
    std::shared_ptr<int> optical;
};
int main(){
    const Key key{1,2,3,4,5,6,7,8,9,1920,1080};
    const Entry reference{key,10,true};
    assert(classify(reference,key,11,2,Scope::ViewDependent)==Decision::ExactReuse);
    auto moved=key;++moved.pose;
    assert(classify(reference,moved,11,2,Scope::ViewDependent)==Decision::RevalidateCandidate);
    auto world=reference;world.scope=Scope::WorldInvariant;
    assert(classify(world,moved,11,2,Scope::WorldInvariant)==Decision::ExactReuse);
    assert(classify(world,moved,11,2,Scope::ViewDependent)==Decision::RevalidateCandidate);
    assert(classify(reference,key,9,2,Scope::ViewDependent)==Decision::Recompute);
    assert(classify(reference,key,13,2,Scope::ViewDependent)==Decision::Recompute);
    assert(classify(reference,key,12,2,Scope::ViewDependent)==Decision::ExactReuse);
    auto synthetic=reference;synthetic.reference=false;
    assert(classify(synthetic,key,11,2,Scope::ViewDependent)==Decision::Recompute);
    std::mt19937 rng(18064);
    std::uint64_t Key::* fields[]={&Key::session,&Key::scene,&Key::geometry,&Key::material,
        &Key::lighting,&Key::object,&Key::content,&Key::projection};
    for(unsigned i=0;i<10000;++i) {
        auto changed=key; ++(changed.*fields[rng()%8]);
        assert(classify(reference,changed,11,2,Scope::WorldInvariant)==Decision::Recompute);
    }
    Budget budget{100,0};
    assert(budget.reserve(99)&&!budget.reserve(2)&&budget.reserve(1)&&!budget.reserve(UINT64_MAX));
    assert(optionalBudget(100,70,10)==20&&optionalBudget(100,110,1)==0);

    VisibilityMemo<Frame,Catalogue> memo;
    auto owner=std::make_shared<const Catalogue>(Catalogue{1});
    auto same=[](Camera a,Camera b){return a.pose==b.pose;};
    unsigned builds=0;
    auto build=[&](Camera c,const auto& cat){
        ++builds;
        return Frame{c,cat,std::vector<unsigned char>(64,1),std::vector<unsigned char>(32,0),
                     std::make_shared<int>(17)};
    };
    bool hit=false;
    auto a=memo.prepare(Camera{1,2},owner,same,build,&hit);
    assert(!hit&&builds==1);
    a.opaque[0]=0;
    auto b=memo.prepare(Camera{1,3},owner,same,build,&hit);
    assert(hit&&builds==1&&b.camera.other==3&&b.opaque[0]==1&&!b.optical);
    owner=std::make_shared<const Catalogue>(Catalogue{1});
    memo.prepare(Camera{1,3},owner,same,build,&hit);
    assert(!hit&&builds==2);
    a={};b={};
    std::weak_ptr<const Catalogue> weak=owner;
    owner.reset();
    assert(weak.expired());
    std::puts("Temporal contract, 10000 invalidations, bounded visibility reuse: OK");
}
