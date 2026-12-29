#pragma once
#include <QDialog>
#include <QString>
#include <QByteArray>
#include <functional>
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
namespace cse::warp::viewer {
class BenchmarkWindow final : public QDialog {
public:
    explicit BenchmarkWindow(QString scene,QWidget* parent=nullptr);
    ~BenchmarkWindow() override;
    std::function<void(const QString&)> log;
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    void start();
    void cancel();
    void poll();
    void drain(bool flush=false);
    void record(const QString& line);
    void resetLog();
    QString scene_,runDir_,cancelFile_;
    QProcess* process_;
    QTimer* timer_;
    QLineEdit *output_,*baseline_,*repository_,*scriptUrl_,*scriptHash_,*imageReference_;
    QSpinBox* frameTimeout_;
    QComboBox* mode_;
    QCheckBox *dx_,*vk_,*lt_,*compute_,*cpu_,*upload_,*remote_,*saveImages_;
    QPushButton *start_,*cancel_;
    QLabel* status_;
    QProgressBar* progress_;
    QByteArray stdoutBuffer_,stderrBuffer_;
    int reportedSteps_=0;
    qint64 eventOffset_=0;
    bool closeAfter_=false;
};
}

