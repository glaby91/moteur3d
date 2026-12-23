#pragma once

#include "render_request.h"

#include <QString>
#include <vector>

namespace cse::warp::viewer {

struct Viewpoint {
    QString id;
    QString title;
    render::CameraView camera;
    bool preview = false;
};

struct Scene {
    std::shared_ptr<scene::Runtime> runtime;
    std::vector<Viewpoint> viewpoints;
    render::LightingState lighting;
};

Scene load(const QString& folder);

} // namespace cse::warp::viewer
