#include "../../engine/scene/draw_change_journal.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using cse::warp::scene::DrawChangeJournal;

#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#x); return 1; } } while(false)

static int test() {
    constexpr size_t count=8192;
    DrawChangeJournal journal(97,7);
    std::vector<uint64_t> revisions(count,1);
    journal.reset(count,1);
    std::mt19937 rng(18072);
    for(uint64_t revision=2;revision<3000;++revision) {
        const size_t writes=1+rng()%180;
        for(size_t j=0;j<writes;++j) {
            const size_t i=rng()%count;
            revisions[i]=revision;
            journal.record(i,revision);
            if((rng()&7)==0)journal.record(i,revision);
        }
        for(const auto since: {revision,revision-1,revision>5?revision-5:0,
                                revision>30?revision-30:0,uint64_t(0)}) {
            DrawChangeJournal::QueryStats stats;
            auto got=journal.since(since,revision,[&](size_t i){return revisions[i];},&stats);
            std::sort(got.begin(),got.end());
            std::vector<size_t> expected;
            for(size_t i=0;i<count;++i)if(revisions[i]>since)expected.push_back(i);
            CHECK(got==expected);
            if(stats.fullScan)CHECK(stats.visited==count);
        }
    }
    // A single oversized revision invalidates that entire revision.
    journal.reset(100,10);revisions.assign(100,10);
    for(size_t i=0;i<100;++i){revisions[i]=11;journal.record(i,11);}
    DrawChangeJournal::QueryStats stats;
    auto all=journal.since(10,11,[&](size_t i){return revisions[i];},&stats);
    CHECK(stats.fullScan && all.size()==100);
    revisions[3]=12;journal.record(3,12);
    auto one=journal.since(11,12,[&](size_t i){return revisions[i];},&stats);
    CHECK(!stats.fullScan && stats.visited==1 && one==std::vector<size_t>{3});
    journal.reset(0,1);
    CHECK(journal.since(1,1,[](size_t){return uint64_t(1);}).empty());
    std::puts("Draw change journal: randomized revisions, duplicates and expiry OK");
    return 0;
}

static int benchmark(const char* output) {
    using Clock=std::chrono::steady_clock;
    constexpr size_t n=1000000,queries=500;
    std::ofstream out(output);
    if(!out)return 2;
    out<<"items,historical,changes_per_revision,queries,old_ms,new_ms,visited_old,visited_new,checksum\n";
    for(size_t historical: {size_t(10000),size_t(100000),size_t(900000)}) {
        for(size_t changed: {size_t(8),size_t(512)}) {
            std::vector<uint64_t> revisions(n,1);
            std::vector<size_t> oldIndices(historical);
            std::iota(oldIndices.begin(),oldIndices.end(),0);
            DrawChangeJournal journal;
            journal.reset(n,1);
            // Old implementation keeps the set of all indices ever changed.
            for(size_t i=0;i<historical;++i)revisions[i]=2;
            for(size_t q=0;q<queries;++q) {
                for(size_t j=0;j<changed;++j) {
                    const size_t i=(q*changed+j)%historical;
                    revisions[i]=q+3;
                    journal.record(i,q+3);
                }
            }
            uint64_t oldSum=0,newSum=0,visited=0;
            const uint64_t since=queries+1,current=queries+2;
            auto start=Clock::now();
            for(size_t q=0;q<queries;++q)
                for(auto i:oldIndices)if(revisions[i]>since)oldSum+=i+1;
            const double before=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            start=Clock::now();
            for(size_t q=0;q<queries;++q) {
                DrawChangeJournal::QueryStats stats;
                auto indices=journal.since(since,current,[&](size_t i){return revisions[i];},&stats);
                visited+=stats.visited;
                for(auto i:indices)newSum+=i+1;
            }
            const double after=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            if(oldSum!=newSum)return 1;
            out<<n<<','<<historical<<','<<changed<<','<<queries<<','<<before<<','<<after<<','
               <<historical*queries<<','<<visited<<','<<newSum<<'\n';
        }
    }
    return out?0:2;
}

int main(int argc,char** argv) {
    if(argc==3 && std::string(argv[1])=="--benchmark")return benchmark(argv[2]);
    return test();
}
