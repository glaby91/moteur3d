#pragma once
#include "../../engine/render/backend_contract.h"
#include "../../engine/render/function_profile.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace cse::warp::viewer {
// The monitor never waits for the render thread or the graphics driver.
// A hard timeout terminates only the separate benchmark/scenario process.
class RenderWatchdog final {
    using Clock=std::chrono::steady_clock;
    QString directory_,prefix_;
    int timeoutSeconds_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_=false,active_=false;
    Clock::time_point started_{};
    QJsonObject current_;
    std::atomic<uint32_t> stage_{CSE_WARP_PROGRESS_QUEUE};
    std::thread monitor_;
    static void CSE_WARP_BACKEND_CALL progress(void* user,uint32_t stage) {
        static_cast<RenderWatchdog*>(user)->stage_.store(stage,std::memory_order_relaxed);
    }
    static QString stageName(uint32_t stage) {
        switch(stage) {
        case CSE_WARP_PROGRESS_QUEUE:return "File de rendu";
        case CSE_WARP_PROGRESS_SELECT:return "Sélection backend";
        case CSE_WARP_PROGRESS_PREPARE:return "Préparation scène et transformations";
        case CSE_WARP_PROGRESS_READBACK:return "Lecture et conversion de sortie";
        case 0:return "Backend hors des étapes instrumentées";
        default:
            if(stage<=cse::warp::profile::count)
                return QString::fromUtf8(cse::warp::profile::names[stage-1]);
            return "Étape inconnue";
        }
    }
    bool write(const QString& suffix,const QJsonObject& object) const {
        QSaveFile f(QDir(directory_).filePath(prefix_+suffix));
        const auto data=QJsonDocument(object).toJson(QJsonDocument::Compact);
        return f.open(QIODevice::WriteOnly) && f.write(data)==data.size() && f.commit();
    }
    void run() {
        std::unique_lock<std::mutex> lock(mutex_);
        while(!stopping_) {
            wake_.wait_for(lock,std::chrono::milliseconds(500),[this]{return stopping_;});
            if(stopping_)break;
            if(!active_)continue;
            const auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started_).count();
            auto snapshot=current_;
            const auto stage=stage_.load(std::memory_order_relaxed);
            snapshot.insert("stage_id",double(stage));
            snapshot.insert("stage",stageName(stage));
            snapshot.insert("elapsed_ms",double(elapsed));
            snapshot.insert("timeout_seconds",timeoutSeconds_);
            if(timeoutSeconds_>0 && elapsed>=int64_t(timeoutSeconds_)*1000) {
                snapshot.insert("status","timeout");
                write(".timeout.json",snapshot);
                std::fprintf(stderr,"WARP render timeout: %s\n",snapshot.value("stage").toString().toUtf8().constData());
                std::fflush(stderr);
                std::_Exit(5);
            }
            snapshot.insert("status","running");
            write(".heartbeat.json",snapshot);
        }
    }
    void begin(const QJsonObject& info) {
        std::lock_guard<std::mutex> lock(mutex_);
        current_=info;started_=Clock::now();
        stage_.store(CSE_WARP_PROGRESS_QUEUE,std::memory_order_relaxed);
        active_=true;
    }
    void end() {
        std::lock_guard<std::mutex> lock(mutex_);active_=false;
    }
public:
    RenderWatchdog(const QString& directory,const QString& prefix,int timeoutSeconds=300)
        :directory_(directory),prefix_(prefix),timeoutSeconds_(timeoutSeconds),monitor_([this]{run();}) {}
    ~RenderWatchdog() {
        {std::lock_guard<std::mutex> lock(mutex_);stopping_=true;}
        wake_.notify_one();
        if(monitor_.joinable())monitor_.join();
    }
    RenderWatchdog(const RenderWatchdog&)=delete;
    RenderWatchdog& operator=(const RenderWatchdog&)=delete;
    CseWarpProgressV1 progressHandle() {return {sizeof(CseWarpProgressV1),progress,this};}
    class Guard {
        RenderWatchdog& owner_;
    public:
        Guard(RenderWatchdog& owner,const QJsonObject& info):owner_(owner){owner_.begin(info);}
        ~Guard(){owner_.end();}
        Guard(const Guard&)=delete;
        Guard& operator=(const Guard&)=delete;
    };
};
} // namespace cse::warp::viewer
