#pragma once

#include <QString>

namespace cse::telemetry {
inline QString opticalMode(const QString& renderer,bool escargotTelemetryAvailable,
                           bool zReflectEnabled){
    if(renderer.contains(QStringLiteral("Z Escargot 2 (ZE2)"))||renderer.contains(QStringLiteral("ZE2 Visibility"))||renderer.contains(QStringLiteral("SPIR-V 016 (ZE2)")))
        return QStringLiteral("escargot_ze2");
    if(renderer.contains(QStringLiteral("Escargot 010 Atlas"))||renderer.contains(QStringLiteral("Escargot Object 010")))
        return QStringLiteral("escargot_010");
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
