#include "working_set.h"
#include <chrono>
#include <iostream>
#include <random>
#include <string>
using namespace warp::zm006;
void require(bool b,const char* why){if(!b)throw std::runtime_error(why);}
uint64_t work(uint32_t id,const std::vector<View>& v,const std::vector<uint64_t>& deps){
    uint64_t h=1469598103934665603ull^id;
    for(auto x:deps)h=(h^x)*1099511628211ull;
    for(auto x:v)for(size_t k=0;k<x.bytes;++k)h=(h^x.data[k])*1099511628211ull;
    return h;
}
int main(int argc,char** argv){
    const int passes=argc>1?std::stoi(argv[1]):500;
    if(passes<1||passes>5000) return 2;
    std::mt19937 rng(6009);
    size_t total=0,fallback=0,groups=0;uint64_t checksum=0;
    for(int pass=0;pass<passes;++pass){
        std::vector<std::vector<uint8_t>> data(96);
        std::vector<Resource> r;
        for(size_t i=0;i<data.size();++i){
            auto& d=data[i];d.resize(8+rng()%1024);
            for(auto& b:d)b=uint8_t(rng());
            r.push_back({Kind(i%8),d.data(),d.size(),i%7==0});
        }
        std::vector<Job> jobs;
        for(uint32_t i=0;i<120;++i){
            int x=int(rng()%1920),y=int(rng()%1080);
            Job j{{x,y,x+16,y+16},{},{}};
            for(unsigned k=0;k<8;++k)j.reads.push_back(rng()%r.size());
            if(i){j.after.push_back(rng()%i);if(i>2){auto p=rng()%i;if(p!=j.after[0])j.after.push_back(p);}}
            jobs.push_back(std::move(j));
        }
        // IDs no longer imply execution order; include dependencies from other tiles.
        std::vector<uint32_t> perm(jobs.size()),inv(jobs.size());
        for(uint32_t i=0;i<perm.size();++i)perm[i]=i;
        std::shuffle(perm.begin(),perm.end(),rng);
        for(uint32_t i=0;i<perm.size();++i)inv[perm[i]]=i;
        std::vector<Job> shuffled;for(auto old:perm){auto j=jobs[old];for(auto& p:j.after)p=inv[p];shuffled.push_back(j);}
        std::vector<uint64_t> expected(jobs.size());
        for(uint32_t old=0;old<jobs.size();++old){
            auto id=inv[old];std::vector<View> v;std::vector<uint64_t> deps;
            for(auto x:shuffled[id].reads)v.push_back({r[x].data,r[x].bytes});
            for(auto p:shuffled[id].after)deps.push_back(expected[p]);
            expected[id]=work(id,v,deps);
        }
        for(bool packing:{false,true}){
            Config c;c.budget=(pass%5==0?4096:32768);c.scratch=512;c.pack=packing;
            Stats s;std::vector<uint8_t> done(jobs.size());
            auto got=run(r,shuffled,c,[&](uint32_t id,const auto& v,const auto& dep,auto& scratch){
                require(!done[id],"duplicate execution");
                for(auto p:shuffled[id].after)require(done[p],"early execution");
                require(scratch.size()==c.scratch,"scratch");
                for(size_t k=0;k<v.size();++k){
                    auto rr=r[shuffled[id].reads[k]];
                    require(v[k].bytes==rr.bytes&&std::memcmp(v[k].data,rr.data,rr.bytes)==0,"payload changed");
                    if(rr.shared||!packing)require(v[k].data==rr.data,"canonical copied");
                    else if(v[k].data!=rr.data)require(reinterpret_cast<uintptr_t>(v[k].data)%64==0,"alignment");
                }
                done[id]=1;return work(id,v,dep);
            },s);
            require(got==expected&&s.executed==jobs.size()&&s.peakCharged<=c.budget,"parity/budget");
            for(auto h:got)checksum^=h+uint64_t(pass);
            total+=s.executed;fallback+=s.fallback;groups+=s.groups;
        }
    }
    Config c;Stats s;uint8_t data=7;
    std::vector<Resource> r{{Kind::triangle,&data,1,false}};
    std::vector<Job> cycle{{{0,0,1,1},{0},{1}},{{1,0,2,1},{0},{0}}};
    int calls=0;
    auto cb=[&](auto,const auto&,const auto&,auto&)->uint64_t{++calls;return 0;};
    bool rejected=false;try{run(r,cycle,c,cb,s);}catch(const std::invalid_argument&){rejected=true;}
    require(rejected&&!calls,"cycle must reject before execution");
    cycle[0].after.clear();rejected=false;
    try{run(r,cycle,c,[&](auto id,const auto&,const auto&,auto&)->uint64_t{++calls;if(id==0)throw std::runtime_error("fail");return 0;},s);}
    catch(const std::runtime_error&){rejected=true;}
    require(rejected&&calls==1,"failure released successor");
    cycle[0].reads={999};calls=0;rejected=false;
    try{run(r,cycle,c,cb,s);}catch(const std::invalid_argument&){rejected=true;}
    require(rejected&&!calls,"invalid resource");
    std::cout<<"passes="<<passes<<" executions="<<total<<" fallback="<<fallback<<" groups="<<groups<<" parity=OK dependency_order=OK failure=OK checksum="<<checksum<<"\n";
}
