#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace cse::lt2 {
// Single producer/consumer mailbox. At most one executing job and one latest
// pending job. Worker only receives copied values, never a scene or GPU object.
template<class Key,class Value,class Prepare>
class LatestPreparation {
public:
    using Clock=std::chrono::steady_clock;
    struct Ready { Key key; Value value; double computeMs; Clock::time_point finished; };
    struct Counters {
        uint64_t submitted=0,replaced=0,completed=0,hits=0,misses=0,executed=0,discarded=0,failed=0;
        double workMs=0;
    };
    LatestPreparation()=default;
    LatestPreparation(const LatestPreparation&)=delete;
    LatestPreparation& operator=(const LatestPreparation&)=delete;
    ~LatestPreparation(){ shutdown(); }
    void submit(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(stopping_||disabled_||(latest_&&*latest_==key))return;
        if(!thread_.joinable()){
            try { thread_=std::thread([this]{run();}); }
            catch(...) { disabled_=true;return; }
        }
        if(latest_)++counters_.replaced;
        ++counters_.submitted;
        latest_=key;pending_=key;ready_.reset();++sequence_;
        wake_.notify_one();
    }
    // Never wait for computation. A late/mismatching result is discarded and
    // the renderer uses its unchanged synchronous preparation path.
    std::optional<Ready> take(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::optional<Ready> result;
        if(ready_&&ready_->key==key){result=std::move(ready_);++counters_.hits;}
        else ++counters_.misses;
        invalidateLocked();
        return result;
    }
    void discard() {
        std::lock_guard<std::mutex> lock(mutex_);
        invalidateLocked();
    }
    Counters counters() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return counters_;
    }
    void shutdown() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_=true;invalidateLocked();
        }
        wake_.notify_one();
        if(thread_.joinable())thread_.join();
    }
private:
    void invalidateLocked(){++sequence_;pending_.reset();ready_.reset();latest_.reset();}
    void run() {
        for(;;){
            std::optional<Key> key;
            uint64_t sequence=0;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock,[this]{return stopping_||pending_.has_value();});
                if(stopping_)return;
                key=std::move(pending_);pending_.reset();sequence=sequence_;
            }
            const auto start=Clock::now();
            std::optional<Value> value;
            try { value=Prepare{}(*key); } catch(...) { /* safe synchronous fallback */ }
            const auto end=Clock::now();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if(stopping_)return;
                const double elapsed=std::chrono::duration<double,std::milli>(end-start).count();
                ++counters_.executed;counters_.workMs+=elapsed;
                if(!value)++counters_.failed;
                else if(sequence==sequence_){
                    ready_=Ready{std::move(*key),std::move(*value),elapsed,end};
                    ++counters_.completed;
                }else ++counters_.discarded;
            }
        }
    }
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<Key> latest_,pending_;
    std::optional<Ready> ready_;
    uint64_t sequence_=0;
    Counters counters_{};
    bool stopping_=false,disabled_=false;
    std::thread thread_;
};
}
