#include "github_store.h"
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QRegularExpression>
#include <QTimer>
#include <QUuid>

namespace cse::warp::viewer {
namespace {
struct Response { int status=0; QByteArray body; };
Response call(QNetworkAccessManager& network,const QByteArray& token,const QString& path,
              const QByteArray& method="GET",const QJsonObject& body={}) {
    QNetworkRequest request(QUrl("https://api.github.com"+path));
    request.setRawHeader("Authorization","Bearer "+token);
    request.setRawHeader("Accept","application/vnd.github+json");
    request.setRawHeader("User-Agent","CSE-WARP-benchmark");
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    // Never forward the bearer token to a redirected host.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    const auto data=QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply* reply=method=="GET" ? network.get(request) : network.sendCustomRequest(request,method,data);
    QEventLoop loop; QTimer timeout; timeout.setSingleShot(true);
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
    timeout.start(30000); loop.exec();
    Response result;
    if(reply->isFinished()) {
        result.status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        result.body=reply->readAll();
    } else reply->abort();
    reply->deleteLater(); return result;
}
QJsonObject object(const Response& r) {return QJsonDocument::fromJson(r.body).object();}
}
bool storeBenchmarkOnGitHub(const QString& repository,const QString& directory,QString& error) {
    const auto token=qgetenv("CSE_WARP_BENCH_GITHUB_TOKEN");
    static const QRegularExpression valid("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$");
    if(token.isEmpty()) {error="Jeton GitHub absent de l’environnement";return false;}
    if(!valid.match(repository).hasMatch()) {error="Dépôt GitHub invalide";return false;}
    const QString root="/repos/"+repository, branch="warp-benchmark-data";
    QNetworkAccessManager network;
    auto ref=call(network,token,root+"/git/ref/heads/"+branch);
    if(ref.status==404) {
        const auto repo=call(network,token,root);
        const auto main=object(repo).value("default_branch").toString();
        if(repo.status!=200 || main.isEmpty()) {error="Lecture du dépôt impossible";return false;}
        const auto commit=call(network,token,root+"/commits/"+QString::fromLatin1(QUrl::toPercentEncoding(main)));
        const auto sha=object(commit).value("sha").toString();
        if(commit.status!=200 || sha.isEmpty()) {error="Référence principale inaccessible";return false;}
        ref=call(network,token,root+"/git/refs","POST",{{"ref","refs/heads/"+branch},{"sha",sha}});
        if(ref.status!=201 && ref.status!=422) {error=QString("Création de branche impossible (%1)").arg(ref.status);return false;}
        if(ref.status==422 && call(network,token,root+"/git/ref/heads/"+branch).status!=200) {
            error="Création de branche refusée";return false;
        }
    } else if(ref.status!=200) {error=QString("Lecture de branche impossible (%1)").arg(ref.status);return false;}
    const QString run=QUuid::createUuid().toString(QUuid::WithoutBraces);
    for(const QString name:{QStringLiteral("benchmark.json"),QStringLiteral("benchmark.csv")}) {
        QFile f(directory+"/"+name);
        if(!f.open(QIODevice::ReadOnly) || f.size()>16*1024*1024) {error="Rapport absent ou trop volumineux";return false;}
        const auto bytes=f.readAll();
        const QJsonObject payload{{"message","Add WARP benchmark "+run+" [skip ci]"},
            {"branch",branch},{"content",QString::fromLatin1(bytes.toBase64())}};
        const auto result=call(network,token,root+"/contents/benchmarks/"+run+"/"+name,"PUT",payload);
        if(result.status!=201 && result.status!=200) {
            error=QString("Envoi de %1 impossible (%2). Les fichiers locaux sont conservés.").arg(name).arg(result.status);return false;
        }
    }
    return true;
}
}
