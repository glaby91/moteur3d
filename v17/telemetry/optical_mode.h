#pragma once

#include <QString>

namespace cse::telemetry {
inline QString opticalMode(const QString& renderer,bool escargotTelemetryAvailable,
                           bool zReflectEnabled){
    if(escargotTelemetryAvailable||
       renderer.contains(QStringLiteral("Object 008"))||
       renderer.contains(QStringLiteral("Z-Escargot-SPIR-V 008"))||
       renderer.contains(QStringLiteral("Z Escargot 008")))
        return QStringLiteral("escargot_008");
    if(zReflectEnabled||renderer.contains(QStringLiteral("Z Reflect")))
        return QStringLiteral("z_reflect");
    return QStringLiteral("other");
}
}
