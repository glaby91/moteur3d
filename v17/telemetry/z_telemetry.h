#pragma once
#include <QLoggingCategory>
// Z Telemetry 001. GUI thread owns Session; writer thread owns disk I/O.
// No GPU queries, network or credentials in frame recording.
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QStringList>
#include <vector>
#include <cmath>
#include <QLockFile>
#include <memory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <QVariant>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#endif

namespace cse::telemetry {
constexpr int partLimit=512*1024, queueLimit=1024;
constexpr qint64 diskLimit=64ll*1024*1024;
inline QString root(){return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+QStringLiteral("/telemetry");}
inline QSettings prefs(){return QSettings(QStringLiteral("CSE WARP"),QStringLiteral("Z Telemetry"));}
inline QByteArray loadToken(){
#ifdef _WIN32
    auto enc=prefs().value(QStringLiteral("protectedToken")).toByteArray();
    if(enc.isEmpty())return {};
    DATA_BLOB in{DWORD(enc.size()),reinterpret_cast<BYTE*>(enc.data())},out{};
    if(!CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return {};
    QByteArray result(reinterpret_cast<const char*>(out.pbData),int(out.cbData));
    SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);return result;
#else
    return {}; // no plaintext fallback; session-only until keychain port
#endif
}
inline bool saveToken(const QByteArray& token){
#ifdef _WIN32
    if(token.isEmpty()){auto p=prefs();p.remove(QStringLiteral("protectedToken"));p.sync();return p.status()==QSettings::NoError;}
    DATA_BLOB in{DWORD(token.size()),reinterpret_cast<BYTE*>(const_cast<char*>(token.constData()))},out{};
    if(!CryptProtectData(&in,L"CSE WARP telemetry",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out))return false;
    auto p=prefs();p.setValue(QStringLiteral("protectedToken"),QByteArray(reinterpret_cast<const char*>(out.pbData),int(out.cbData)));
    SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);p.sync();return p.status()==QSettings::NoError;
#else
    Q_UNUSED(token);return false;
#endif
}
class Session {
    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<QByteArray> queue_;
    std::thread writer_;
    std::unique_ptr<QLockFile> lock_;
    bool acquireLock(){
        if(lock_&&lock_->isLocked())return true;
        if(!QDir().mkpath(root()))return false;
        lock_=std::make_unique<QLockFile>(QDir(root()).filePath(QStringLiteral("writer.lock")));
        lock_->setStaleLockTime(0); // never steal a live long-running session
        if(!lock_->tryLock(0)){lock_.reset();return false;}return true;
    }
    bool stopping_=false,enabled_=false;
    std::atomic<unsigned> dropped_{0},diskErrors_{0};
    QString id_;
    QByteArray token_;
    QElapsedTimer clock_;
    qint64 bucketStart_=0;
    unsigned frames_=0,presents_=0,slow_=0;
    double sum_=0,worst_=0,gpuSum_=0,wallSum_=0;
    unsigned gpuCount_=0;
    QJsonObject last_;
    QStringList selectors_{QStringLiteral("*")};
    int intervalMs_=1000;
    std::vector<double> timings_,presentTimes_;
    qint64 lastPresentAt_=-1;
    static bool validPlan(const QJsonObject& p){
        if(p.value("schema").toInt()!=2||!p.value("fields").isArray())return false;
        auto a=p.value("fields").toArray();if(a.size()>256)return false;
        for(const auto& v:a)if(!v.isString()||v.toString().isEmpty()||!QRegularExpression(QStringLiteral("^[A-Za-z0-9_]{0,96}\\*?$")).match(v.toString()).hasMatch())return false;
        int n=p.value("interval_ms").toInt(-1);return n>=250&&n<=10000;
    }
    void loadPlan(){
        QFile f(QDir(root()).filePath(QStringLiteral("plan.json")));
        if(!f.open(QIODevice::ReadOnly)||f.size()>32768)return;
        auto p=QJsonDocument::fromJson(f.readAll()).object();if(!validPlan(p))return;
        selectors_.clear();for(const auto& v:p.value("fields").toArray())selectors_.append(v.toString());
        intervalMs_=p.value("interval_ms").toInt();
    }
    bool wanted(const QString& key)const{
        if(key==QStringLiteral("backend")||key==QStringLiteral("scene"))return true;
        for(const auto& s:selectors_)if(s==QStringLiteral("*")||s==key||(s.endsWith(QLatin1Char('*'))&&key.startsWith(s.chopped(1))))return true;
        return false;
    }
    QJsonObject filter(const QJsonObject& d)const{
        QJsonObject out;for(auto it=d.begin();it!=d.end();++it)if(wanted(it.key()))out.insert(it.key(),it.value());return out;
    }
    static QJsonValue quantile(std::vector<double>& v,double q){
        if(v.empty())return QJsonValue(QJsonValue::Null);
        const size_t n=size_t(std::ceil(q*double(v.size())))-1;
        std::nth_element(v.begin(),v.begin()+n,v.end());return QJsonValue(v[n]);
    }
    void writeLoop(QString id){
        if(!QDir().mkpath(root())){++diskErrors_;return;}
        QDir dir(root()); qint64 used=0;
        for(const auto& f:dir.entryInfoList(QStringList{QStringLiteral("*.jsonl")},QDir::Files))used+=f.size();
        QFile file;int part=0;
        auto flushAt=std::chrono::steady_clock::now();
        auto openPart=[&]{
            if(file.isOpen()){file.flush();file.close();}
            file.setFileName(dir.filePath(id+QStringLiteral("-%1.jsonl").arg(part++,5,10,QLatin1Char('0'))));
            return file.open(QIODevice::WriteOnly|QIODevice::NewOnly);
        };
        for(;;){
            std::deque<QByteArray> batch;bool stop=false;
            {std::unique_lock<std::mutex> l(mutex_);cv_.wait_for(l,std::chrono::seconds(1),[&]{return stopping_||!queue_.empty();});batch.swap(queue_);stop=stopping_;}
            for(const auto& line:batch){
                if(line.size()>partLimit||used+line.size()>diskLimit){++diskErrors_;continue;}
                if(!file.isOpen()||file.size()+line.size()>partLimit){if(!openPart()){++diskErrors_;continue;}}
                if(file.write(line)!=line.size()){++diskErrors_;file.close();continue;}
                used+=line.size();
            }
            const auto now=std::chrono::steady_clock::now();
            if(file.isOpen()&&(stop||now-flushAt>=std::chrono::seconds(5))){if(!file.flush())++diskErrors_;flushAt=now;}
            if(stop)break;
        }
    }
    void push(QJsonObject data){
        if(!enabled_)return;
        data.insert(QStringLiteral("session"),id_);
        data.insert(QStringLiteral("t_ms"),double(clock_.elapsed()));
        auto line=QJsonDocument(data).toJson(QJsonDocument::Compact);line.append('\n');
        if(line.size()>16384){++dropped_;return;}
        std::unique_lock<std::mutex> l(mutex_,std::try_to_lock);
        if(!l.owns_lock()||queue_.size()>=queueLimit){++dropped_;return;}
        queue_.push_back(std::move(line));l.unlock();cv_.notify_one();
    }
    void flushBucket(){
        if(!frames_&&!presents_){bucketStart_=clock_.elapsed();lastPresentAt_=-1;return;}
        QJsonObject b=last_;b.insert("type","sample");b.insert("interval_ms",double(clock_.elapsed()-bucketStart_));
        b.insert("frames",int(frames_));b.insert("present_notifications",int(presents_));
        b.insert("slow_frames",int(slow_));b.insert("mean_render_ms",frames_?QJsonValue(sum_/frames_):QJsonValue());
        b.insert("max_render_ms",worst_);b.insert("mean_gpu_ms",gpuCount_?QJsonValue(gpuSum_/gpuCount_):QJsonValue());
        b.insert("mean_worker_ms",frames_?QJsonValue(wallSum_/frames_):QJsonValue());
        b.insert("render_p50_ms",quantile(timings_,.50));b.insert("render_p95_ms",quantile(timings_,.95));b.insert("render_p99_ms",quantile(timings_,.99));
        b.insert("present_p95_ms",quantile(presentTimes_,.95));b.insert("present_p99_ms",quantile(presentTimes_,.99));
        b.insert("render_percentile_samples",int(timings_.size()));b.insert("present_percentile_samples",int(presentTimes_.size()));
        push(b);frames_=presents_=slow_=gpuCount_=0;sum_=worst_=gpuSum_=wallSum_=0;timings_.clear();presentTimes_.clear();bucketStart_=clock_.elapsed();
    }
    struct Http {int status=0;QByteArray body;};
    Http http(QNetworkAccessManager& manager,const QByteArray& method,const QString& path,const QByteArray& body,int timeout){
        QNetworkRequest req{QUrl(QStringLiteral("https://api.github.com/repos/glaby91/moteur3d-telemetry")+(path.isEmpty()?QString():QStringLiteral("/")+path))};
        req.setRawHeader("Authorization","Bearer "+token_);
        req.setRawHeader("Accept","application/vnd.github+json");
        req.setRawHeader("X-GitHub-Api-Version","2022-11-28");
        req.setRawHeader("User-Agent","CSE-WARP-Z-Telemetry-001");
        req.setHeader(QNetworkRequest::ContentTypeHeader,QStringLiteral("application/json"));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        static const QLoggingCategory networkLog("warp.network");
        qCInfo(networkLog).noquote()<<"GitHub telemetry:"
            <<QString::fromLatin1(method)<<req.url().toString(QUrl::RemoveQuery);
        QElapsedTimer requestClock;requestClock.start();
        auto* reply=manager.sendCustomRequest(req,method,body);
        QEventLoop loop;QTimer timer;timer.setSingleShot(true);
        QObject::connect(&timer,&QTimer::timeout,&loop,[&]{reply->abort();loop.quit();});
        QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        timer.start(std::max(1,timeout));if(!reply->isFinished())loop.exec();timer.stop();
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto networkError=reply->error();
        const QString networkErrorText=reply->errorString();
        const QByteArray response=reply->readAll();
        const bool ok=networkError==QNetworkReply::NoError&&status>=200&&status<300;
        const QString logMessage=QStringLiteral("[WARP network] Réponse GitHub telemetry : HTTP %1, %2 octets, %3 ms%4.")
            .arg(status).arg(response.size()).arg(requestClock.elapsed())
            .arg(ok?QString():QStringLiteral(" — ")+networkErrorText);
        if(ok)qCInfo(networkLog).noquote()<<logMessage;
        else qCWarning(networkLog).noquote()<<logMessage;
        Http out{status,response};
        delete reply;return out;
    }
public:
    Session():token_(loadToken()){}
    ~Session(){stop();}
    bool enabled()const{return enabled_;}
    bool hasToken()const{return !token_.isEmpty();}
    bool setToken(const QString& value){token_=value.trimmed().toUtf8();return saveToken(token_);}
    bool start(QJsonObject info){
        if(enabled_)return true;
        if(!acquireLock())return false;
        id_=QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddTHHmmsszzz"))+QStringLiteral("-")+QUuid::createUuid().toString(QUuid::WithoutBraces);
        dropped_=diskErrors_=0;stopping_=false;clock_.restart();bucketStart_=0;
        frames_=presents_=slow_=gpuCount_=0;sum_=worst_=gpuSum_=wallSum_=0;last_={};
        timings_.clear();presentTimes_.clear();timings_.reserve(4096);presentTimes_.reserve(4096);lastPresentAt_=-1;
        selectors_=QStringList{QStringLiteral("*")};intervalMs_=1000;loadPlan();
        writer_=std::thread([this,id=id_]{writeLoop(id);});enabled_=true;
        info.insert("type","start");info.insert("schema",2);info.insert("interval_ms",intervalMs_);info.insert("fields",QJsonArray::fromStringList(selectors_));info.insert("utc",QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));push(info);return true;
    }
    template<class Snapshot>
    void record(double renderMs,double workerMs,bool gpuValid,double gpuMs,int backend,const QString& scene,Snapshot snapshot){
        if(!enabled_)return;
        if(last_.value("backend").toInt(-1)!=backend||last_.value("scene").toString()!=scene){flushBucket();lastPresentAt_=-1;last_={};}
        if(!frames_)last_=filter(snapshot());
        ++frames_;sum_+=renderMs;wallSum_+=workerMs;worst_=std::max(worst_,renderMs);
        if(timings_.size()<4096&&std::isfinite(renderMs))timings_.push_back(renderMs);
        if(gpuValid){++gpuCount_;gpuSum_+=gpuMs;}
        if(renderMs>=100.0){++slow_;if(renderMs>=250.0)event(QStringLiteral("slow_frame"),QJsonObject{{"backend",backend},{"render_ms",renderMs},{"worker_ms",workerMs}});}
    }
    void presented(){if(enabled_){++presents_;const auto now=clock_.elapsed();if(lastPresentAt_>=0&&presentTimes_.size()<4096)presentTimes_.push_back(double(now-lastPresentAt_));lastPresentAt_=now;}}
    void tick(){if(enabled_&&clock_.elapsed()-bucketStart_>=intervalMs_)flushBucket();}
    void event(const QString& type,QJsonObject data={}){data.insert("type",type);push(data);}
    void stop(){
        if(!enabled_)return;
        flushBucket();push(QJsonObject{{"type","end"},{"dropped",int(dropped_.load())},{"disk_errors_before_close",int(diskErrors_.load())}});
        enabled_=false;{std::lock_guard<std::mutex> l(mutex_);stopping_=true;}cv_.notify_one();
        if(writer_.joinable())writer_.join();
    }
    int test(){if(!hasToken())return 0;QNetworkAccessManager m;return http(m,"GET",QStringLiteral(""),{},5000).status;}
    // Invoked after GUI shutdown only, except explicit test() above. One global
    // deadline, retry pending files next exit. Never delete without confirmed bytes.
    int uploadPending(){
        if(!hasToken()||!acquireLock())return 0;
        QNetworkAccessManager m;QElapsedTimer deadline;deadline.start();
        QDir dir(root());int sent=0;
        for(const auto& fi:dir.entryInfoList(QStringList{QStringLiteral("*.jsonl")},QDir::Files,QDir::Name)){
            if(deadline.elapsed()>=8000)break;
            if(fi.isSymLink()||fi.size()<=0||fi.size()>partLimit)continue;
            // Only our generated session names, never arbitrary files or URL paths.
            if(!QRegularExpression(QStringLiteral("^[0-9]{8}T[0-9]{9}-[0-9a-f-]{36}-[0-9]{5}\\.jsonl$")).match(fi.fileName()).hasMatch())continue;
            QFile f(fi.absoluteFilePath());if(!f.open(QIODevice::ReadOnly))continue;
            const auto bytes=f.readAll();f.close();if(bytes.size()!=fi.size())continue;
            const QString path=QStringLiteral("contents/sessions/")+fi.fileName();
            const auto body=QJsonDocument(QJsonObject{{"message","Telemetry session [skip ci]"},{"branch","main"},{"content",QString::fromLatin1(bytes.toBase64())}}).toJson(QJsonDocument::Compact);
            auto r=http(m,"PUT",path,body,int(8000-deadline.elapsed()));
            bool ok=r.status==201;
            if(!ok&&(r.status==409||r.status==422)&&deadline.elapsed()<8000){
                auto existing=http(m,"GET",path+QStringLiteral("?ref=main"),{},int(8000-deadline.elapsed()));
                auto obj=QJsonDocument::fromJson(existing.body).object();
                ok=existing.status==200&&obj.value("encoding").toString()==QStringLiteral("base64")&&QByteArray::fromBase64(obj.value("content").toString().toLatin1())==bytes;
            }
            if(!ok)break;
            if(QFile::remove(fi.absoluteFilePath()))++sent;
        }
        if(deadline.elapsed()<6500){
            auto plan=http(m,"GET",QStringLiteral("contents/config/telemetry-plan.json?ref=main"),{},int(8000-deadline.elapsed()));
            if(plan.status==200){
                const auto o=QJsonDocument::fromJson(plan.body).object();
                const auto bytes=QByteArray::fromBase64(o.value("content").toString().toLatin1());
                if(bytes.size()<=32768&&validPlan(QJsonDocument::fromJson(bytes).object())){
                    QSaveFile f(QDir(root()).filePath(QStringLiteral("plan.json")));
                    if(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size())f.commit();
                }
            }
        }
        return sent;
    }
};
inline Session& session(){static Session value;return value;}
}
