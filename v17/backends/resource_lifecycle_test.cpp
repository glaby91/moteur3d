#include "resource_lifecycle.h"
#include <iostream>
using namespace cse::v17render;
int main(){
    unsigned checks=0;
    for(int repeat=0;repeat<1000;++repeat){
        for(int a=-1;a<=6;++a)for(int b=-1;b<=6;++b){
            const auto x=resourceFamily(a),y=resourceFamily(b);
            const auto p=releaseOnSwitch(x,y);
            if(p.dx!=(x!=y&&x==ResourceFamily::DxRaster)||
               p.compute!=(x!=y&&x==ResourceFamily::Compute)||
               p.vulkan!=(x!=y&&x==ResourceFamily::Vulkan))return 1;
            ++checks;
        }
    }
    static_assert(resourceFamily(4)==resourceFamily(6));
    static_assert(!releaseOnSwitch(resourceFamily(4),resourceFamily(6)).dx);
    std::cout<<checks<<" resource transition cases passed\n";
}
