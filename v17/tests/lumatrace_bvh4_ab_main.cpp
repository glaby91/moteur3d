#include <QCoreApplication>
#include <QString>
int runLumaBvh4AB(const QString&,const QString&,bool);
int main(int argc,char** argv){QCoreApplication app(argc,argv);auto a=app.arguments();if(a.size()<3)return 2;return runLumaBvh4AB(a[1],a[2],a.contains("--hardware"));}
