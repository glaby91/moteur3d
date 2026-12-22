#pragma once

#include "runtime_log_window.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QPushButton>
#include <QUuid>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include <functional>
#include <utility>

class V17SceneUpdateChecker final : public QObject {
public:
    explicit V17SceneUpdateChecker(QObject* parent=nullptr)
        : QObject(parent), network_(new QNetworkAccessManager(this)) {}

    // Compare the loaded civic scene with the manifest attached to the latest
    // moteur3d-scene release. The package remains untouched; accepted updates
    // are installed in the per-user data directory.
    void checkAtStartup(const QString& currentScene,const QString& currentRevision,
                        QWidget* window,std::function<void(const QString&)> integrate,
                        bool allowMissingScene=false,std::function<void()> keepLocal={}) {
        if(checking_||downloading_)return;
        expectedObjectScenePackage_=false;
        currentObjectScenePresent_=false;
        const bool isCivicScene=currentScene.endsWith(QStringLiteral("/benchmark-civic/scene.json"),
                                  Qt::CaseInsensitive) ||
           currentScene.endsWith(QStringLiteral("\\benchmark-civic\\scene.json"),
                                  Qt::CaseInsensitive);
        if(!isCivicScene&&!allowMissingScene)return;
        window_=window;
        integrate_=std::move(integrate);
        keepLocal_=std::move(keepLocal);
        currentRevision_=isCivicScene?currentRevision.trimmed():QString{};
        currentObjectScenePresent_=isCivicScene&&QFileInfo(
            QDir(QFileInfo(currentScene).absolutePath()).filePath(
                QStringLiteral("object-scene-v1.json"))).isFile();
        // A missing, unreadable or malformed local revision is not a valid
        // installed reference scene. It must not block a valid remote offer.
        if(revisionNumber(currentRevision_)<0)currentRevision_.clear();
        checking_=true;
        setStatus(QStringLiteral("Vérification de la scène de référence…"));
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
            QStringLiteral("GET https://api.github.com/repos/glaby91/moteur3d-scene/releases?per_page=100"));
        QNetworkRequest request(QUrl(QStringLiteral(
            "https://api.github.com/repos/glaby91/moteur3d-scene/releases?per_page=100")));
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setRawHeader("Accept","application/vnd.github+json");
        request.setTransferTimeout(5000);
        auto* releaseReply=network_->get(request);
        connect(releaseReply,&QNetworkReply::finished,this,[this,releaseReply]{
            const QByteArray releaseBytes=releaseReply->readAll();
            const int httpStatus=releaseReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            cse::runtime_log::write(QStringLiteral("Réseau"),
                releaseReply->error()==QNetworkReply::NoError?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential,
                QStringLiteral("GET versions de scène terminé : HTTP %1, %2 octets, %3.")
                    .arg(httpStatus).arg(releaseBytes.size())
                    .arg(releaseReply->error()==QNetworkReply::NoError?QStringLiteral("succès"):releaseReply->errorString()));
            const auto networkError=releaseReply->error();
            const QString error=releaseReply->errorString();
            releaseReply->deleteLater();
            if(networkError!=QNetworkReply::NoError){
                checking_=false;
                setStatus(currentRevision_.isEmpty()
                    ? QStringLiteral("Vérification GitHub indisponible ; aucune scène civique locale.")
                    : QStringLiteral("Vérification de scène indisponible ; la scène locale est conservée."));
                qInfo().noquote()<<"Scene update check unavailable:"<<error;
                    finishKeepLocal();
                return;
            }
            QJsonParseError parsing;
            const auto releaseDocument=QJsonDocument::fromJson(releaseBytes,&parsing);
            QJsonObject release;int newest=-1;
            const QRegularExpression reflectTag(QStringLiteral("^scene-reflect-(V17\\.\\d+)$"));
            for(const auto& value:releaseDocument.array()){
                const auto candidate=value.toObject();
                if(candidate.value("draft").toBool()||candidate.value("prerelease").toBool())continue;
                const auto match=reflectTag.match(candidate.value("tag_name").toString());
                const int revision=revisionNumber(match.captured(1));
                bool manifest=false,archive=false;
                for(const auto& a:candidate.value("assets").toArray()){
                    const auto asset=a.toObject();
                    if(asset.value("state").toString()!="uploaded")continue;
                    manifest|=asset.value("name").toString()=="SCENE_VERSION.json";
                    archive|=asset.value("name").toString()=="V17-scene.zip";
                }
                if(revision>newest&&manifest&&archive){newest=revision;release=candidate;}
            }
            const QString tag=release.value(QStringLiteral("tag_name")).toString().trimmed();
            QString manifestUrl,archiveUrl,manifestDigest,archiveDigest;
            QString objectArchiveUrl,objectArchiveDigest;
            const QString objectArchiveName=tag.mid(QStringLiteral("scene-reflect-").size())+
                QStringLiteral("-object-scene-v1.zip");
            const auto assets=release.value(QStringLiteral("assets")).toArray();
            for(const auto& value:assets){
                const auto asset=value.toObject();
                const QString name=asset.value(QStringLiteral("name")).toString();
                const QString url=asset.value(QStringLiteral("browser_download_url")).toString();
                if(name==QStringLiteral("SCENE_VERSION.json")){manifestUrl=url;manifestDigest=asset.value("digest").toString();}
                else if(name==QStringLiteral("V17-scene.zip")){archiveUrl=url;archiveDigest=asset.value("digest").toString();}
                else if(name==objectArchiveName){objectArchiveUrl=url;objectArchiveDigest=asset.value("digest").toString();}
            }
            const QString releasePrefix=QStringLiteral(
                "https://github.com/glaby91/moteur3d-scene/releases/download/");
            const bool objectArchiveAvailable=
                objectArchiveUrl==releasePrefix+tag+"/"+objectArchiveName &&
                QRegularExpression(QStringLiteral("^sha256:[a-f0-9]{64}$"))
                    .match(objectArchiveDigest).hasMatch();
            if(parsing.error!=QJsonParseError::NoError ||
               !QRegularExpression(QStringLiteral("^scene-reflect-V17\\.\\d+$")).match(tag).hasMatch() ||
               !QRegularExpression(QStringLiteral("^sha256:[a-f0-9]{64}$")).match(manifestDigest).hasMatch() ||
               !QRegularExpression(QStringLiteral("^sha256:[a-f0-9]{64}$")).match(archiveDigest).hasMatch() ||
               manifestUrl!=releasePrefix+tag+"/SCENE_VERSION.json" ||
               archiveUrl!=releasePrefix+tag+"/V17-scene.zip" ||
               !manifestUrl.startsWith(releasePrefix) ||
               !manifestUrl.endsWith(QStringLiteral("/SCENE_VERSION.json")) ||
               !archiveUrl.startsWith(releasePrefix) ||
               !archiveUrl.endsWith(QStringLiteral("/V17-scene.zip"))){
                checking_=false;
                setStatus(currentRevision_.isEmpty()
                    ? QStringLiteral("Publication de scène invalide ; aucune scène civique locale.")
                    : QStringLiteral("Publication de scène invalide ; la scène locale est conservée."));
                qWarning()<<"Invalid latest scene release metadata";
                    finishKeepLocal();
                return;
            }
            QNetworkRequest manifestRequest{QUrl(manifestUrl)};
            manifestRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                                         QNetworkRequest::NoLessSafeRedirectPolicy);
            manifestRequest.setTransferTimeout(5000);
            cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
                QStringLiteral("GET %1").arg(QUrl(manifestUrl).toString(QUrl::RemoveQuery)));
            auto* manifestReply=network_->get(manifestRequest);
            connect(manifestReply,&QNetworkReply::finished,this,
                    [this,manifestReply,archiveUrl,tag,manifestDigest,archiveDigest,objectArchiveUrl,objectArchiveDigest,objectArchiveAvailable]{
                const QByteArray bytes=manifestReply->readAll();
                const auto manifestError=manifestReply->error();
                const int httpStatus=manifestReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                cse::runtime_log::write(QStringLiteral("Réseau"),
                    manifestError==QNetworkReply::NoError?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential,
                    QStringLiteral("GET manifeste scène terminé : HTTP %1, %2 octets, %3.")
                        .arg(httpStatus).arg(bytes.size())
                        .arg(manifestError==QNetworkReply::NoError?QStringLiteral("succès"):manifestReply->errorString()));
                const QString manifestErrorText=manifestReply->errorString();
                manifestReply->deleteLater();
                checking_=false;
                if(manifestError!=QNetworkReply::NoError){
                    setStatus(currentRevision_.isEmpty()
                        ? QStringLiteral("Manifeste GitHub indisponible ; aucune scène civique locale.")
                        : QStringLiteral("Manifeste de scène indisponible ; la scène locale est conservée."));
                    qInfo().noquote()<<"Scene manifest fetch failed:"<<manifestErrorText;
                    finishKeepLocal();
                    return;
                }
                QJsonParseError manifestParsing;
                const auto document=QJsonDocument::fromJson(bytes,&manifestParsing);
                const auto manifest=document.object();
                const QString latest=manifest.value(QStringLiteral("revision")).toString().trimmed();
                if(QStringLiteral("sha256:")+QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())!=manifestDigest ||
                   manifest.value("channel").toString()!="reflect" || manifest.value("tag").toString()!=tag ||
                   manifestParsing.error!=QJsonParseError::NoError ||
                   manifest.value(QStringLiteral("repository")).toString()!=
                       QStringLiteral("glaby91/moteur3d-scene") ||
                   manifest.value(QStringLiteral("scene")).toString()!=
                       QStringLiteral("benchmark-civic/scene.json") ||
                   tag!=QStringLiteral("scene-reflect-%1").arg(latest) ||
                   revisionNumber(latest)<0){
                    setStatus(currentRevision_.isEmpty()
                        ? QStringLiteral("Manifeste GitHub invalide ; aucune scène civique locale.")
                        : QStringLiteral("Manifeste GitHub invalide ; la scène locale est conservée."));
                    qWarning()<<"Invalid latest scene manifest";
                    finishKeepLocal();
                    return;
                }
                const int latestNumber=revisionNumber(latest);
                const int currentNumber=revisionNumber(currentRevision_);
                const bool sameRevisionNeedsObjectPackage=
                    !currentRevision_.isEmpty()&&latestNumber==currentNumber&&
                    !currentObjectScenePresent_;
                if(!currentRevision_.isEmpty() &&
                   (latestNumber<currentNumber||
                    (latestNumber==currentNumber&&!sameRevisionNeedsObjectPackage))){
                    setStatus(QStringLiteral("Scène à jour (%1).").arg(currentRevision_),8000);
                    finishKeepLocal();
                    return;
                }
                if(sameRevisionNeedsObjectPackage&&!objectArchiveAvailable){
                    setStatus(QStringLiteral(
                        "Scène %1 présente, mais son paquet objet n’est pas publié.")
                        .arg(currentRevision_),15000);
                    finishKeepLocal();
                    return;
                }
                // Prefer the full companion package when advancing the native scene,
                // or when the installed revision lacks its object-scene sidecar.
                // It contains the exact native archive plus the descriptor and WOS scripts.
                const bool useObjectArchive=objectArchiveAvailable&&
                    (latestNumber>currentNumber||sameRevisionNeedsObjectPackage);
                QSettings settings(QStringLiteral("CSE WARP"),QStringLiteral("CSE WARP V17"));
                settings.remove(QStringLiteral("SceneReflect/DeferredRevision"));
                latestArchiveUrl_=useObjectArchive?objectArchiveUrl:archiveUrl;
                expectedArchiveDigest_=useObjectArchive?objectArchiveDigest:archiveDigest;
                expectedManifestDigest_=manifestDigest;
                expectedObjectScenePackage_=useObjectArchive;
                downloading_=true;
                setStatus(useObjectArchive
                    ?QStringLiteral("Téléchargement automatique de la scène %1 et de son paquet objet…").arg(latest)
                    :QStringLiteral("Téléchargement automatique de la scène %1…").arg(latest));
                beginDownload(latest,window_);
            });
        });
    }

    static int revisionNumber(const QString& revision) {
        static const QRegularExpression format(QStringLiteral("^V17\\.(\\d+)$"));
        const auto match=format.match(revision);
        bool ok=false;
        const int number=match.captured(1).toInt(&ok);
        return ok?number:-1;
    }

private:
    void setStatus(const QString& text,int timeout=0) {
        if(auto* status=window_?window_->findChild<QStatusBar*>():nullptr)
            status->showMessage(text,timeout);
    }

    QString dataRoot() const {
        QString root=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if(root.isEmpty())root=QDir::home().filePath(QStringLiteral(".cse-warp"));
        return QDir(root).filePath(QStringLiteral("CSE WARP/V17"));
    }

    void beginDownload(const QString& revision,QWidget* window) {
        window_=window;
        expectedRevision_=revision;
        const QString folder=QDir(dataRoot()).filePath(QStringLiteral("scene-updates"));
        if(!QDir().mkpath(folder)){
            fail(QStringLiteral("Impossible de créer le dossier utilisateur pour la scène."));
            return;
        }
        archivePath_=QDir(folder).filePath(revision+QStringLiteral(".zip"));
        archiveFile_=new QSaveFile(archivePath_,this);
        if(!archiveFile_->open(QIODevice::WriteOnly)){
            fail(QStringLiteral("Impossible d’écrire l’archive de scène téléchargée."));
            archiveFile_->deleteLater();archiveFile_=nullptr;
            return;
        }
        setStatus(QStringLiteral("Téléchargement de la scène %1…").arg(revision));
        if(latestArchiveUrl_.isEmpty()){
            fail(QStringLiteral("L’URL de l’archive de scène n’est pas définie."));
            return;
        }
        QNetworkRequest request{QUrl(latestArchiveUrl_)};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(30000); // inactivity timeout, not total download duration
        cse::runtime_log::write(QStringLiteral("Réseau"),cse::runtime_log::Level::Detailed,
            QStringLiteral("GET archive de scène : %1").arg(QUrl(latestArchiveUrl_).toString(QUrl::RemoveQuery)));
        auto* reply=network_->get(request);
        connect(reply,&QNetworkReply::readyRead,this,[this,reply]{
            if(archiveFile_ && archiveFile_->isOpen()){
                const QByteArray chunk=reply->readAll();
                if(archiveFile_->write(chunk)!=chunk.size()){
                    reply->abort();
                    fail(QStringLiteral("Échec d’écriture de l’archive de scène."));
                }
            }
        });
        connect(reply,&QNetworkReply::finished,this,[this,reply]{
            if(archiveFile_ && archiveFile_->isOpen()){
                const QByteArray tail=reply->readAll();
                if(!tail.isEmpty() && archiveFile_->write(tail)!=tail.size()){
                    archiveFile_->cancelWriting();
                }
            }
            const bool networkOk=reply->error()==QNetworkReply::NoError;
            const QString networkMessage=reply->errorString();
            const int httpStatus=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            cse::runtime_log::write(QStringLiteral("Réseau"),
                networkOk?cse::runtime_log::Level::Detailed:cse::runtime_log::Level::Essential,
                QStringLiteral("GET archive terminé : HTTP %1, %2.")
                    .arg(httpStatus).arg(networkOk?QStringLiteral("succès"):networkMessage));
            reply->deleteLater();
            const bool fileOk=archiveFile_ && archiveFile_->commit();
            if(archiveFile_){archiveFile_->deleteLater();archiveFile_=nullptr;}
            if(!networkOk||!fileOk){
                QFile::remove(archivePath_);
                fail(QStringLiteral("Téléchargement de la scène impossible : %1")
                    .arg(networkOk?QStringLiteral("écriture interrompue"):networkMessage));
                return;
            }
            QFile archive(archivePath_);QCryptographicHash hash(QCryptographicHash::Sha256);
            if(!archive.open(QIODevice::ReadOnly)||!hash.addData(&archive)||
               QStringLiteral("sha256:")+QString::fromLatin1(hash.result().toHex())!=expectedArchiveDigest_){
                archive.close();QFile::remove(archivePath_);fail(QStringLiteral("Empreinte SHA-256 de la scène invalide."));return;}
            archive.close();extractAndValidate();
        });
    }

    void extractAndValidate() {
        stagingPath_=QDir(dataRoot()).filePath(
            QStringLiteral("scene-updates/extract-")+QUuid::createUuid().toString(QUuid::WithoutBraces));
        if(!QDir().mkpath(stagingPath_)){
            fail(QStringLiteral("Impossible de préparer l’extraction de la scène."));
            return;
        }
        auto* process=new QProcess(this);
#if defined(_WIN32)
        QString safeArchive=archivePath_;
        QString safeStaging=stagingPath_;
        safeArchive.replace(QStringLiteral("'"),QStringLiteral("''"));
        safeStaging.replace(QStringLiteral("'"),QStringLiteral("''"));
        process->setProgram(QStringLiteral("powershell.exe"));
        process->setArguments({QStringLiteral("-NoProfile"),QStringLiteral("-NonInteractive"),
             QStringLiteral("-ExecutionPolicy"),QStringLiteral("Bypass"),
             QStringLiteral("-Command"),
             QStringLiteral("Expand-Archive -LiteralPath '%1' -DestinationPath '%2' -Force")
                .arg(safeArchive).arg(safeStaging)});
#else
        process->setProgram(QStringLiteral("unzip"));
        process->setArguments({QStringLiteral("-q"),QStringLiteral("-o"),archivePath_,
             QStringLiteral("-d"),stagingPath_});
#endif
        connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,
            [this,process](int code,QProcess::ExitStatus status){
                const QString details=QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
                process->deleteLater();
                if(code!=0||status!=QProcess::NormalExit){
                    fail(QStringLiteral("Extraction de scène échouée : %1").arg(details));
                    return;
                }
                validateAndInstall();
            });
        connect(process,&QProcess::errorOccurred,this,[this,process](QProcess::ProcessError){
            if(process->state()==QProcess::NotRunning){
                const QString details=process->errorString();
                process->deleteLater();
                fail(QStringLiteral("Outil d’extraction indisponible : %1").arg(details));
            }
        });
        process->start();
        setStatus(QStringLiteral("Extraction et validation de la scène %1…").arg(expectedRevision_));
    }

    static bool copyDirectory(const QString& source,const QString& destination) {
        QDir src(source);
        if(!src.exists()||!QDir().mkpath(destination))return false;
        for(const auto& name:src.entryList(QDir::Dirs|QDir::NoDotAndDotDot)){
            if(!copyDirectory(src.filePath(name),QDir(destination).filePath(name)))return false;
        }
        for(const auto& name:src.entryList(QDir::Files)){
            const QString target=QDir(destination).filePath(name);
            QFile::remove(target);
            if(!QFile::copy(src.filePath(name),target))return false;
        }
        return true;
    }

    void validateAndInstall() {
        const QString extractedManifest=QDir(stagingPath_).filePath(QStringLiteral("SCENE_VERSION.json"));
        QFile manifestFile(extractedManifest);
        if(!manifestFile.open(QIODevice::ReadOnly)){
            fail(QStringLiteral("L’archive ne contient pas SCENE_VERSION.json."));
            return;
        }
        QJsonParseError parsing;
        const auto manifestBytes=manifestFile.readAll();
        const auto manifest=QJsonDocument::fromJson(manifestBytes,&parsing).object();
        if(QStringLiteral("sha256:")+QString::fromLatin1(QCryptographicHash::hash(manifestBytes,QCryptographicHash::Sha256).toHex())!=expectedManifestDigest_){
            fail(QStringLiteral("Le manifeste extrait diffère de la publication."));return;}
        const QString sceneRelative=manifest.value(QStringLiteral("scene")).toString();
        if(parsing.error!=QJsonParseError::NoError ||
           manifest.value(QStringLiteral("repository")).toString()!=QStringLiteral("glaby91/moteur3d-scene") ||
           manifest.value(QStringLiteral("revision")).toString()!=expectedRevision_ ||
           sceneRelative!=QStringLiteral("benchmark-civic/scene.json")){
            fail(QStringLiteral("Le manifeste de l’archive ne correspond pas à la révision annoncée."));
            return;
        }
        const QString extractedScene=QDir(stagingPath_).filePath(sceneRelative);
        QFile sceneFile(extractedScene);
        if(!sceneFile.open(QIODevice::ReadOnly)){
            fail(QStringLiteral("L’archive ne contient pas benchmark-civic/scene.json."));
            return;
        }
        const auto scene=QJsonDocument::fromJson(sceneFile.readAll(),&parsing).object();
        const QString sceneRevision=scene.value(QStringLiteral("revision")).toString().trimmed();
        if(parsing.error!=QJsonParseError::NoError || sceneRevision!=expectedRevision_){
            fail(QStringLiteral("La révision de scene.json ne correspond pas au manifeste téléchargé."));
            return;
        }
        if(expectedObjectScenePackage_){
            QFile packageFile(QDir(stagingPath_).filePath(QStringLiteral("OBJECT_SCENE_PACKAGE.json")));
            if(!packageFile.open(QIODevice::ReadOnly)){
                fail(QStringLiteral("Le paquet objet ne contient pas OBJECT_SCENE_PACKAGE.json."));
                return;
            }
            QJsonParseError packageParsing;
            const auto packageBytes=packageFile.readAll();
            const auto package=QJsonDocument::fromJson(packageBytes,&packageParsing).object();
            const QString objectRelative=package.value(QStringLiteral("objectScenePath")).toString();
            const QString scriptsRelative=package.value(QStringLiteral("sceneScriptsPath")).toString();
            const QString objectDigest=package.value(QStringLiteral("objectSceneSha256")).toString();
            if(packageParsing.error!=QJsonParseError::NoError||
               package.value(QStringLiteral("schema")).toInt()!=1||
               package.value(QStringLiteral("sceneRevision")).toString()!=expectedRevision_||
               package.value(QStringLiteral("objectSceneSchema")).toString()!=
                   QStringLiteral("warp.object-scene/1")||
               package.value(QStringLiteral("nativeSceneChanged")).toBool(true)||
               objectRelative!=QStringLiteral("benchmark-civic/object-scene-v1.json")||
               scriptsRelative!=QStringLiteral("benchmark-civic/scripts/manifest.json")||
               !QRegularExpression(QStringLiteral("^[a-f0-9]{64}$")).match(objectDigest).hasMatch()){
                fail(QStringLiteral("Le manifeste du paquet objet est invalide ou incompatible."));
                return;
            }
            QFile objectFile(QDir(stagingPath_).filePath(objectRelative));
            if(!objectFile.open(QIODevice::ReadOnly)){
                fail(QStringLiteral("Le paquet objet ne contient pas son descripteur de scène."));
                return;
            }
            const auto objectBytes=objectFile.readAll();
            const QString actualObjectDigest=QString::fromLatin1(
                QCryptographicHash::hash(objectBytes,QCryptographicHash::Sha256).toHex());
            QJsonParseError objectParsing;
            const auto objectScene=QJsonDocument::fromJson(objectBytes,&objectParsing).object();
            if(actualObjectDigest!=objectDigest||
               objectParsing.error!=QJsonParseError::NoError||
               objectScene.value(QStringLiteral("schema")).toString()!=
                   QStringLiteral("warp.object-scene/1")||
               objectScene.value(QStringLiteral("revision")).toString()!=expectedRevision_){
                fail(QStringLiteral("Le descripteur objet ne correspond pas au manifeste du paquet."));
                return;
            }
            const QString scriptsManifest=QDir(stagingPath_).filePath(scriptsRelative);
            const QString scriptsRuntime=QDir(QFileInfo(scriptsManifest).absolutePath())
                .filePath(QStringLiteral("scene_runtime.wos"));
            if(!QFileInfo(scriptsManifest).isFile()||!QFileInfo(scriptsRuntime).isFile()){
                fail(QStringLiteral("Le paquet objet ne contient pas le bundle de scripts de scène."));
                return;
            }
        }
        const QString sourceDirectory=QFileInfo(extractedScene).absolutePath();
        const QString destination=QDir(dataRoot()).filePath(
            QStringLiteral("reflect-scenes/%1/benchmark-civic").arg(expectedRevision_));
        QDir(destination).removeRecursively();
        if(!copyDirectory(sourceDirectory,destination)){
            fail(QStringLiteral("Impossible d’installer la scène %1 dans le dossier utilisateur.")
                 .arg(expectedRevision_));
            return;
        }
        const QString installedScene=QDir(destination).filePath(QStringLiteral("scene.json"));
        if(!QFileInfo::exists(installedScene)){
            fail(QStringLiteral("La scène installée est incomplète."));
            return;
        }
        QFile::remove(archivePath_);
        QDir(stagingPath_).removeRecursively();
        const bool installedObjectScenePackage=expectedObjectScenePackage_;
        downloading_=false;
        expectedObjectScenePackage_=false;
        currentObjectScenePresent_=installedObjectScenePackage;
        setStatus(QStringLiteral("Scène %1 téléchargée et validée.")
                  .arg(expectedRevision_),15000);
        keepLocal_={};
        if(integrate_)integrate_(installedScene);
    }

    void finishKeepLocal(){auto callback=std::exchange(keepLocal_,{});if(callback)callback();}
    void fail(const QString& message) {
        checking_=false;
        downloading_=false;
        expectedObjectScenePackage_=false;
        setStatus(message,20000);
        qWarning().noquote()<<message;
        if(window_)QMessageBox::warning(window_,QStringLiteral("Mise à jour de la scène"),message);
        finishKeepLocal();
    }

    QNetworkAccessManager* network_=nullptr;
    QSaveFile* archiveFile_=nullptr;
    QWidget* window_=nullptr;
    std::function<void(const QString&)> integrate_;
    std::function<void()> keepLocal_;
    QString currentRevision_;
    QString latestArchiveUrl_;
    QString expectedArchiveDigest_,expectedManifestDigest_;
    QString expectedRevision_;
    bool expectedObjectScenePackage_=false;
    bool currentObjectScenePresent_=false;
    QString archivePath_;
    QString stagingPath_;
    bool checking_=false;
    bool downloading_=false;
};
