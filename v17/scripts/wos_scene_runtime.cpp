#include "wos_scene_runtime.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <fstream>
#include <iterator>

namespace cse::wos {

namespace {
bool readText(const QString& path,QString& text){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))return false;
    text=QString::fromUtf8(file.readAll());
    return true;
}
bool verifyHash(const QString& path,const QString& expected){
    QFile file(path);
    if(expected.size()!=64||!file.open(QIODevice::ReadOnly))return false;
    const auto actual=QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256).toHex();
    return actual.compare(expected.toLatin1(),Qt::CaseInsensitive)==0;
}
bool parseRoutes(const QString& source,
                 std::unordered_map<std::string,std::vector<std::string>>& routes){
    if(!source.trimmed().startsWith(QStringLiteral("WOS/0.2")))return false;
    const QRegularExpression block(
        QStringLiteral("on\\s+([A-Za-z0-9_.()]+)\\s*\\{([^}]*)\\}"));
    const QRegularExpression action(
        QStringLiteral("emit\\s+action\\s*\\(\\s*\\\"([^\\\"]+)\\\"\\s*\\)\\s*;"));
    auto it=block.globalMatch(source);
    bool found=false;
    while(it.hasNext()){
        const auto match=it.next();
        const std::string event=match.captured(1).toStdString();
        auto actions=action.globalMatch(match.captured(2));
        while(actions.hasNext()){
            routes[event].push_back(actions.next().captured(1).toStdString());
            found=true;
        }
    }
    return found;
}
}

SceneRuntime::SceneRuntime():thread_([this]{run();}){}
SceneRuntime::~SceneRuntime(){
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_=true;
    }
    wake_.notify_one();
    if(thread_.joinable())thread_.join();
}

bool SceneRuntime::load(const std::string& directory,const std::string& expectedRevision,
                        std::string* error){
    const QString root=QString::fromStdString(directory);
    const QString manifestPath=QFileInfo(root,QStringLiteral("manifest.json")).absoluteFilePath();
    QString raw;
    auto fail=[&](const QString& message){
        if(error)*error=message.toStdString();
        std::lock_guard<std::mutex> lock(mutex_);
        routes_.clear();loaded_=false;enabled_=false;status_=message.toStdString();
        return false;
    };
    if(!readText(manifestPath,raw))return fail(QStringLiteral("Manifest WOS absent."));
    const auto document=QJsonDocument::fromJson(raw.toUtf8());
    if(!document.isObject())return fail(QStringLiteral("Manifest WOS invalide."));
    const auto manifest=document.object();
    if(manifest.value(QStringLiteral("format")).toString()!=QStringLiteral("WOS")||
       manifest.value(QStringLiteral("formatVersion")).toString()!=QStringLiteral("0.2"))
        return fail(QStringLiteral("Version WOS non prise en charge."));
    if(manifest.value(QStringLiteral("sceneRevision")).toString()!=QString::fromStdString(expectedRevision))
        return fail(QStringLiteral("La révision des scripts ne correspond pas à la scène."));
    const auto files=manifest.value(QStringLiteral("files")).toArray();
    if(files.isEmpty())return fail(QStringLiteral("Le manifeste WOS ne référence aucun fichier."));
    std::unordered_map<std::string,std::vector<std::string>> compiled;
    for(const auto& item:files){
        if(!item.isObject())return fail(QStringLiteral("Entrée invalide dans le manifeste WOS."));
        const auto entry=item.toObject();
        const QString relative=entry.value(QStringLiteral("path")).toString();
        const QString hash=entry.value(QStringLiteral("sha256")).toString();
        if(relative.isEmpty()||QFileInfo(relative).isAbsolute()||relative.contains(QStringLiteral("..")))
            return fail(QStringLiteral("Chemin WOS non sûr."));
        const QString path=QDir(root).filePath(relative);
        if(!verifyHash(path,hash))return fail(QStringLiteral("Fichier WOS absent ou SHA-256 incorrect : ")+relative);
        if(!relative.endsWith(QStringLiteral(".wos"),Qt::CaseInsensitive))continue;
        if(!readText(path,raw)||!parseRoutes(raw,compiled))
            return fail(QStringLiteral("Script WOS invalide ou sans événement : ")+relative);
    }
    if(!compiled.count("Scene.tick()"))
        return fail(QStringLiteral("Le bundle WOS ne contient pas de script continu Scene.tick()."));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        routes_=std::move(compiled);
        pendingEvents_.clear();
        loaded_=true;
        status_=QStringLiteral("Scripts WOS chargés — thread actif (50 ms). ").toStdString();
    }
    wake_.notify_one();
    return true;
}

void SceneRuntime::setActionSink(ActionSink sink){
    std::lock_guard<std::mutex> lock(mutex_);
    sink_=std::move(sink);
}
void SceneRuntime::setSnapshot(const Snapshot& snapshot){
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_=snapshot;
}
void SceneRuntime::postInputKeyO(){
    std::lock_guard<std::mutex> lock(mutex_);
    if(loaded_&&enabled_)pendingEvents_.push_back("Input.key_pressed(O)");
    wake_.notify_one();
}
void SceneRuntime::setEnabled(bool enabled){
    std::lock_guard<std::mutex> lock(mutex_);
    enabled_=enabled&&loaded_;
    if(loaded_)status_=enabled_?"Scripts WOS actifs — thread séparé, tick 50 ms."
                                :"Scripts WOS suspendus.";
    wake_.notify_one();
}
bool SceneRuntime::enabled()const{std::lock_guard<std::mutex> lock(mutex_);return enabled_;}
bool SceneRuntime::loaded()const{std::lock_guard<std::mutex> lock(mutex_);return loaded_;}
std::string SceneRuntime::status()const{std::lock_guard<std::mutex> lock(mutex_);return status_;}

void SceneRuntime::run(){
    using clock=std::chrono::steady_clock;
    auto nextTick=clock::now();
    for(;;){
        std::vector<Action> actions;
        ActionSink sink;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait_until(lock,nextTick,[this]{return stopping_||!pendingEvents_.empty();});
            if(stopping_)return;
            if(enabled_&&loaded_){
                const auto tick=routes_.find("Scene.tick()");
                if(tick!=routes_.end())
                    for(const auto& name:tick->second)actions.push_back({name,snapshot_});
                for(const auto& event:pendingEvents_){
                    const auto route=routes_.find(event);
                    if(route!=routes_.end())
                        for(const auto& name:route->second)actions.push_back({name,snapshot_});
                }
                sink=sink_;
            }
            pendingEvents_.clear();
        }
        nextTick=clock::now()+std::chrono::milliseconds(50);
        if(sink)for(const auto& action:actions)sink(action);
    }
}

} // namespace cse::wos
