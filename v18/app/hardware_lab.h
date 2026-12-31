#pragma once
#include <QWidget>
#include <QStringList>
#include <functional>
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QSpinBox;
namespace cse::warp::viewer {
class HardwareLabWindow final : public QWidget {
public:
    explicit HardwareLabWindow(QWidget* parent=nullptr);
    ~HardwareLabWindow() override;
    std::function<bool(std::function<void()>)> prepareMemoryRun;
    std::function<void()> resumeViewer;
private:
    void finishMemoryRun();
    void choose(QLineEdit* field,const QString& expected);
    void launch(const QString& script,const QStringList& arguments,bool auxiliary=false);
    QLineEdit *gpuScript_=nullptr,*genesisScript_=nullptr;
    QPlainTextEdit* output_=nullptr;
    QSpinBox* seconds_=nullptr;
    bool gpuStarted_=false;
    QProcess *process_=nullptr,*auxiliary_=nullptr,*memoryProcess_=nullptr;
    bool memoryActive_=false;
};
}
