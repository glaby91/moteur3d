#pragma once

#include "scene_object_model.h"
#include <QString>

namespace cse::v17::scene_object {

struct JsonLoadResult {
    Scene scene;
    QString error;
    explicit operator bool() const { return error.isEmpty(); }
};

// Parses warp.object-scene/1 into the object-first model. This loader is kept
// separate from the legacy renderer until object/triangle parity is verified.
JsonLoadResult loadJsonScene(const QString& path);

} // namespace cse::v17::scene_object
