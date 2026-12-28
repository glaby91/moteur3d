#pragma once
#include <QDialog>
#include <QString>
class QProcess;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QPushButton;
class QLabel;
class QTimer;
class QCloseEvent;
namespace cse::warp::viewer {
class BenchmarkWindow final : public QDialog {
public:
    explicit BenchmarkWindow(QString scene,QWidget* parent=nullptr);
    ~BenchmarkWindow() override;
protected:
    void closeEvent(QCloseEvent* event) override;
private:
    void start();
    void cancel();
    void poll();
    QString scene_,runDir_,cancelFile_;
    QProcess* process_;
    QTimer* timer_;
    QLineEdit *output_,*baseline_,*repository_,*scriptUrl_,*scriptHash_;
    QComboBox* mode_;
    QCheckBox *dx_,*vk_,*lt_,*compute_,*cpu_,*upload_,*remote_;
    QPushButton *start_,*cancel_;
    QLabel* status_;
    bool closeAfter_=false;
};
}

