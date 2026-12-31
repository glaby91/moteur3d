#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_shadow_upload_rows.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

using namespace m3d::shadow_upload;
int main(){
    std::mt19937 rng(18064);
    unsigned full=0,partial=0,unchanged=0;
    for(unsigned pass=0;pass<5000;++pass) {
        const int width=1+int(rng()%47),height=4+int(rng()%80);
        const size_t total=size_t(width)*height,split=size_t(rng()%(total+1));
        std::vector<float> first(split),second(total-split-size_t(0));
        if(pass%7==0&&!second.empty())second.resize(second.size()-1);
        for(auto& x:first)x=float(rng()%1000);
        for(auto& x:second)x=float(rng()%1000);
        if(first.empty()&&second.empty())first.push_back(1.f);
        std::vector<float> previous=first;
        previous.insert(previous.end(),second.begin(),second.end());
        const auto initial=previous;
        const unsigned changes=pass%11;
        for(unsigned j=0;j<changes;++j){
            const auto idx=size_t(rng()%previous.size());
            if(idx<first.size())first[idx]+=1.f;
            else second[idx-first.size()]+=1.f;
        }
        const auto p=plan(width,height,first,second,previous);
        p.mode==Mode::Full?++full:p.mode==Mode::Partial?++partial:++unchanged;
        std::vector<float> expected(size_t(width)*height,-1.f),actual=expected;
        auto fill=[&](const std::vector<float>& values,size_t off){
            std::copy(values.begin(),values.end(),expected.begin()+off);
        };
        fill(first,0);fill(second,first.size());
        std::copy(initial.begin(),initial.end(),actual.begin());
        const auto apply=[&](Rows r){
            assert(r.first>=0&&r.first<r.last&&r.last<=height);
            copyRows(actual.data()+size_t(r.first)*width,width,r,first,second,-1.f);
            std::vector<uint16_t> compact(size_t(r.last-r.first)*width);
            writeRows(compact.data(),width,r,first,second,uint16_t(65535),[](float x){return uint16_t(x);});
            for(size_t i=0;i<compact.size();++i) {
                const size_t j=size_t(r.first)*width+i;
                const auto expected=j<first.size()?uint16_t(first[j]):
                    j<first.size()+second.size()?uint16_t(second[j-first.size()]):uint16_t(65535);
                assert(compact[i]==expected);
            }
        };
        if(p.mode==Mode::Full)apply({0,height});
        else if(p.mode==Mode::Partial)for(size_t i=0;i<p.count;++i)apply(p.rows[i]);
        // Padding is not part of the cached input, and is unchanged by partial updates.
        assert(std::memcmp(actual.data(),expected.data(),actual.size()*sizeof(float))==0);
        rememberRows(width,first,second,previous,p);
        std::vector<float> flattened=first;flattened.insert(flattened.end(),second.begin(),second.end());
        assert(previous==flattened);
    }
    std::vector<float> a(64,0.f),b,previous=a;
    a[0]=-0.f;
    assert(plan(8,8,a,b,previous).mode==Mode::Partial);
    a[0]=std::numeric_limits<float>::quiet_NaN();previous=a;
    assert(plan(8,8,a,b,previous).mode==Mode::Unchanged);
    assert(plan(0,8,a,b,previous).mode==Mode::Full);
    assert(plan(8,7,a,b,previous).mode==Mode::Full);
    assert(full&&partial&&unchanged);
    std::printf("5000 shadow updates: %u full, %u partial, %u unchanged; byte parity OK\n",full,partial,unchanged);
}
