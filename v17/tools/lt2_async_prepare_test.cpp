#include "../lt2/latest_preparation.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <atomic>
#include <chrono>
#include <thread>
#include <iostream>

using namespace std::chrono_literals;
std::atomic<bool> blockJob{false},entered{false};
struct Work {
    int operator()(int k)const{
        if(k==10){entered.store(true);while(blockJob.load())std::this_thread::sleep_for(1ms);}
        if(k==99)throw 99;
        return k*2;
    }
};
using Queue=cse::lt2::LatestPreparation<int,int,Work>;
template<class Predicate> static void waitUntil(const Predicate& predicate){
    auto deadline=std::chrono::steady_clock::now()+2s;
    while(!predicate()&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(1ms);
    assert(predicate());
}
int main(){
    Queue q;
    q.submit(1);q.submit(1);
    waitUntil([&]{return q.counters().completed==1;});
    auto a=q.take(1);assert(a&&a->value==2&&q.counters().submitted==1);
    assert(!q.take(1));
    blockJob=true;q.submit(10);
    waitUntil([&]{return entered.load();});
    q.submit(11);q.submit(12);q.submit(13);
    blockJob=false;
    waitUntil([&]{return q.counters().completed==2;});
    auto b=q.take(13);assert(b&&b->value==26);
    entered=false;blockJob=true;q.submit(10);
    waitUntil([&]{return entered.load();});
    assert(!q.take(10)); // renderer never waits for a busy worker
    blockJob=false;q.submit(20);
    waitUntil([&]{return q.counters().completed==3;});
    assert(!q.take(21)); // exact-match guard; candidate discarded
    q.submit(30);waitUntil([&]{return q.counters().completed==4;});
    q.discard();assert(!q.take(30));
    q.submit(99);waitUntil([&]{return q.counters().failed==1;});q.submit(40);
    waitUntil([&]{return q.counters().completed==5;});
    auto c=q.take(40);assert(c&&c->value==80);
    assert(q.counters().discarded>=2&&q.counters().replaced>=3);
    q.shutdown();q.submit(50);assert(!q.take(50));
    std::cout<<"LT2 preparation mailbox PASS\n";
}
