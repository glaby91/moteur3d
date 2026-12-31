#include "update_service.h"
#include <QApplication>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QElapsedTimer>
#include <functional>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QPair>
#include <QProgressBar>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace cse::warp::viewer {
namespace {
const QString repo="glaby91/moteur3d";
const QString branch=QString::fromUtf8(WARP_GIT_BRANCH);
const QString installed=QString::fromUtf8(WARP_GIT_FULL_SHA).toLower();
bool shaValid(const QString& s) {
    static const QRegularExpression re("^[0-9a-f]{40}$"); return re.match(s).hasMatch();
}
bool hashValid(const QString& s) {
    static const QRegularExpression re("^[0-9a-f]{64}$"); return re.match(s).hasMatch();
}
QString branchPrefix() {
    return "warp-v18-"+QString::fromLatin1(QCryptographicHash::hash(branch.toUtf8(),QCryptographicHash::Sha256).toHex().left(12))+"-";
}
QByteArray readFile(const QString& path) {
    QFile f(path); return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();
}
QJsonObject readJson(const QString& path) { return QJsonDocument::fromJson(readFile(path)).object(); }
bool writeJson(const QString& path,const QJsonObject& value) {
    QSaveFile f(path); const auto bytes=QJsonDocument(value).toJson();
    return f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size() && f.commit();
}
QString fileHash(const QString& path) {
    QFile f(path); if(!f.open(QIODevice::ReadOnly))return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&f)?QString::fromLatin1(hash.result().toHex()):QString();
}
struct Response { int code=0; QByteArray body; };
Response get(QNetworkAccessManager& net,const QString& path,const QString& repository=repo) {
    QNetworkRequest req(QUrl("https://api.github.com/repos/"+repository+path));
    req.setRawHeader("Accept","application/vnd.github+json");
    req.setRawHeader("User-Agent","CSE-WARP-updater");
    const auto token=qgetenv("CSE_WARP_UPDATE_GITHUB_TOKEN");
    if(!token.isEmpty())req.setRawHeader("Authorization","Bearer "+token);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    auto* reply=net.get(req); QEventLoop loop; QTimer timer; timer.setSingleShot(true);
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QObject::connect(&timer,&QTimer::timeout,&loop,&QEventLoop::quit);
    timer.start(30000); loop.exec();
    Response r;
    if(reply->isFinished()) {r.code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();r.body=reply->readAll();}
    else reply->abort();
    reply->deleteLater();return r;
}
bool allowedDownload(const QUrl& u) {
    return u.scheme()=="https" && (u.host()=="release-assets.githubusercontent.com" ||
        u.host()=="objects.githubusercontent.com" || u.host()=="github.com");
}
// The API request may carry a token. Redirected requests never carry it.
bool download(QNetworkAccessManager& net,qint64 asset,const QString& path,const QString& expected,const std::function<void(qint64)>& progress) {
    QUrl url("https://api.github.com/repos/"+repo+"/releases/assets/"+QString::number(asset));
    for(int redirects=0;redirects<4;++redirects) {
        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        req.setRawHeader("Accept","application/octet-stream");req.setRawHeader("User-Agent","CSE-WARP-updater");
        if(redirects==0) {const auto token=qgetenv("CSE_WARP_UPDATE_GITHUB_TOKEN");
            if(!token.isEmpty())req.setRawHeader("Authorization","Bearer "+token);}
        QSaveFile out(path); if(!out.open(QIODevice::WriteOnly))return false;
        QCryptographicHash hash(QCryptographicHash::Sha256); qint64 size=0; bool failed=false;
        QElapsedTimer clock; clock.start();
        auto* reply=net.get(req); QEventLoop loop; QTimer timer; timer.setSingleShot(true);
        auto consume=[&] {
            const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if(code!=200)return;
            const auto data=reply->readAll(); size+=data.size();
            if(size>qint64(2)*1024*1024*1024 || out.write(data)!=data.size()) {failed=true;reply->abort();return;}
            hash.addData(data);
            if(clock.elapsed()>=250) {progress(size);clock.restart();}
        };
        QObject::connect(reply,&QNetworkReply::readyRead,&loop,consume);
        QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
        QObject::connect(&timer,&QTimer::timeout,&loop,&QEventLoop::quit);
        timer.start(15*60*1000);loop.exec();
        const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto location=reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
        if(reply->isFinished() && code==200 && !failed)consume();
        const bool ok=reply->isFinished() && reply->error()==QNetworkReply::NoError && code==200 &&
            !failed && size>0 && QString::fromLatin1(hash.result().toHex())==expected;
        if(!reply->isFinished())reply->abort();
        reply->deleteLater();
        if(ok)return out.commit();
        out.cancelWriting();
        url=url.resolved(location);
        if(code<300 || code>=400 || !allowedDownload(url))return false;
    }
    return false;
}
}
int runSceneUpdateCheck(const QStringList& args) {
    const int d=args.indexOf("--update-dir"), s=args.indexOf("--scene-dir");
    if(d<0 || s<0) return 2;
    const QString dir=args.value(d+1), scene=args.value(s+1);
    if(dir.isEmpty() || scene.isEmpty() || !QDir().mkpath(dir)) return 2;
    const QString statusPath=QDir(dir).filePath("scene-status.json");
    auto finish=[&](const QString& state,const QString& message,QJsonObject extra=QJsonObject{}) {
        extra.insert("state",state); extra.insert("message",message);
        writeJson(statusPath,extra);
    };
    // Scene versions are independent of the WARP executable version.
    static const QRegularExpression revisionPattern("^SCENE-([0-9]+)[.]([0-9]+)$");
    static const QRegularExpression tagPattern("^scene-civic-main-(SCENE-[0-9]+[.][0-9]+)$");
    const auto pack=readJson(QDir(scene).filePath("scene-resources.json"));
    const QString sceneId=pack.value("sceneId").toString("civic-main");
    const QString current=pack.value("sceneVersion").toString();
    const QString displayCurrent=current.isEmpty() ? pack.value("sceneRevision").toString() : current;
    const auto localMatch=revisionPattern.match(current);
    if(sceneId!="civic-main" || (!current.isEmpty() && !localMatch.hasMatch())) {
        finish("unknown","Identifiant ou version de scène locale inconnus.",{{"current",displayCurrent}});
        return 0;
    }
    auto versionOf=[&](const QString& version) {
        const auto match=revisionPattern.match(version);
        return qMakePair(match.captured(1).toLongLong(),match.captured(2).toLongLong());
    };
    const auto local=versionOf(current);
    QNetworkAccessManager net;
    QString latest,tag;
    QPair<qlonglong,qlonglong> best(-1,-1);
    for(int page=1;page<=10;++page) {
        const auto response=get(net,"/releases?per_page=100&page="+QString::number(page),"glaby91/moteur3d-scene");
        if(response.code!=200) {
            finish("error",QString("Vérification de la scène impossible (GitHub %1).").arg(response.code),{{"current",displayCurrent}});
            return 1;
        }
        const auto releases=QJsonDocument::fromJson(response.body).array();
        for(const auto& item:releases) {
            const auto release=item.toObject();
            if(release.value("draft").toBool() || release.value("prerelease").toBool()) continue;
            const QString candidate=release.value("tag_name").toString();
            const auto match=tagPattern.match(candidate);
            if(!match.hasMatch()) continue;
            const QString rev=match.captured(1);
            const auto number=versionOf(rev);
            if(number>best) {best=number;latest=rev;tag=candidate;}
        }
        if(releases.size()<100) break;
    }
    if(tag.isEmpty()) {
        finish("unknown","Aucune publication officielle de cette scène reconnue.",{{"current",displayCurrent}});
        return 0;
    }
    const QJsonObject details{{"sceneId",sceneId},{"current",displayCurrent},{"latest",latest},
        {"url","https://github.com/glaby91/moteur3d-scene/releases/tag/"+tag}};
    if(current.isEmpty() || best>local) finish("available","Nouvelle scène "+latest+" disponible (locale "+displayCurrent+").",details);
    else finish("current","Scène locale "+current+" · dernière publication "+latest+".",details);
    return 0;
}
int runUpdateCheck(const QStringList& args) {
    const int i=args.indexOf("--update-dir"); if(i<0)return 2;
    const QString dir=args.value(i+1); if(dir.isEmpty() || !QDir().mkpath(dir))return 2;
    const QString statusPath=QDir(dir).filePath("status.json"), package=QDir(dir).filePath("package.zip");
    QLockFile lock(QDir(dir).filePath("check.lock"));
    if(!lock.tryLock(0))return 2;
    const auto stagedPath=QDir(dir).filePath("staged.json");
    auto finish=[&](const QString& state,const QString& message,QJsonObject extra=QJsonObject{}) {
        extra.insert("state",state);extra.insert("message",message);extra.insert("branch",branch);
        extra.insert("installed",installed);writeJson(statusPath,extra);
    };
    if(!shaValid(installed) || branch=="local") {finish("disabled","Compilation locale sans branche et commit Git identifiés.");return 0;}
    QNetworkAccessManager net;
    const auto headResponse=get(net,"/commits/"+QString::fromLatin1(QUrl::toPercentEncoding(branch)));
    const auto head=QJsonDocument::fromJson(headResponse.body).object().value("sha").toString().toLower();
    if(headResponse.code!=200 || !shaValid(head)) {
        finish("error","La branche de cette version est inaccessible sur GitHub.");return 1;
    }
    auto relation=[&](const QString& base,const QString& target) {
        if(base==target)return QString("identical");
        const auto response=get(net,"/compare/"+base+"..."+target);
        return response.code==200 ? QJsonDocument::fromJson(response.body).object().value("status").toString() : QString();
    };
    QString bestCommit,bestDigest,bestDeltaDigest;
    qint64 bestAsset=0,bestSize=0,bestDeltaAsset=0,bestDeltaSize=0;
    for(int page=1;page<=10;++page) {
        const auto response=get(net,"/releases?per_page=100&page="+QString::number(page));
        if(response.code!=200) {finish("error",QString("GitHub inaccessible (%1).").arg(response.code));return 1;}
        const auto releases=QJsonDocument::fromJson(response.body).array();
        for(const auto& item:releases) {
            const auto release=item.toObject();
            if(release.value("draft").toBool())continue;
            const auto tag=release.value("tag_name").toString();
            if(!tag.startsWith(branchPrefix()))continue;
            const auto manifest=QJsonDocument::fromJson(release.value("body").toString().toUtf8()).object();
            const auto commit=manifest.value("commit").toString().toLower();
            const auto digest=manifest.value("sha256").toString().toLower();
            if(manifest.value("schema").toInt()!=1 || manifest.value("branch").toString()!=branch ||
               !shaValid(commit) || tag!=branchPrefix()+commit || !hashValid(digest) ||
               manifest.value("asset").toString()!="CSE-WARP-Windows-x64.zip")continue;
            if(relation(bestCommit.isEmpty()?installed:bestCommit,commit)!="ahead")continue;
            const auto onBranch=relation(commit,head);
            if(onBranch!="ahead" && onBranch!="identical")continue;
            qint64 asset=0,size=0;
            for(const auto& a:release.value("assets").toArray()) {
                const auto o=a.toObject(); if(o.value("name").toString()==manifest.value("asset").toString()) {
                    asset=o.value("id").toVariant().toLongLong();size=o.value("size").toVariant().toLongLong();
                }
            }
            if(asset<=0)continue;
            bestCommit=commit;bestDigest=digest;bestAsset=asset;bestSize=size;
            bestDeltaAsset=0;bestDeltaSize=0;bestDeltaDigest.clear();
            const auto modules=manifest.value("modules").toObject();
            const auto deltaDigest=modules.value("sha256").toString().toLower();
            if(modules.value("schema").toInt()==1 &&
               modules.value("base_commit").toString().toLower()==installed &&
               modules.value("asset").toString()=="CSE-WARP-Modules-x64.zip" && hashValid(deltaDigest)) {
                for(const auto& a:release.value("assets").toArray()) {
                    const auto o=a.toObject();
                    if(o.value("name").toString()!="CSE-WARP-Modules-x64.zip")continue;
                    const auto id=o.value("id").toVariant().toLongLong();
                    const auto bytes=o.value("size").toVariant().toLongLong();
                    if(id>0 && bytes>0 && bytes<size) {
                        bestDeltaAsset=id;bestDeltaSize=bytes;bestDeltaDigest=deltaDigest;
                    }
                }
            }
            if(bestCommit==head)break;
        }
        if(bestCommit==head || releases.size()<100)break;
    }
    if(!bestCommit.isEmpty()) {
        QString digest=bestDigest,kind="full";
        qint64 downloadSize=bestSize;
        auto progress=[&](qint64 received) {
            finish("downloading","Téléchargement de la mise à jour…",
                {{"received",double(received)},{"total",double(downloadSize)}});
        };
        bool ready=false;
        if(bestDeltaAsset>0) {
            downloadSize=bestDeltaSize;
            ready=fileHash(package)==bestDeltaDigest || download(net,bestDeltaAsset,package,bestDeltaDigest,progress);
            if(ready){digest=bestDeltaDigest;kind="modules";}
        }
        // A missing or invalid delta never prevents a verified full update.
        if(!ready) {
            downloadSize=bestSize;
            ready=fileHash(package)==bestDigest || download(net,bestAsset,package,bestDigest,progress);
        }
        if(!ready) {
            finish("error","Téléchargement ou vérification SHA-256 impossible.");return 1;
        }
        if(!writeJson(stagedPath,{{"state","ready"},{"branch",branch},{"installed",installed},
                {"commit",bestCommit},{"sha256",digest},{"package_kind",kind}})) {
            finish("error","Impossible de mémoriser la mise à jour.");return 1;
        }
        finish("ready",kind=="modules" ? "Modules vérifiés, prêts pour la fermeture de WARP."
                                       : "Mise à jour vérifiée, prête pour la fermeture de WARP.",
            {{"commit",bestCommit},{"sha256",digest},{"package_kind",kind}});return 0;
    }
    QFile::remove(stagedPath);
    finish("current","Aucune version plus récente publiée pour cette branche.");return 0;
}

UpdateService::UpdateService(QObject* parent):QObject(parent) {
    directory_=QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
        .filePath("updates/"+QString::fromLatin1(QCryptographicHash::hash((branch+":"+installed).toUtf8(),
            QCryptographicHash::Sha256).toHex().left(24)));
    QDir().mkpath(directory_);
    process_=new QProcess(this);
    sceneProcess_=new QProcess(this);
    connect(sceneProcess_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e) {
        if(e==QProcess::FailedToStart) {
            writeJson(QDir(directory_).filePath("scene-status.json"),{{"state","error"},{"message","Démarrage du contrôle de scène impossible."}});
            refresh();
        }
    });
    connect(sceneProcess_,&QProcess::finished,this,[this](int,QProcess::ExitStatus){refresh();});
    connect(process_,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e) {
        if(e==QProcess::FailedToStart) {
            writeJson(QDir(directory_).filePath("status.json"),{{"state","error"},{"message","Démarrage du contrôle impossible."}});
            refresh();
        }
    });
    connect(process_,&QProcess::finished,this,[this](int,QProcess::ExitStatus){refresh();});
    auto* timer=new QTimer(this);timer->setInterval(500);
    connect(timer,&QTimer::timeout,this,[this]{if(process_->state()!=QProcess::NotRunning || sceneProcess_->state()!=QProcess::NotRunning)refresh();});
    timer->start();
}
void UpdateService::startAutomatic(QWidget* parent) {
    const auto resultPath=QDir(directory_).filePath("install-result.json");
    const auto result=readJson(resultPath);
    const auto state=result.value("state").toString();
    if(state=="error" || state=="starting") {
        const auto message=result.value("message").toString("Installation interrompue.");
        QMessageBox::warning(parent,"CSE WARP — Mise à jour",
            message+"\nJournal : "+QDir(directory_).filePath("install.log"));
        QFile::remove(resultPath);
    }
    if(QSettings().value("updates/automatic",true).toBool()) {
        showDialog(parent);
        startupDialog_=true;
        check();
    }
}
void UpdateService::check() {
    if(process_->state()!=QProcess::NotRunning)return;
    writeJson(QDir(directory_).filePath("status.json"),{{"state","checking"},{"message","Vérification de la branche "+branch+"…"}});
    refresh();
    process_->start(QCoreApplication::applicationFilePath(),{"--update-check","--update-dir",directory_});
    if(sceneProcess_->state()==QProcess::NotRunning && !sceneDirectory_.isEmpty()) {
        writeJson(QDir(directory_).filePath("scene-status.json"),{{"state","checking"},{"message","Vérification de la scène…"}});
        sceneProcess_->start(QCoreApplication::applicationFilePath(),
            {"--scene-update-check","--update-dir",directory_,"--scene-dir",sceneDirectory_});
    }
    refresh();
}
void UpdateService::refresh() {
    const auto state=readJson(QDir(directory_).filePath("status.json"));
    const auto message=state.value("message").toString("Aucune vérification effectuée.");
    if(status_)status_->setText(message);
    const auto sceneState=readJson(QDir(directory_).filePath("scene-status.json"));
    if(sceneStatus_) {
        const QString sceneMessage=sceneState.value("message").toString("Aucune vérification de scène effectuée.");
        const QUrl url(sceneState.value("url").toString());
        const bool link=sceneState.value("state").toString()=="available" && url.scheme()=="https" &&
            url.host()=="github.com" && url.path().startsWith("/glaby91/moteur3d-scene/releases/tag/");
        sceneStatus_->setText(sceneMessage.toHtmlEscaped()+(link ? " · <a href=\""+url.toString().toHtmlEscaped()+"\">Voir la publication</a>" : ""));
    }
    if(startupDialog_ && dialog_ && state.value("state")=="current" && sceneState.value("state")=="current") {
        QTimer::singleShot(1800,this,[this]{if(startupDialog_ && dialog_) {dialog_->close();startupDialog_=false;}});
    }
    if(dialog_) {
        auto* bar=dialog_->findChild<QProgressBar*>("updateProgress");
        if(bar) {
            const auto code=state.value("state").toString();
            bar->setVisible(code=="checking" || code=="downloading");
            const double total=state.value("total").toDouble();
            if(total>0) {bar->setRange(0,100);bar->setValue(int(100*state.value("received").toDouble()/total));}
            else bar->setRange(0,0);
        }
        auto* button=dialog_->findChild<QPushButton*>("installUpdate");
        if(button)button->setEnabled(state.value("state")=="ready");
    }
}
void UpdateService::showDialog(QWidget* parent) {
    if(parent)startupDialog_=false;
    if(dialog_) {dialog_->show();dialog_->raise();dialog_->activateWindow();return;}
    dialog_=new QDialog(parent);dialog_->setAttribute(Qt::WA_DeleteOnClose);
    dialog_->setWindowFlag(Qt::Window,true);dialog_->setWindowTitle("CSE WARP — Mises à jour");dialog_->resize(480,240);
    auto* layout=new QVBoxLayout(dialog_);
    auto* info=new QLabel("Branche fixe : "+branch+"\nCommit : "+installed,dialog_);info->setWordWrap(true);
    layout->addWidget(info);
    automatic_=new QCheckBox("Vérifier au démarrage et installer à la fermeture",dialog_);
    automatic_->setChecked(QSettings().value("updates/automatic",true).toBool());
    layout->addWidget(automatic_);
    connect(automatic_,&QCheckBox::toggled,this,[](bool on){QSettings().setValue("updates/automatic",on);});
    status_=new QLabel(dialog_);status_->setWordWrap(true);layout->addWidget(status_);
    sceneStatus_=new QLabel(dialog_);sceneStatus_->setWordWrap(true);sceneStatus_->setOpenExternalLinks(true);
    sceneStatus_->setTextFormat(Qt::RichText);layout->addWidget(sceneStatus_);
    auto* bar=new QProgressBar(dialog_);bar->setObjectName("updateProgress");layout->addWidget(bar);
    auto* buttons=new QHBoxLayout;auto* checkButton=new QPushButton("Vérifier maintenant",dialog_);
    auto* installButton=new QPushButton("Installer et redémarrer",dialog_);installButton->setObjectName("installUpdate");
    buttons->addWidget(checkButton);buttons->addWidget(installButton);layout->addLayout(buttons);
    connect(checkButton,&QPushButton::clicked,this,[this]{check();});
    connect(installButton,&QPushButton::clicked,this,[this]{
        if(QMessageBox::question(dialog_,"Installer la mise à jour","Fermer WARP et le redémarrer après installation ?")==QMessageBox::Yes) {
            installRequested_=true;restart_=true;QApplication::quit();
        }
    });
    connect(dialog_,&QObject::destroyed,this,[this]{dialog_=nullptr;status_=nullptr;sceneStatus_=nullptr;automatic_=nullptr;startupDialog_=false;});
    refresh();dialog_->show();
}
void UpdateService::install(bool restart) {
#ifdef _WIN32
    const auto stagedPath=QDir(directory_).filePath("staged.json");
    if(!QFile::exists(stagedPath))return;
    const auto resultPath=QDir(directory_).filePath("install-result.json");
    auto fail=[&](const QString& message) {
        writeJson(resultPath,{{"state","error"},{"message",message}});
    };
    const auto state=readJson(stagedPath);
    const auto digest=state.value("sha256").toString(), commit=state.value("commit").toString();
    const auto package=QDir(directory_).filePath("package.zip");
    if(state.value("state")!="ready" || state.value("branch")!=branch || state.value("installed")!=installed ||
       !shaValid(commit) || !hashValid(digest) || fileHash(package)!=digest) {
        fail("Le paquet de mise à jour ou son identité est invalide.");
        return;
    }
    for(const QString& name:{QString("install.ps1"),QString("Warp-PathSafety.ps1")}) {
        QFile resource(":/updater/"+name);
        if(!resource.open(QIODevice::ReadOnly)) {fail("Script d’installation introuvable : "+name);return;}
        QSaveFile out(QDir(directory_).filePath(name));const auto bytes=resource.readAll();
        if(!out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit()) {
            fail("Impossible de préparer le script d’installation : "+name);
            return;
        }
    }
    const auto script=QDir(directory_).filePath("install.ps1");
    const auto systemRoot=QString::fromLocal8Bit(qgetenv("SystemRoot"));
    const auto powershell=QDir(systemRoot).filePath("System32/WindowsPowerShell/v1.0/powershell.exe");
    if(systemRoot.isEmpty() || !QFile::exists(powershell)) {
        fail("Windows PowerShell est introuvable.");
        return;
    }
    QStringList args{"-NoProfile","-NonInteractive","-WindowStyle","Hidden","-ExecutionPolicy","Bypass","-File",script,
        "-ProcessId",QString::number(QCoreApplication::applicationPid()),"-InstallDir",QCoreApplication::applicationDirPath(),
        "-StageDir",directory_,"-ExpectedHash",digest,"-Branch",branch,"-Commit",commit,"-Installed",installed};
    if(restart)args<<"-Restart";
    if(!writeJson(resultPath,{{"state","starting"},{"message","L’installation de la mise à jour a été interrompue."}}))return;
    if(!QProcess::startDetached(powershell,args,directory_)) {
        fail("Impossible de démarrer l’installateur Windows.");
    }
#else
    Q_UNUSED(restart);
#endif
}
void UpdateService::onExit() {
    if(installRequested_ || QSettings().value("updates/automatic",true).toBool())install(restart_);
}
}
