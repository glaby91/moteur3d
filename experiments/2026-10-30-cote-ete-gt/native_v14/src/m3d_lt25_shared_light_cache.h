#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
namespace m3d::escargot_gpu::lt25 {
// This key is specific to sourceIllumination / zShadow005Depth in ZE2.
// Any change to their dependencies must update this contract.
struct LightInputs {
    std::array<float,276> values{};
    bool valid=false;
    template<class CB> static LightInputs from(const CB& cb){
        LightInputs k; std::size_t n=0;
        auto append=[&](const auto& a){for(float x:a)k.values[n++]=x;};
        append(cb.light);append(cb.shadowBase);k.values[n++]=cb.shadowSpan;
        append(cb.shadowRight);k.values[n++]=cb.shadowDist;
        append(cb.shadowUp);k.values[n++]=cb.shadowSize;
        append(cb.zShadowDirection);k.values[n++]=cb.zShadowDualUp[3];
        for(const auto& m:cb.materialDiffuse)k.values[n++]=m[3];
        k.valid=n==k.values.size();for(float x:k.values)k.valid=k.valid&&std::isfinite(x);
        return k;
    }
};
struct LightKey {
    LightInputs inputs; std::uint64_t shadowRevision=0;
    const void* source=nullptr; const void* shadow=nullptr; const void* context=nullptr;
    bool valid()const{return inputs.valid&&source&&context&&shadowRevision&&shadow;}
    bool matches(const LightKey& b)const{
        return valid()&&b.valid()&&shadowRevision==b.shadowRevision&&source==b.source&&shadow==b.shadow&&context==b.context&&
            std::memcmp(inputs.values.data(),b.inputs.values.data(),sizeof(float)*inputs.values.size())==0;
    }
};
// One exact CPU plan snapshot and one resident GPU result. Single render thread.
// GPU key is committed only after successful dispatch submission on the same context.
template<class Block> class LightMemo {
    std::vector<Block> input_;
    bool planValid_=false, gpuValid_=false;
    LightKey gpu_{};
public:
    void invalidate(){planValid_=gpuValid_=false;input_.clear();}
    void invalidateGpu(){gpuValid_=false;}
    template<class Plan> bool prepare(Plan& plan,const std::vector<Block>& blocks,bool& reused){
        reused=false;
        if(planValid_&&input_.size()==blocks.size()){
            std::size_t i=0;
            while(i<blocks.size()&&input_[i].first==blocks[i].first&&input_[i].count==blocks[i].count)++i;
            if(i==blocks.size()){reused=true;return true;}
        }
        invalidate();
        if(!plan.build(blocks))return false;
        try{input_=blocks;planValid_=true;}catch(...){invalidate();}
        return true;
    }
    bool gpuHit(const LightKey& k,bool samePlan)const{return samePlan&&planValid_&&gpuValid_&&gpu_.matches(k);}
    void commit(const LightKey& k){gpuValid_=planValid_&&k.valid();gpu_=k;}
};
}
