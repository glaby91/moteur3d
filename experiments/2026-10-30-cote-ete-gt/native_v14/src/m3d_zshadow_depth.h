#pragma once
#include "m3d_engine.h"

namespace m3d {
// Same traversal and depth as closest(..., false, -1, true), without
// computing the hit position or surface normal.
float closestShadowDepth(const Scene& scene,const Ray& ray,Stats* stats);
}
