#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../backends/cpu_executor.h"
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <vector>

using cse::warp::v18backends::cpu::Executor;
int main() {
    Executor executor;
    std::vector<unsigned> values(10003);
    for(unsigned iteration=0;iteration<200;++iteration) {
        auto work=[&](size_t i){values[i]=unsigned(i)*7u+iteration;};
        const auto result=executor.run(values.size(),1+iteration%4,work,true);
        assert(result.tasks==values.size() && result.lanes>=1 && result.lanes<=4);
        size_t count=0;for(auto n:result.tasksPerLane)count+=n;
        assert(count==values.size());
        for(size_t i=0;i<values.size();++i)assert(values[i]==unsigned(i)*7u+iteration);
    }
    for(unsigned lanes=1;lanes<=4;++lanes) {
        bool caught=false;
        auto work=[](size_t i){if(i==17)throw std::runtime_error("expected");};
        try { executor.run(100,lanes,work); } catch(const std::runtime_error&) {caught=true;}
        assert(caught);
        auto reuse=[&](size_t i){values[i]=42;};
        executor.run(values.size(),lanes,reuse);
        for(auto n:values)assert(n==42);
    }
    auto unused=[](size_t){assert(false);};
    assert(executor.run(0,4,unused).tasks==0);
    std::puts("CPU executor serial/parallel, exception and reuse: OK");
}
