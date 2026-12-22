#include "temporal_pipeline.h"
#include "visibility_memo.h"
#include <cassert>
#include <stdexcept>
#include <vector>
#include <iostream>
using namespace cse::temporal;
struct Value {
    int n; static bool fail;
    Value(int v):n(v){}
    Value(const Value& v):n(v.n){if(fail)throw std::runtime_error("copy");}
};
bool Value::fail=false;
struct CameraMeta{int pose,other;};
struct Catalogue{};
struct Frame {CameraMeta camera;std::shared_ptr<const Catalogue> catalogue;std::vector<unsigned char> opaque,boxes;std::shared_ptr<int> optical;};
int main(){
    Key k{1,2,3,4,5,6,7,8,9,1920,1080}; Entry e{k,10,true}; auto moved=k;++moved.pose;
    ExactCache<Value,1> cache;cache.put(e,Value{7});assert(!cache.get(moved,11,2,Scope::WorldInvariant));
    auto world=e;world.scope=Scope::WorldInvariant;cache.put(world,Value{8});assert(cache.get(moved,11,2,Scope::WorldInvariant)->n==8);
    assert(!cache.get(moved,11,2,Scope::ViewDependent));assert(!exactLighting(world,moved,11,2,Surface::Specular,true));
    Value::fail=true;auto changed=k;++changed.content;try{cache.put(Entry{changed,11,true},Value{9});assert(false);}catch(const std::runtime_error&){}
    assert(!cache.get(k,11,2,Scope::ViewDependent));assert(!cache.get(changed,11,2,Scope::ViewDependent));
    assert(classify(e,k,11,2,static_cast<Scope>(99))==Decision::Recompute);
    assert(!exactLighting(e,k,11,2,static_cast<Surface>(99),true));
    VisibilityMemo<Frame,Catalogue> memo;std::shared_ptr<const Catalogue> owner=std::make_shared<Catalogue>();int builds=0;
    auto same=[](CameraMeta a,CameraMeta b){return a.pose==b.pose;};
    auto build=[&](CameraMeta c,const auto& p){++builds;return Frame{c,p,{1},{0},nullptr};};
    auto a=memo.prepare(CameraMeta{1,2},owner,same,build);auto b=memo.prepare(CameraMeta{1,3},owner,same,build);
    assert(a.camera.other==2&&b.camera.other==3&&builds==1);
    std::cout<<"PASS provenance, failed copy, invalid enums and camera metadata\n";
}
