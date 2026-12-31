#pragma once
#include <QDialog>
#include <QString>
#include <QStringList>
#include <QByteArray>
#include <functional>
#include "benchmark_catalog.h"
class QProcess;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QPushButton;
class QLabel;
class QTimer;
class QProgressBar;
class QSpinBox;
class QCloseEvent;
class QWidget;
namespace cse::warp::viewer {
class BenchmarkWindow final : public QDialog {
public:
    explicit BenchmarkWindow(QString scene,QWidget* parent=nullptr);
    ~BenchmarkWindow() override;
    std::function<void(const QString&)> log;
    std::function<void(std::function<void()>)> prepareRun;
    std::function<void()> resumeViewer;
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    void start();
    void launch(const QString& program,const QStringList& args);
    void restoreViewer();
    void stopProcessTree();
    void cancel();
    void poll();
    void drain(bool flush=false);
    void record(const QString& line);
    void resetLog();
    void reloadCatalog();
    void invalidateCatalog();
    void selectCatalogScenario();
    void updateStartAvailability();
    QString scene_,runDir_,cancelFile_;
    QProcess* process_=nullptr;
    QTimer* timer_;
    QLineEdit *output_,*baseline_,*repository_,*scriptUrl_,*scriptHash_,*imageReference_;
    QSpinBox* frameTimeout_;
    QComboBox* mode_;
    QCheckBox *dx_,*vk_,*lt_,*compute_,*cpu_,*upload_,*remote_,*saveImages_;
    QCheckBox* manual_=nullptr;
    QWidget* catalogWidget_=nullptr;
    QLineEdit* branch_=nullptr;
    QComboBox* scenarios_=nullptr;
    QLabel *description_=nullptr,*catalogStatus_=nullptr;
    QTimer* catalogTimer_=nullptr;
    BenchmarkCatalogClient* catalog_=nullptr;
    QVector<BenchmarkCatalogEntry> entries_;
    QString catalogCommit_;
    quint64 catalogGeneration_=0,selectionGeneration_=0;
    bool catalogVerified_=false;
    QPushButton *start_=nullptr,*cancel_=nullptr;
    QLabel* status_;
    QProgressBar* progress_;
    QByteArray stdoutBuffer_,stderrBuffer_;
    int reportedSteps_=0;
    qint64 eventOffset_=0;
    bool closeAfter_=false;
    bool preparing_=false, abortPreparation_=false, viewerSuspended_=false;
};
}

