#include "../escargot/ze2_temporal.h"
#include <cassert>
#include <limits>

int main(){
    using m3d::escargot::ze2::holdSources;
    for(unsigned id=0;id<1024;++id){
        auto valid=[&](float travel){
            return holdSources(travel,14.f,.003f,.59f,5,1366,id);
        };
        assert(valid(.04f));
        assert(!valid(.2f));
        assert(!valid(std::numeric_limits<float>::quiet_NaN()));
        assert(!holdSources(.04f,14.f,0,.59f,13,1366,id));
        assert(!holdSources(.04f,14.f,.1f,.59f,5,1366,id));
        assert(!holdSources(.04f,.05f,0,.59f,5,1366,id));
        float anchor=0;
        for(int k=1;k<1000;++k){
            const float pos=k*.002f;
            if(!valid(pos-anchor))anchor=pos;
            assert(pos-anchor<=.18f);
        }
        assert(anchor>1.8f);
    }
}
