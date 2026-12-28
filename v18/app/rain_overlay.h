#pragma once
#include "../../engine/render/render_request.h"
class QImage;
namespace cse::warp::viewer {
// Screen-space preview. Returns false when no rain was drawn.
bool drawRain(QImage& image,const render::RenderRequest& request);
double requestedRain(const render::RenderRequest& request);
}
