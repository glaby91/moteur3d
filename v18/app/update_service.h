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
class UpdateService final : public QObject {
public:
    explicit UpdateService(QObject* parent=nullptr);
    void showDialog(QWidget* parent);
    void startAutomatic();
    void onExit();
private:
    void check();
    void refresh();
    void install(bool restart);
    QString directory_;
    QProcess* process_=nullptr;
    QDialog* dialog_=nullptr;
    QLabel* status_=nullptr;
    QCheckBox* automatic_=nullptr;
    bool installRequested_=false, restart_=false, startupDialog_=false;
};
}
