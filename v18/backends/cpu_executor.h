#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <mutex>
#include <system_error>
#include <thread>
#include <type_traits>
#include <vector>

namespace cse::warp::v18backends::cpu {
// One executor per render worker. Jobs must be independent and must not invoke
// this executor recursively. The calling thread participates in every batch.
class Executor final {
public:
    static constexpr unsigned maxLanes=4;
    struct Sample {
        unsigned lanes=0;
        std::size_t tasks=0;
        double wallMs=0, busyWallMs=0;
        std::array<std::size_t,maxLanes> tasksPerLane{};
    };
    static unsigned recommendedLanes() noexcept {
        const unsigned hw=std::thread::hardware_concurrency();
        // Leave capacity for the UI, simulation and graphics driver.
        return hw<=4 ? 1u+(hw>2) : std::min(maxLanes,hw-2);
    }
    Executor()=default;
    Executor(const Executor&)=delete;
    Executor& operator=(const Executor&)=delete;
    ~Executor() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_=true;
        }
        wake_.notify_all();
        for(auto& thread:threads_)thread.join();
    }

    template<class Work>
    Sample run(std::size_t count,unsigned limit,Work&& work,bool measure=false) {
        Sample sample;
        if(!count)return sample;
        const auto start=measure ? Clock::now() : Clock::time_point{};
        const unsigned wanted=std::min<unsigned>({maxLanes,std::max(1u,limit),
                                                   unsigned(std::min(count,std::size_t(maxLanes)))});
        if(wanted==1) {
            for(std::size_t i=0;i<count;++i)work(i);
            sample.lanes=1;sample.tasks=count;sample.tasksPerLane[0]=count;
            if(measure)sample.wallMs=sample.busyWallMs=elapsed(start);
            return sample;
        }
        // A failed thread creation degrades to the available lanes.
        {
            std::lock_guard<std::mutex> lock(mutex_);
            while(threads_.size()+1<wanted) {
                try {
                    const unsigned lane=unsigned(threads_.size()+1);
                    threads_.emplace_back([this,lane]{worker(lane);});
                } catch(const std::system_error&) { break; }
            }
            active_=std::min(wanted,unsigned(threads_.size()+1));
            if(active_>1) {
                next_.store(0,std::memory_order_relaxed);
                failed_.store(false,std::memory_order_relaxed);
                failure_=nullptr; finished_=0;count_=count;
                function_=&work;
                invoke_=[](void* fn,std::size_t i){(*static_cast<std::remove_reference_t<Work>*>(fn))(i);};
                measure_=measure;laneTasks_.fill(0);laneTimes_.fill(0.);
                ++generation_;
            }
        }
        if(active_==1) {
            for(std::size_t i=0;i<count;++i)work(i);
            sample.lanes=1;sample.tasks=count;sample.tasksPerLane[0]=count;
            if(measure)sample.wallMs=sample.busyWallMs=elapsed(start);
            return sample;
        }
        wake_.notify_all();
        execute(0);
        {
            std::unique_lock<std::mutex> lock(mutex_);
            done_.wait(lock,[this]{return finished_==threads_.size();});
            function_=nullptr;invoke_=nullptr;
            if(failure_)std::rethrow_exception(failure_);
        }
        sample.lanes=active_;sample.tasks=count;sample.tasksPerLane=laneTasks_;
        if(measure) {
            sample.wallMs=elapsed(start);
            for(double t:laneTimes_)sample.busyWallMs+=t;
        }
        return sample;
    }
private:
    using Clock=std::chrono::steady_clock;
    static double elapsed(Clock::time_point start) {
        return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    }
    void execute(unsigned lane) {
        const auto start=measure_ ? Clock::now() : Clock::time_point{};
        std::size_t tasks=0;
        try {
            while(!failed_.load(std::memory_order_relaxed)) {
                const auto i=next_.fetch_add(1,std::memory_order_relaxed);
                if(i>=count_)break;
                invoke_(function_,i);++tasks;
            }
        } catch(...) {
            std::lock_guard<std::mutex> lock(mutex_);
            if(!failure_)failure_=std::current_exception();
            failed_.store(true,std::memory_order_relaxed);
        }
        laneTasks_[lane]=tasks;
        if(measure_)laneTimes_[lane]=elapsed(start);
    }
    void worker(unsigned lane) {
        std::size_t seen=0;
        std::unique_lock<std::mutex> lock(mutex_);
        for(;;) {
            wake_.wait(lock,[&]{return stopping_ || generation_!=seen;});
            if(stopping_)return;
            seen=generation_;
            const bool participate=lane<active_;
            lock.unlock();
            if(participate)execute(lane);
            lock.lock();
            if(++finished_==threads_.size())done_.notify_one();
        }
    }
    std::mutex mutex_;
    std::condition_variable wake_,done_;
    std::vector<std::thread> threads_;
    std::atomic<std::size_t> next_{0};
    std::atomic<bool> failed_{false};
    std::exception_ptr failure_;
    std::size_t generation_=0,finished_=0,count_=0;
    unsigned active_=1;
    void* function_=nullptr;
    void (*invoke_)(void*,std::size_t)=nullptr;
    bool stopping_=false,measure_=false;
    std::array<std::size_t,maxLanes> laneTasks_{};
    std::array<double,maxLanes> laneTimes_{};
};
inline Executor& renderExecutor() {
    thread_local Executor executor;
    return executor;
}
}
