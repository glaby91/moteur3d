#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>
namespace m3d::zm006 {
inline bool enabled(const char* key) noexcept {const char* v=std::getenv(key);return v&&std::strcmp(v,"1")==0;}
// Compare authored mip chains bit-for-bit before staging. Hash is only a
// candidate filter; equality always checks every level and texel.
template<class Chain> uint64_t hashChain(const Chain& a) noexcept {
    uint64_t h=1469598103934665603ull;
    auto mix=[&](uint64_t x){h=(h^x)*1099511628211ull;};
    mix(a.size());for(const auto& l:a){mix(l.size);mix(l.p.size());for(auto x:l.p)mix(x);}
    return h;
}
template<class Chain> bool equalChain(const Chain& a,const Chain& b) noexcept {
    if(a.size()!=b.size())return false;
    for(size_t i=0;i<a.size();++i)if(a[i].size!=b[i].size||a[i].p!=b[i].p)return false;
    return true;
}
template<class Materials,class Get> std::vector<uint32_t> representatives(const Materials& materials,Get get){
    std::vector<uint32_t> rep(materials.size());std::vector<uint64_t> hashes(materials.size());
    for(uint32_t i=0;i<materials.size();++i){
        rep[i]=i;const auto& a=get(materials[i]);if(a.empty())continue;
        hashes[i]=hashChain(a);
        for(uint32_t j=0;j<i;++j)if(rep[j]==j&&hashes[j]==hashes[i]&&equalChain(a,get(materials[j]))){rep[i]=j;break;}
    }
    return rep;
}
} // namespace m3d::zm006
