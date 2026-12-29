#include "../app/benchmark_catalog.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <cstdio>

using namespace cse::warp::viewer;

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    auto check=[](bool ok,const char* name) {
        if(!ok)QTextStream(stderr) << "Failed: " << name << '\n';
        return ok;
    };
    bool ok=true;
    ok &= check(validBenchmarkBranch("bench/v18-038-render-physics"),"valid branch");
    for(const auto& branch:{"","../main","a//b","a/","a.lock","a?b"})
        ok &= check(!validBenchmarkBranch(branch),"invalid branch");
    const QString commit(40,'a'),hash(64,'b');
    ok &= check(benchmarkScriptUrl(commit,"test.ps1").host()=="raw.githubusercontent.com","raw URL");
    ok &= check(benchmarkScriptUrl(commit,"../test.ps1").isEmpty(),"path traversal");
    ok &= check(benchmarkScriptUrl("bad","test.ps1").isEmpty(),"invalid commit");
    const QJsonObject entry{{"id","test"},{"name","Test"},{"description","Description"},
        {"file","test.ps1"},{"sha256",hash},{"minimumBuild",38},{"enabled",true}};
    auto encode=[](const QJsonArray& entries) {
        return QJsonDocument(QJsonObject{{"schema",1},{"scenarios",entries}}).toJson();
    };
    QVector<BenchmarkCatalogEntry> entries;
    QString error;
    ok &= check(parseBenchmarkCatalog(encode({entry}),entries,error) && entries.size()==1 &&
        entries[0].minimumBuild==38,"valid catalog");
    ok &= check(!parseBenchmarkCatalog(encode({entry,entry}),entries,error),"duplicate entry");
    auto unsafe=entry;unsafe.insert("file","../test.ps1");
    ok &= check(!parseBenchmarkCatalog(encode({unsafe}),entries,error),"unsafe filename");
    auto badHash=entry;badHash.insert("sha256","abc");
    ok &= check(!parseBenchmarkCatalog(encode({badHash}),entries,error),"invalid hash");
    auto disabled=entry;disabled.insert("enabled",false);disabled.insert("unavailableReason","Retiré");
    ok &= check(parseBenchmarkCatalog(encode({disabled}),entries,error) && !entries[0].enabled,
        "disabled entry");
    return ok ? 0 : 1;
}
