#pragma once

#include "scene_object_model.h"
#include <QString>

namespace cse::v17::scene_object {

struct JsonLoadResult {
    Scene scene;
    QString error;
    explicit operator bool() const { return error.isEmpty(); }
};

struct LegacySourceBinding {
    std::string sourceInstanceId;
    std::string objectId;
    std::string partId;
};

// Resolves and validates the optional source-instance map without changing the
// scene geometry or the source identifiers.
bool legacySourceBindings(const Scene& scene, std::vector<LegacySourceBinding>& out,
                          QString& error);
bool legacySourceIdsForPart(const Scene& scene, const std::string& objectId,
                            const std::string& partId, std::vector<std::string>& out,
                            QString& error);

// Parses warp.object-scene/1 into the object-first model. This loader is kept
// separate from the legacy renderer until object/triangle parity is verified.
JsonLoadResult loadJsonScene(const QString& path);

} // namespace cse::v17::scene_object
