#pragma once

#include "../../engine/render/backend_contract.h"
#include "../../engine/render/render_request.h"
#include <QLibrary>
#include <QImage>
#include <memory>
#include <string>
#include "gpu_presenter.h"
#include "pipeline_handoffs.h"

namespace cse::warp::viewer {

// Owns one renderer DLL and its scene on the GUI render thread.
class BackendHost final {
public:
    explicit BackendHost(bool software,CseWarpProgressV1 progress={});
    ~BackendHost();
    bool select(const QString& id, QString& error);
    bool render(const render::RenderRequest& request, QImage& image, QString& error,
                QString* diagnostics=nullptr,PipelineHandoffs* trace=nullptr);
    QString name() const { return id_; }
    void close();
private:
    struct Snapshot;
    bool prepare(const render::SceneDrawView& view, const std::vector<scene::Vec3>& shadowFocus, QString& error);
    bool software_;
    CseWarpProgressV1 progress_{};
    QString id_;
    QLibrary library_;
    const CseWarpBackendApiV1* api_ = nullptr;
    void* instance_ = nullptr;
    void* scene_ = nullptr;
    std::unique_ptr<Snapshot> snapshot_;
    std::unique_ptr<GpuPresenter> presenter_;
    bool forceReadback_ = false, nativePresented_ = false;
};

} // namespace cse::warp::viewer
