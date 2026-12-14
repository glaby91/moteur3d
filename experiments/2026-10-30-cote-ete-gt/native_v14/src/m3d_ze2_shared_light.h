#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace m3d::escargot_gpu {
// Logical draw records are never mutated. Upper bits of the temporary
// count field encode a one-based triangle offset into this frame's light buffer.
template<class Block> struct SharedLightPlan {
    std::vector<uint32_t> lookup;
    std::vector<Block> records;
    uint32_t unique=0,saved=0,groups=0;
    bool build(const std::vector<Block>& input){
        unique=saved=groups=0;
        records.clear();
        if(input.size()<2||input.size()>120000)return false;
        uint32_t capacity=4;
        while(capacity<input.size()*2)capacity*=2;
        lookup.assign(capacity,0);
        records.reserve(input.size()+input.size()/2);
        records.assign(input.begin(),input.end());
        uint32_t triangles=0;
        for(uint32_t i=0;i<input.size();++i){
            const auto b=input[i];
            if(!b.count||b.count>32||b.count>120000-triangles)return false;
            triangles+=b.count;
            uint32_t hash=b.first*2654435761u+b.count;
            hash^=hash>>16;
            uint32_t slot=hash&(capacity-1);
            while(lookup[slot]){
                const auto j=lookup[slot]-1;
                if(input[j].first==b.first&&input[j].count==b.count){
                    if(records[j].count==b.count){
                        records[j].count|=(unique+1u)<<6;
                        records.push_back(records[j]);
                        unique+=b.count;
                        ++groups;
                    }
                    records[i].count=records[j].count;
                    saved+=b.count;
                    break;
                }
                slot=(slot+1)&(capacity-1);
            }
            if(!lookup[slot])lookup[slot]=i+1;
        }
        // Avoid dispatch and synchronization when reuse is marginal.
        return saved>=1024 && saved*10>=triangles;
    }
};
}
