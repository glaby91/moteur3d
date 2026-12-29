#include "benchmark_catalog.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <memory>
#include <utility>

namespace cse::warp::viewer {
namespace {
bool matches(const QString& text,const char* pattern) {
    const auto match=QRegularExpression(QLatin1String(pattern)).match(text);
    return match.hasMatch() && match.capturedLength()==text.size();
}
bool validCommit(const QString& s) { return matches(s,"^[0-9a-fA-F]{40}$"); }
bool validFile(const QString& s) {
    return matches(s,"^[A-Za-z0-9][A-Za-z0-9._-]{0,119}\\.ps1$") && !s.contains("..");
}
QUrl rawUrl(const QString& commit,const QString& path) {
    return QUrl("https://raw.githubusercontent.com/glaby91/moteur3d/"+commit+"/"+path);
}
}
bool validBenchmarkBranch(const QString& branch) {
    return matches(branch,"^[A-Za-z0-9_][A-Za-z0-9._/-]{0,199}$") &&
        !branch.contains("..") && !branch.contains("//") && !branch.endsWith('/') &&
        !branch.endsWith('.') && !branch.endsWith(".lock");
}
QUrl benchmarkScriptUrl(const QString& commit,const QString& file) {
    if(!validCommit(commit) || !validFile(file))return {};
    return rawUrl(commit,"v18/tools/scenarios/"+file);
}
bool parseBenchmarkCatalog(const QByteArray& json,QVector<BenchmarkCatalogEntry>& entries,QString& error) {
    entries.clear(); error.clear();
    const auto doc=QJsonDocument::fromJson(json);
    const auto root=doc.object();
    const auto items=root.value("scenarios").toArray();
    if(!doc.isObject() || root.value("schema").toInt()!=1 ||
       !root.value("scenarios").isArray() || items.size()>100) {
        error="Catalogue de scénarios incompatible.";return false;
    }
    QSet<QString> ids,files;
    QVector<BenchmarkCatalogEntry> parsed;
    for(const auto& item:items) {
        const auto o=item.toObject();
        BenchmarkCatalogEntry e;
        e.id=o.value("id").toString();
        e.name=o.value("name").toString().trimmed();
        e.description=o.value("description").toString().trimmed();
        e.file=o.value("file").toString();
        e.sha256=o.value("sha256").toString().toLower();
        e.enabled=o.value("enabled").toBool(true);
        e.unavailableReason=o.value("unavailableReason").toString().trimmed();
        const auto min=o.value("minimumBuild");
        e.minimumBuild=min.isUndefined() ? 0 : min.toInt(-1);
        if(!item.isObject() || !matches(e.id,"^[a-z0-9][a-z0-9_-]{0,79}$") ||
           e.name.isEmpty() || e.name.size()>100 || e.description.isEmpty() ||
           e.description.size()>1500 || !validFile(e.file) ||
           !matches(e.sha256,"^[0-9a-f]{64}$") || e.minimumBuild<0 ||
           (!min.isUndefined() && (!min.isDouble() || min.toDouble()!=e.minimumBuild)) ||
           (!o.value("enabled").isUndefined() && !o.value("enabled").isBool()) ||
           ids.contains(e.id) || files.contains(e.file.toLower())) {
            error="Entrée de catalogue invalide ou répétée.";return false;
        }
        ids.insert(e.id);files.insert(e.file.toLower());parsed.push_back(std::move(e));
    }
    entries=std::move(parsed);return true;
}
BenchmarkCatalogClient::BenchmarkCatalogClient(QObject* parent)
    :QObject(parent),network_(new QNetworkAccessManager(this)) {}
void BenchmarkCatalogClient::get(const QUrl& url,int limit,BytesCallback callback) {
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("User-Agent","CSE-WARP-benchmark-catalog");
    request.setTransferTimeout(15000);
    auto* reply=network_->get(request);
    auto data=std::make_shared<QByteArray>();
    auto oversized=std::make_shared<bool>(false);
    auto consume=[reply,data,oversized,limit] {
        if(*oversized)return;
        if(reply->bytesAvailable()>limit-data->size()) {
            *oversized=true;reply->abort();return;
        }
        data->append(reply->readAll());
    };
    connect(reply,&QIODevice::readyRead,this,consume);
    connect(reply,&QNetworkReply::finished,this,[reply,data,oversized,consume,callback=std::move(callback)] {
        if(!*oversized)consume();
        const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QString error;
        if(*oversized)error="Réponse GitHub trop volumineuse.";
        else if(status!=200 || reply->error()!=QNetworkReply::NoError)
            error=status ? QString("GitHub HTTP %1.").arg(status) : "Connexion GitHub impossible.";
        reply->deleteLater();
        callback(error.isEmpty()?*data:QByteArray{},error);
    });
}
void BenchmarkCatalogClient::load(const QString& branch,CatalogCallback callback) {
    if(!validBenchmarkBranch(branch)) {callback({},{},"Nom de branche invalide.");return;}
    const auto encoded=QString::fromLatin1(QUrl::toPercentEncoding(branch));
    const QUrl url("https://api.github.com/repos/glaby91/moteur3d/commits/"+encoded);
    get(url,1024*1024,[this,callback=std::move(callback)](QByteArray bytes,QString error) {
        if(!error.isEmpty()) {callback({}, {},error);return;}
        const auto commit=QJsonDocument::fromJson(bytes).object().value("sha").toString().toLower();
        if(!validCommit(commit)) {callback({},{},"Révision GitHub invalide.");return;}
        get(rawUrl(commit,"v18/tools/scenarios/catalog.json"),128*1024,
            [commit,callback](QByteArray catalog,QString failure) {
                QVector<BenchmarkCatalogEntry> entries;
                if(failure.isEmpty())parseBenchmarkCatalog(catalog,entries,failure);
                callback(commit,std::move(entries),failure);
            });
    });
}
void BenchmarkCatalogClient::verify(const QString& commit,const BenchmarkCatalogEntry& entry,VerifyCallback callback) {
    const auto url=benchmarkScriptUrl(commit,entry.file);
    if(url.isEmpty()) {callback("Adresse du scénario invalide.");return;}
    get(url,2*1024*1024,[expected=entry.sha256,callback=std::move(callback)](QByteArray bytes,QString error) {
        if(error.isEmpty() && QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())!=expected)
            error="Empreinte SHA-256 du scénario différente du catalogue.";
        callback(error);
    });
}
}
