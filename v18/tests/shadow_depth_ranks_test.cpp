#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zshadow004.h"
#include <algorithm>
#include <random>
#include <utility>
#include <vector>

int main(){
    using namespace m3d;
    std::mt19937 random(277);
    for(const auto dims: {std::pair<int,int>{63,71},{96,64},{9,13}}){
        ShadowMap map;
        map.width=dims.first;map.size=dims.second;map.span=30.f;
        const int w=map.width,h=map.size,tw=(w+3)/4,th=(h+3)/4;
        map.d.resize(size_t(w)*h);
        for(auto& d:map.d)d=float(random()%1000)/100.f;
        zshadow004::DepthRankCache incremental;
        zshadow004::updateDepthRanks(map,nullptr,incremental);
        for(int pass=0;pass<50;++pass){
            std::vector<uint8_t> dirty(size_t(tw)*th,0);
            const unsigned edits=1+random()%3;
            for(unsigned k=0;k<edits;++k){
                const int x=int(random()%w),y=int(random()%h);
                const int x1=std::min(w,x+1+int(random()%8)),y1=std::min(h,y+1+int(random()%8));
                for(int j=y;j<y1;++j)for(int i=x;i<x1;++i){
                    map.d[size_t(j)*w+i]=float(random()%1000)/100.f;
                    dirty[size_t(j/4)*tw+i/4]=1;
                }
            }
            zshadow004::updateDepthRanks(map,&dirty,incremental);
            zshadow004::DepthRankCache full;
            zshadow004::updateDepthRanks(map,nullptr,full);
            if(incremental.ranks!=full.ranks)return 1;
        }
    }
    return 0;
}
