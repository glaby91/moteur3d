#pragma once
// Frame presentation diagnostics. No dependence on Qt, GPU or audio.
// The metric is time BETWEEN frames accepted by the UI, not FPS reported by
// the DirectX render call. Counters reset per exploration session.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace cse::pacing {
inline bool accept(bool sceneLoading, bool sceneChanged, bool validFrame) {
    // Camera movement alone must never invalidate a completed full image.
    // Scene change and a failed output remain strict rejection conditions.
    return !sceneLoading && !sceneChanged && validFrame;
}
struct Sample {
    int64_t timestampMs = 0;
    double intervalMs = 0;
    double renderMs = 0;
    double cameraLagMs = 0;
    unsigned pendingRequests = 0;
};
// Bounded chronological history. Only export materializes a linear snapshot;
// the presentation hot path never shifts existing samples.
class History {
    std::vector<Sample> samples_;
    size_t capacity_;
    size_t next_=0;
public:
    explicit History(size_t capacity):capacity_(capacity){}
    bool empty()const noexcept{return samples_.empty();}
    void clear()noexcept{samples_.clear();next_=0;}
    void push(const Sample& sample){
        if(!capacity_)return;
        if(samples_.empty())samples_.reserve(capacity_);
        if(samples_.size()<capacity_){samples_.push_back(sample);return;}
        samples_[next_]=sample;
        if(++next_==capacity_)next_=0;
    }
    std::vector<Sample> snapshot()const{
        std::vector<Sample> result;
        result.reserve(samples_.size());
        result.insert(result.end(),samples_.begin()+next_,samples_.end());
        result.insert(result.end(),samples_.begin(),samples_.begin()+next_);
        return result;
    }
};
struct Summary {
    size_t frames = 0;
    double medianPresentMs = 0;
    double p95PresentMs = 0;
    double p99PresentMs = 0;
    double meanPresentMs = 0;
    double worstPresentMs = 0;
    double medianRenderMs = 0;
    double stutterPercent = 0;
    uint64_t invalidated = 0;
    uint64_t queued = 0;
};
inline double percentileSorted(const std::vector<double>& values, double fraction) {
    if (values.empty()) return 0.0;
    const double position = std::clamp(fraction,0.0,1.0) * double(values.size()-1);
    const auto index = static_cast<size_t>(position);
    const double ratio = position - double(index);
    if (index+1>=values.size()) return values[index];
    return values[index] * (1.0-ratio) + values[index+1] * ratio;
}
inline double percentile(std::vector<double> values, double fraction) {
    std::sort(values.begin(), values.end());
    return percentileSorted(values,fraction);
}
inline Summary summarize(const std::vector<Sample>& samples,
                         uint64_t invalidated, uint64_t queued) {
    Summary result{};
    result.invalidated = invalidated;
    result.queued = queued;
    result.frames = samples.size();
    if (samples.empty()) return result;
    std::vector<double> intervals;
    std::vector<double> rendering;
    intervals.reserve(samples.size());
    rendering.reserve(samples.size());
    double sum=0.0;
    for (const auto& sample:samples) {
        rendering.push_back(sample.renderMs);
        // First image has no prior present interval and must NOT enter pacing stats.
        if (sample.intervalMs > 0.0 && std::isfinite(sample.intervalMs)) {
            intervals.push_back(sample.intervalMs);
            sum += sample.intervalMs;
        }
    }
    std::sort(rendering.begin(),rendering.end());
    result.medianRenderMs=percentileSorted(rendering,.5);
    if (intervals.empty()) return result;
    result.meanPresentMs=sum/double(intervals.size());
    std::sort(intervals.begin(),intervals.end());
    result.medianPresentMs=percentileSorted(intervals,.5);
    result.p95PresentMs=percentileSorted(intervals,.95);
    result.p99PresentMs=percentileSorted(intervals,.99);
    result.worstPresentMs=intervals.back();
    // Explicit threshold: frames slower than max(33.3 ms, 2x the median).
    const double threshold=std::max(33.3,2.0*result.medianPresentMs);
    result.stutterPercent=100.0*double((intervals.end()-std::upper_bound(intervals.begin(),intervals.end(),threshold)))/double(intervals.size());
    return result;
}
}
