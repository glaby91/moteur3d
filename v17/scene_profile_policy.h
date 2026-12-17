#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <utility>
namespace cse::scene_profiles {
inline QString profileForBackend(int index) {
    switch(index){case 1:case 4:return QStringLiteral("dx11");case 5:return QStringLiteral("vulkan");
    case 6:return QStringLiteral("lt");case 7:return QStringLiteral("nru");default:return QStringLiteral("master");}
}
inline QJsonObject read(const QString& path) {
    QFile f(path);if(!f.open(QIODevice::ReadOnly))return {};
    QJsonParseError err;auto doc=QJsonDocument::fromJson(f.readAll(),&err);
    return err.error==QJsonParseError::NoError?doc.object():QJsonObject{};
}
inline QString cacheRoot(){
    QString root=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if(root.isEmpty())root=QDir::homePath()+QStringLiteral("/.cse-warp");
    return QDir(root).filePath(QStringLiteral("CSE WARP/V17/scene-profiles"));
}
inline QString validated(const QString& directory,const QString& profile){
    const QDir root(directory);
    const auto set=read(root.filePath(QStringLiteral("Z_SCENE_SET.json")));
    const auto entry=set.value("profiles").toObject().value(profile).toObject();
    const QString relative=profile+QStringLiteral("/scene.json");
    if(set.value("schema").toInt()!=1||entry.value("path").toString()!=relative)return {};
    const auto desc=read(root.filePath(profile+QStringLiteral("/Z_SCENE_PROFILE.json")));
    const auto hash=entry.value("sourceManifestSHA256").toString();
    if(desc.value("schema").toInt()!=1||desc.value("profile").toString()!=profile||
       !QRegularExpression(QStringLiteral("^[a-fA-F0-9]{64}$")).match(hash).hasMatch()||
       desc.value("sourceManifestSHA256").toString()!=hash||
       desc.value("geometryRevision").toString()!=entry.value("geometryRevision").toString()||
       desc.value("sourceRevision").toString()!=entry.value("sourceRevision").toString())return {};
    const auto path=QFileInfo(root.filePath(relative)).canonicalFilePath();
    const auto canonical=QFileInfo(root.absolutePath()).canonicalFilePath();
    if(path.isEmpty()||canonical.isEmpty()||!path.startsWith(canonical+QStringLiteral("/")))return {};
    if(read(path).value("revision").toString()!=desc.value("sourceRevision").toString())return {};
    return path;
}
inline QPair<int,int> revision(const QString& scene){
    if(scene.isEmpty())return {-1,-1};
    const auto meta=read(QFileInfo(scene).absolutePath()+QStringLiteral("/Z_SCENE_PROFILE.json"));
    QString value=meta.value("geometryRevision").toString();
    if(value.isEmpty())value=read(scene).value("revision").toString();
    const auto match=QRegularExpression(QStringLiteral("^V17\\.(\\d+)(?:-LT(\\d+))?$")).match(value);
    if(!match.hasMatch())return {-1,-1};
    return {match.captured(1).toInt(),match.captured(2).toInt()};
}
inline QString nruScene(const QString& directory){
    const QDir root(directory);const auto base=QFileInfo(root.filePath(QStringLiteral("nru"))).canonicalFilePath();
    if(base.isEmpty())return {};
    const auto scene=QFileInfo(QDir(base).filePath(QStringLiteral("scene.json"))).canonicalFilePath();
    if(scene.isEmpty()||!scene.startsWith(base+QStringLiteral("/")))return {};
    const QDir data(QDir(base).filePath(QStringLiteral("nru012")));
    for(const auto& name:QStringList{QStringLiteral("source012.json"),QStringLiteral("scene.nru"),QStringLiteral("texture011.map"),QStringLiteral("image011.nri"),QStringLiteral("color011.nrc")})
        if(!QFileInfo(data.filePath(name)).isFile())return {};
    const QString revision=read(scene).value("revision").toString();
    if(revision.isEmpty()||read(data.filePath(QStringLiteral("source012.json"))).value("revision").toString()!=revision)return {};
    return scene; // NRU renderer verifies all source fingerprints before composition.
}
inline QString best(const QString& root,const QString& profile,const QString& common={}){
    // NRU is a separate image format: never pass it to the triangle loader.
    if(profile==QStringLiteral("nru"))return nruScene(root);
    QString result=validated(root,profile);
    const QDir cache(cacheRoot()+QStringLiteral("/")+profile);
    for(const auto& folder:cache.entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name)){
        auto p=validated(cache.filePath(folder),profile);
        if(!p.isEmpty()&&(result.isEmpty()||revision(p)>revision(result)))result=p;
    }
    if(profile==QStringLiteral("master")&&QFileInfo(common).isFile()&&revision(common).first>=0&&
       QDir::fromNativeSeparators(common).endsWith(QStringLiteral("/benchmark-civic/scene.json"),Qt::CaseInsensitive)&&
       (result.isEmpty()||revision(common)>revision(result)))result=common;
    return result;
}
}
