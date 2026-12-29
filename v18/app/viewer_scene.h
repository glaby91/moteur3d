#pragma once

#include "render_request.h"

#include <QString>
#include <functional>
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
    QString manifestSha256,resourceFingerprint;
    int resourceCount=0;
};

Scene load(const QString& folder);
// Progress is reported on the calling thread. A total of zero denotes an
// indeterminate step.
using LoadProgress = std::function<void(const QString& stage, int completed, int total)>;
Scene load(const QString& folder, const LoadProgress& progress);

} // namespace cse::warp::viewer
