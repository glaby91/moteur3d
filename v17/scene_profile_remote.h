#pragma once
#include "runtime_log_window.h"
#include "scene_profile_policy.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <memory>
#include <functional>
namespace cse::scene_profiles {
// Only accept the independently published archives from our scene repository.
// Downloads are installed in isolated immutable directories, not over MASTER.
class Remote final : public QObject {
    QNetworkAccessManager network_{this};
    using Done=std::function<void(QString,QString)>;
    struct Job {
        QString profile,tag,digest,url,archive,stage;
        QPair<int,int> version{-1,-1};
        std::shared_ptr<QTemporaryDir> temp;
        std::shared_ptr<QSaveFile> file;
        Done done;
        bool finished=false;
    };
    void finish(const std::shared_ptr<Job>& j,QString p={},QString error={}){
        if(j->finished)return;j->finished=true;
        auto cb=std::move(j->done);if(cb)cb(std::move(p),std::move(error));
    }
    static QNetworkRequest request(const QString& url,int timeout){
        QNetworkRequest r{QUrl(url)};
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
        r.setRawHeader("User-Agent","CSE-WARP-V17");
        r.setTransferTimeout(timeout);return r;
    }
    void extract(const std::shared_ptr<Job>& j){
        auto* p=new QProcess(this);
        j->stage=j->temp->filePath(QStringLiteral("stage"));
        if(!QDir().mkpath(j->stage)){p->deleteLater();finish(j,{},QStringLiteral("Dossier d'extraction inaccessible"));return;}
#if defined(_WIN32)
        QString a=j->archive,b=j->stage;a.replace("'","''");b.replace("'","''");
        p->setProgram(QStringLiteral("powershell.exe"));
        p->setArguments({QStringLiteral("-NoProfile"),QStringLiteral("-NonInteractive"),QStringLiteral("-Command"),
            QStringLiteral("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -ErrorAction Stop").arg(a,b)});
#else
        p->setProgram(QStringLiteral("unzip"));p->setArguments({QStringLiteral("-q"),j->archive,QStringLiteral("-d"),j->stage});
#endif
        connect(p,&QProcess::errorOccurred,this,[this,j,p](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart){finish(j,{},p->errorString());p->deleteLater();}
        });
        connect(p,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,j,p](int code,QProcess::ExitStatus status){
            p->deleteLater();if(j->finished)return;
            const auto candidate=validated(j->stage,j->profile);
            const auto actual=revision(candidate);
            if(code||status!=QProcess::NormalExit||candidate.isEmpty()||actual.first!=j->version.first||
                (j->profile==QStringLiteral("lt")&&actual.second!=j->version.second)){
                finish(j,{},QStringLiteral("Archive ou profil invalide"));return;
            }
            const QString dest=cacheRoot()+QStringLiteral("/")+j->profile+QStringLiteral("/")+j->tag;
            const auto existing=validated(dest,j->profile);
            if(!existing.isEmpty()){finish(j,existing);return;}
            if(!QDir().mkpath(QFileInfo(dest).absolutePath())||!QDir().rename(j->stage,dest)){
                finish(j,{},QStringLiteral("Installation du profil impossible"));return;
            }
            finish(j,validated(dest,j->profile));
        });
        p->start();
    }
    void download(const std::shared_ptr<Job>& j){
        const QString root=cacheRoot();
        if(!QDir().mkpath(root)){finish(j,{},QStringLiteral("Cache inaccessible"));return;}
        j->temp=std::make_shared<QTemporaryDir>(root+QStringLiteral("/download-XXXXXX"));
        if(!j->temp->isValid()){finish(j,{},QStringLiteral("Dossier temporaire inaccessible"));return;}
        j->archive=j->temp->filePath(QStringLiteral("profile.zip"));
        j->file=std::make_shared<QSaveFile>(j->archive);
        if(!j->file->open(QIODevice::WriteOnly)){finish(j,{},j->file->errorString());return;}
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
            QStringLiteral("GET profil de scène %1 : %2.")
                .arg(j->profile,QUrl(j->url).toString(QUrl::RemoveQuery)));
        auto* reply=network_.get(request(j->url,30000));
        connect(reply,&QNetworkReply::readyRead,this,[j,reply]{
            const auto data=reply->readAll();if(j->file->write(data)!=data.size())reply->abort();
        });
        connect(reply,&QNetworkReply::finished,this,[this,j,reply]{
            const auto tail=reply->readAll();
            const int httpStatus=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const bool networkOk=reply->error()==QNetworkReply::NoError;
            const QString error=reply->errorString();
            const bool ok=networkOk&&j->file->write(tail)==tail.size()&&j->file->commit();
            cse::runtime_log::write(QStringLiteral("Réseau"),
                ok?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential,
                QStringLiteral("GET archive profil %1 terminé : HTTP %2, %3.")
                    .arg(j->profile).arg(httpStatus)
                    .arg(ok?QStringLiteral("succès"):error));
            reply->deleteLater();
            if(!ok){j->file->cancelWriting();finish(j,{},error);return;}
            QFile file(j->archive);QCryptographicHash hash(QCryptographicHash::Sha256);
            if(!file.open(QIODevice::ReadOnly)||!hash.addData(&file)||
                QStringLiteral("sha256:")+QString::fromLatin1(hash.result().toHex())!=j->digest){
                finish(j,{},QStringLiteral("SHA-256 du profil invalide"));return;
            }
            file.close();extract(j);
        });
    }
public:
    explicit Remote(QObject* parent):QObject(parent){}
    void resolve(const QString& profile,const QString& local,Done done){
        auto j=std::make_shared<Job>();j->profile=profile;j->done=std::move(done);
        if(qEnvironmentVariableIntValue("CSE_WARP_SCENE_OFFLINE")==1){finish(j,local,QStringLiteral("Mode hors ligne : profil local"));return;}
        if(profile==QStringLiteral("nru")){finish(j,{},QStringLiteral("Format NRU distinct, aucune archive NRU publiée"));return;}
        const QString releasesUrl=QStringLiteral("https://api.github.com/repos/glaby91/moteur3d-scene/releases?per_page=100");
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
            QStringLiteral("GET profils publiés : %1.").arg(releasesUrl));
        auto* reply=network_.get(request(releasesUrl,3000));
        QTimer::singleShot(3500,reply,[reply]{if(reply->isRunning())reply->abort();});
        connect(reply,&QNetworkReply::finished,this,[this,j,reply,local]{
            const bool ok=reply->error()==QNetworkReply::NoError;
            const int httpStatus=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QString error=reply->errorString();
            const QByteArray response=reply->readAll();
            cse::runtime_log::write(QStringLiteral("Réseau"),
                ok?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential,
                QStringLiteral("GET profils publiés terminé : HTTP %1, %2 octets, %3.")
                    .arg(httpStatus).arg(response.size()).arg(ok?QStringLiteral("succès"):error));
            QJsonParseError err;const auto doc=QJsonDocument::fromJson(response,&err);
            reply->deleteLater();
            if(!ok||err.error!=QJsonParseError::NoError||!doc.isArray()){
                finish(j,local,QStringLiteral("GitHub indisponible : profil local conservé"));return;
            }
            const QString assetName=QStringLiteral("ZScene-")+j->profile+QStringLiteral(".zip");
            const QRegularExpression tagPattern(QStringLiteral("^scene-profiles-V17\\.(\\d+)-LT(\\d+)-[a-f0-9]{8}$"));
            for(const auto& item:doc.array()){
                const auto release=item.toObject();if(release.value("draft").toBool())continue;
                const auto tag=release.value("tag_name").toString();
                const auto match=tagPattern.match(tag);if(!match.hasMatch())continue;
                QPair<int,int> version{match.captured(1).toInt(),match.captured(2).toInt()};
                if(version<=j->version)continue;
                for(const auto& item:release.value("assets").toArray()){
                    const auto a=item.toObject();
                    if(a.value("name").toString()!=assetName||a.value("state").toString()!=QStringLiteral("uploaded"))continue;
                    const auto digest=a.value("digest").toString();
                    const auto url=a.value("browser_download_url").toString();
                    if(!QRegularExpression(QStringLiteral("^sha256:[a-f0-9]{64}$")).match(digest).hasMatch()||
                        url!=QStringLiteral("https://github.com/glaby91/moteur3d-scene/releases/download/")+tag+QStringLiteral("/")+assetName)continue;
                    j->version=version;j->tag=tag;j->digest=digest;j->url=url;break;
                }
            }
            const auto localRev=revision(local);
            const QPair<int,int> comparable{j->version.first,j->profile==QStringLiteral("lt")?j->version.second:0};
            if(j->tag.isEmpty()||(!local.isEmpty()&&localRev>=comparable)){
                finish(j,local,j->tag.isEmpty()?QStringLiteral("Aucune publication de profil compatible"):QString{});return;
            }
            // Failed downloads must retain a previously validated local profile.
            auto cb=std::move(j->done);
            j->done=[cb=std::move(cb),local](QString path,QString error){cb(path.isEmpty()?local:path,error);};
            download(j);
        });
    }
};
}
