#pragma once

#include <QVector3D>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace cse::wos {

struct Snapshot {
    QVector3D cameraPosition{};
    float solarHour=14.75f;
};

struct Action {
    std::string name;
    Snapshot snapshot;
};

class SceneRuntime final {
public:
    using ActionSink=std::function<void(const Action&)>;

    SceneRuntime();
    ~SceneRuntime();
    SceneRuntime(const SceneRuntime&)=delete;
    SceneRuntime& operator=(const SceneRuntime&)=delete;

    bool load(const std::string& sceneDirectory,const std::string& expectedRevision,
              std::string* error=nullptr);
    void setActionSink(ActionSink sink);
    void setSnapshot(const Snapshot& snapshot);
    void postInputKeyO();
    void setEnabled(bool enabled);
    bool enabled() const;
    bool loaded() const;
    std::string status() const;

private:
    void run();

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::unordered_map<std::string,std::vector<std::string>> routes_;
    std::vector<std::string> pendingEvents_;
    Snapshot snapshot_{};
    ActionSink sink_;
    std::string status_="Aucun script de scène chargé.";
    bool loaded_=false;
    bool enabled_=false;
    bool stopping_=false;
    std::thread thread_;
};

} // namespace cse::wos
