#pragma once

// V17 renderer code uses a version-neutral scene API. The validated scene
// importer/runtime still comes from the legacy V16 bridge; keep that boundary
// explicit and isolated here while the scene model is migrated.
#include "../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_v16_bridge.h"

namespace cse::v17render::scenecompat {
using Runtime=m3d::v16::Runtime;
using Database=m3d::v16::SceneDatabase;
using CameraPose=m3d::v16::CameraPreset;

inline auto loadScene(const QString& path){return m3d::v16::loadScene(path);}
inline auto buildRuntime(const Database& database,int maxTextureResolution=2048){
    return m3d::v16::buildRuntime(database,maxTextureResolution);
}
inline m3d::Camera makeCamera(const CameraPose& pose,int width,int height){
    return m3d::v16::makeCamera(pose,width,height);
}
}
