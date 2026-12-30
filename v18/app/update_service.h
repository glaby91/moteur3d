#pragma once
#include <QObject>
#include <QStringList>
class QProcess;
class QLabel;
class QCheckBox;
class QDialog;
class QWidget;
namespace cse::warp::viewer {
int runUpdateCheck(const QStringList& arguments);
int runSceneUpdateCheck(const QStringList& arguments);
class UpdateService final : public QObject {
public:
    explicit UpdateService(QObject* parent=nullptr);
    void showDialog(QWidget* parent);
    void startAutomatic(QWidget* parent);
    void setSceneDirectory(const QString& path) { sceneDirectory_=path; }
    void onExit();
private:
    void check();
    void refresh();
    void install(bool restart);
    QString directory_, sceneDirectory_;
    QProcess* process_=nullptr;
    QProcess* sceneProcess_=nullptr;
    QDialog* dialog_=nullptr;
    QLabel* status_=nullptr;
    QLabel* sceneStatus_=nullptr;
    QCheckBox* automatic_=nullptr;
    bool installRequested_=false, restart_=false, startupDialog_=false;
};
}
