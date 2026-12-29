#pragma once
#include <QDialog>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include <deque>

class QCheckBox;
class QLabel;
class QTableWidget;
class QTimer;
namespace cse::warp::viewer {
class ProfileBar;
class ProfileWindow final : public QDialog {
public:
    explicit ProfileWindow(QWidget* parent=nullptr);
    void openCollection();
    void acceptFrame(const QJsonObject& metrics);
    std::function<void(bool)> collectionChanged;
private:
    void setCollecting(bool enabled);
    void refresh();
    void exportReport();
    QCheckBox* enabled_=nullptr;
    QLabel* summary_=nullptr;
    QLabel* gpuSummary_=nullptr;
    QLabel* physicsSummary_=nullptr;
    QTableWidget* cpu_=nullptr;
    QTableWidget* workers_=nullptr;
    QTableWidget* activities_=nullptr;
    QTableWidget* handoffs_=nullptr;
    ProfileBar* cpuBar_=nullptr;
    ProfileBar* gpuBar_=nullptr;
    QTimer* timer_=nullptr;
    std::deque<QJsonObject> frames_;
    QString backend_;
};
}
