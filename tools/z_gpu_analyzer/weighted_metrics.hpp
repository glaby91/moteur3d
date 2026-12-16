#pragma once
#include <cmath>
#include <cstdint>
namespace zgpu {
// Ratios from variable-duration reports must not be averaged with equal weights.
// Keep both time- and cycle-weighted values explicit; the metric's denominator
// determines which is appropriate. Missing weights contribute to neither sum.
struct WeightedMean {
    double sum=0.0,weight=0.0;
    std::uint64_t count=0;
    void add(double value,double w) noexcept {
        if(!std::isfinite(value)||!std::isfinite(w)||w<=0.0)return;
        const double s=sum+value*w,t=weight+w;
        if(!std::isfinite(s)||!std::isfinite(t))return;
        sum=s;weight=t;++count;
    }
    bool valid()const noexcept{return weight>0.0;}
    double mean()const noexcept{return valid()?sum/weight:0.0;}
};
struct RatioWeights {
    WeightedMean time,cycles;
    void add(double value,double ns,double clocks) noexcept {
        time.add(value,ns);cycles.add(value,clocks);
    }
};
}
