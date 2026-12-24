#pragma once

#include <QObject>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QString>
#include <functional>
#include <chrono>

class QNetworkReply;
namespace cse::warp::viewer {
// Independent of the renderer. Internet access starts only on user activation.
class SceneAudio final : public QObject {
public:
    explicit SceneAudio(QObject* parent=nullptr);
    void setEnabled(bool enabled);
    void setVolume(int percent);
    void setFile(const QString& path);
    void resetFile();
    void setInternet(bool internet);
    bool enabled() const { return enabled_; }
    bool internet() const { return internet_; }
    QString file() const { return file_; }
    int volume() const;
    std::function<void(const QString&)> status;
private:
    void start();
    void stop();
    void playLocal(const QString& reason={});
    void report(const QString& message);
    QAudioOutput output_;
    QMediaPlayer player_;
    QNetworkAccessManager network_;
    QPointer<QNetworkReply> reply_;
    QString file_;
    quint64 attempt_=0;
    bool enabled_=false, internet_=true, pending_=false, streaming_=false;
    std::chrono::steady_clock::time_point networkStart_{}, playbackStart_{};
    bool playbackStarting_=false;
};
}
