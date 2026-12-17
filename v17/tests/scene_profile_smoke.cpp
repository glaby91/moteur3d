#include "../scene_profile_policy.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDebug>
using namespace cse::scene_profiles;
static void write(const QString& path,const QJsonObject& o){
    QDir().mkpath(QFileInfo(path).absolutePath());QFile f(path);
    if(!f.open(QIODevice::WriteOnly)||f.write(QJsonDocument(o).toJson())<0)qFatal("fixture");
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);QTemporaryDir dir;
    if(!dir.isValid())return 1;
    const auto root=dir.path();QJsonObject entries;
    for(const auto& profile:QStringList{"master","dx11","vulkan","lt"}){
        const QString relative=profile+"/scene.json";const QString geom=profile=="lt"?"V17.651-LT002":"V17.651";
        QJsonObject meta{{"schema",1},{"profile",profile},{"sourceRevision","V17.651"},{"sourceManifestSHA256",QString(64,'a')},{"geometryRevision",geom}};
        write(QDir(root).filePath(relative),{{"revision","V17.651"}});
        write(QDir(root).filePath(profile+"/Z_SCENE_PROFILE.json"),meta);meta.insert("path",relative);entries.insert(profile,meta);
    }
    write(QDir(root).filePath("Z_SCENE_SET.json"),{{"schema",1},{"profiles",entries}});
    for(int i:{1,4,5,6})if(validated(root,profileForBackend(i)).isEmpty())return 2;
    if(profileForBackend(0)!="master"||profileForBackend(7)!="nru"||!nruScene(root).isEmpty())return 3;
    if(revision(validated(root,"lt"))!=QPair<int,int>{651,2})return 4;
    QFile::remove(QDir(root).filePath("lt/scene.json"));
    if(!validated(root,"lt").isEmpty()||validated(root,"master").isEmpty())return 5;
    write(QDir(root).filePath("lt/scene.json"),{{"revision","V17.650"}});
    if(!validated(root,"lt").isEmpty())return 6;
    qInfo()<<"Profile routing, revision and invalid scene rejection passed";return 0;
}
