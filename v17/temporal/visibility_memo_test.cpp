#include "visibility_memo.h"
#include <cassert>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>
struct Catalogue { unsigned seed; };
struct Frame { int camera; std::shared_ptr<const Catalogue> catalogue; std::vector<std::uint8_t> opaque,boxes; std::shared_ptr<int> optical; };
int main(){
    cse::temporal::VisibilityMemo<Frame,Catalogue> memo;
    int builds=0;
    auto same=[](int a,int b){return a==b;};
    auto reference=[](int c,const std::shared_ptr<const Catalogue>& p){
        Frame f{c,p,{},{},nullptr};
        if(p)for(unsigned i=0;i<256;++i){ f.opaque.push_back((i+c+p->seed)%3==0); f.boxes.push_back((i+c+p->seed)%7==0); }
        return f;
    };
    auto build=[&](int c,const std::shared_ptr<const Catalogue>& p){++builds;return reference(c,p);};
    std::shared_ptr<const Catalogue> owner=std::make_shared<Catalogue>(Catalogue{1});
    std::mt19937 rng(173); int cam=0,expected=0;
    for(int i=0;i<10000;++i){
        const int mode=int(rng()%5); bool change=i==0;
        if(mode==0){++cam;change=true;}
        if(mode==1){owner=std::make_shared<Catalogue>(Catalogue{static_cast<unsigned>(rng()%100u)});change=true;}
        expected+=change;
        auto got=memo.prepare(cam,owner,same,build); auto ref=reference(cam,owner);
        assert(got.catalogue==owner&&got.camera==cam&&got.opaque==ref.opaque&&got.boxes==ref.boxes&&!got.optical);
        got.optical=std::make_shared<int>(42); got.opaque[0]^=1;
    }
    assert(builds==expected);
    auto weak=std::weak_ptr<const Catalogue>(owner);owner.reset();assert(weak.expired());
    auto no=memo.prepare(cam,owner,same,build);assert(!no.catalogue&&no.opaque.empty());
    std::cout<<"PASS 10000 frames, "<<expected<<" builds, "<<10000-expected<<" cache hits\n";
}
