#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_texture_mip_policy.h"
#include <vector>
#include <cstdio>
struct Level { unsigned size; };
int main(){
    std::size_t cases=0;
    for(unsigned src=64;src<=2048;src*=2){
        std::vector<Level> chain;
        for(unsigned n=src;n;n/=2)chain.push_back({n});
        for(unsigned dst=64;dst<=2048;dst*=2)
            for(unsigned n=dst;n;n/=2){
                const auto i=m3d::texture_mip::sourceIndex(chain,n);
                if(i>=chain.size()||chain[i].size!=(src<n?src:n)){
                    std::fprintf(stderr,"Mip mismatch source %u target %u\n",src,n);return 1;
                }
                ++cases;
            }
    }
    std::printf("PASS: %zu heterogeneous mip selections\n",cases);
    return 0;
}
