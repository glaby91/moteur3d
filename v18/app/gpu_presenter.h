#pragma once
#include <QImage>
#include <QString>
#include <memory>

namespace cse::warp::viewer {
// Used for CPU/compute results and explicit native-backend fallback.
// All methods, including destruction, run on the render worker.
class GpuPresenter final {
public:
    GpuPresenter();
    ~GpuPresenter();
    bool present(quintptr window, const QImage& image, bool software, QString& error);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
