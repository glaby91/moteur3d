#include "scene_audio.h"
#include "../../engine/render/function_profile.h"


#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>

namespace cse::warp::viewer {
SceneAudio::SceneAudio(QObject* parent) : QObject(parent) {
    QSettings settings;
    file_=settings.value("Audio/WavFile").toString();
    if (file_.isEmpty()) file_=QDir(QCoreApplication::applicationDirPath()).filePath("audio/radio-test-v17.wav");
    internet_=settings.value("Audio/Internet",true).toBool();
    player_.setAudioOutput(&output_);
    setVolume(settings.value("Audio/Volume",40).toInt());
    connect(&player_,&QMediaPlayer::playbackStateChanged,this,[this](QMediaPlayer::PlaybackState state) {
        if (!enabled_ || state!=QMediaPlayer::PlayingState) return;
        if (playbackStarting_) {
            cse::warp::profile::recordActivity(cse::warp::profile::ActivityId::AudioPlayback,
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-playbackStart_).count());
            playbackStarting_=false;
        }
        pending_=false;
        report(streaming_ ? "Radio Internet active" : "Lecture WAV local");
    });
    connect(&player_,&QMediaPlayer::errorOccurred,this,[this](QMediaPlayer::Error,const QString& error) {
        if (!enabled_) return;
        if (streaming_) playLocal(error.isEmpty() ? "erreur du flux" : error);
        else { enabled_=false; pending_=false; report("Lecture WAV impossible : "+error); }
    });
}
void SceneAudio::report(const QString& message) { if (status) status(message); }
int SceneAudio::volume() const {
    return std::clamp(QSettings().value("Audio/Volume",40).toInt(),0,100);
}
void SceneAudio::setVolume(int percent) {
    percent=std::clamp(percent,0,100);
    output_.setVolume(float(percent)/100.f);
    QSettings().setValue("Audio/Volume",percent);
}
void SceneAudio::stop() {
    ++attempt_; pending_=false; streaming_=false; playbackStarting_=false;
    if (reply_) {
        auto* r=reply_.data(); reply_=nullptr;
        disconnect(r,nullptr,this,nullptr); r->abort(); r->deleteLater();
    }
    player_.stop(); player_.setSource(QUrl());
}
void SceneAudio::setEnabled(bool enabled) {
    cse::warp::profile::Activity timing(cse::warp::profile::ActivityId::AudioControl);
    stop(); enabled_=enabled;
    if (enabled_) start(); else report("Son désactivé");
}
void SceneAudio::setInternet(bool internet) {
    internet_=internet; QSettings().setValue("Audio/Internet",internet);
    if (enabled_) { stop(); start(); }
}
void SceneAudio::setFile(const QString& path) {
    if (path.isEmpty()) return;
    file_=QFileInfo(path).absoluteFilePath();
    QSettings().setValue("Audio/WavFile",file_);
    if (enabled_ && !streaming_ && !pending_) { stop(); playLocal(); }
}
void SceneAudio::resetFile() {
    setFile(QDir(QCoreApplication::applicationDirPath()).filePath("audio/radio-test-v17.wav"));
}
void SceneAudio::playLocal(const QString& reason) {
    streaming_=false; pending_=false;
    player_.stop();
    if (!QFileInfo(file_).isFile()) {
        enabled_=false; report("WAV local introuvable"+(reason.isEmpty() ? QString() : " · "+reason)); return;
    }
    report(reason.isEmpty() ? "Chargement WAV local…" : "Flux indisponible · secours WAV local");
    player_.setSource(QUrl::fromLocalFile(file_));
    player_.setLoops(QMediaPlayer::Infinite);
    playbackStart_=std::chrono::steady_clock::now(); playbackStarting_=true;
    player_.play();
}
void SceneAudio::start() {
    if (!internet_) { playLocal(); return; }
    const quint64 attempt=attempt_;
    pending_=true; streaming_=true;
    report("Connexion à la radio Internet…");
    QNetworkRequest request(QUrl("https://www.radioguide.fm/listen/russia/vsesouznoe-radio.m3u"));
    request.setHeader(QNetworkRequest::UserAgentHeader,"CSE-WARP-V18/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    networkStart_=std::chrono::steady_clock::now();
    auto* r=network_.get(request); reply_=r;
    connect(r,&QNetworkReply::downloadProgress,this,[r](qint64 received,qint64 total) {
        if (received>65536 || total>65536) r->abort();
    });
    connect(r,&QNetworkReply::finished,this,[this,r,attempt] {
        if (reply_==r) reply_=nullptr;
        const auto error=r->error();
        const auto base=r->url();
        const auto data=r->read(65537);
        r->deleteLater();
        if (!enabled_ || attempt!=attempt_ || !pending_) return;
        cse::warp::profile::recordActivity(cse::warp::profile::ActivityId::AudioNetwork,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-networkStart_).count());
        if (error!=QNetworkReply::NoError || data.size()>65536) { playLocal("playlist indisponible"); return; }
        const auto lines=QString::fromUtf8(data).split(QRegularExpression("[\\r\\n]+"),Qt::SkipEmptyParts);
        QUrl stream;
        for (auto line:lines) {
            line=line.trimmed();
            if (line.isEmpty() || line.startsWith('#') || line.startsWith('[')) continue;
            const auto eq=line.indexOf('=');
            if (eq>0 && line.left(eq).trimmed().startsWith("File",Qt::CaseInsensitive)) line=line.mid(eq+1).trimmed();
            QUrl candidate(line);
            if (candidate.isRelative()) candidate=base.resolved(candidate);
            if (candidate.isValid() && !candidate.host().isEmpty() &&
                (candidate.scheme()=="https" || candidate.scheme()=="http")) { stream=candidate; break; }
        }
        if (stream.isEmpty()) { playLocal("playlist illisible"); return; }
        player_.setLoops(1); player_.setSource(stream);
        playbackStart_=std::chrono::steady_clock::now(); playbackStarting_=true; player_.play();
    });
    QTimer::singleShot(15000,this,[this,attempt] {
        if (!enabled_ || attempt!=attempt_ || !pending_) return;
        stop(); playLocal("délai de connexion dépassé");
    });
}
}
