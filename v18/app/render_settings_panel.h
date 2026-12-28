#pragma once
#include "../../engine/render/render_request.h"
#include <QWidget>
#include <functional>
#include <memory>

namespace cse::warp::viewer {
class RenderSettingsPanel final : public QWidget {
public:
    using Apply=std::function<void(const render::RenderOptions&, bool fastNavigation)>;
    RenderSettingsPanel(const QString& backend, Apply apply, QWidget* parent=nullptr);
    ~RenderSettingsPanel() override;
    void setBackend(const QString& backend);
    void setClouds(bool enabled);
    void setAtmosphere(bool enabled);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
