#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>
#include <functional>

class QNetworkAccessManager;

namespace cse::warp::viewer {
struct BenchmarkCatalogEntry {
    QString id, name, description, file, sha256, unavailableReason;
    int minimumBuild=0;
    bool enabled=true;
};

// Public GitHub catalog. All files are resolved to the same immutable commit.
bool parseBenchmarkCatalog(const QByteArray& json,QVector<BenchmarkCatalogEntry>& entries,QString& error);
bool validBenchmarkBranch(const QString& branch);
QUrl benchmarkScriptUrl(const QString& commit,const QString& file);

class BenchmarkCatalogClient final : public QObject {
public:
    using CatalogCallback=std::function<void(QString,QVector<BenchmarkCatalogEntry>,QString)>;
    using VerifyCallback=std::function<void(QString)>;
    explicit BenchmarkCatalogClient(QObject* parent=nullptr);
    void load(const QString& branch,CatalogCallback callback);
    void verify(const QString& commit,const BenchmarkCatalogEntry& entry,VerifyCallback callback);
private:
    using BytesCallback=std::function<void(QByteArray,QString)>;
    void get(const QUrl& url,int limit,BytesCallback callback);
    QNetworkAccessManager* network_;
};
}
