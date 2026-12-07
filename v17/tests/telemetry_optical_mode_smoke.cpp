#include "../telemetry/frame_snapshot.h"

int main(){
    using cse::telemetry::opticalMode;
    cse::v17render::Result result;

    result.renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V 008C");
    if(opticalMode(result)!=QStringLiteral("escargot_008"))return 1;

    result.renderer=QStringLiteral("V17 LumaTrace — Z Escargot Object 008 GPU");
    if(opticalMode(result)!=QStringLiteral("escargot_008"))return 2;

    result.renderer=QStringLiteral("V17 LumaTrace");
    result.escargotTelemetry.available=true;
    if(opticalMode(result)!=QStringLiteral("escargot_008"))return 3;

    result.escargotTelemetry.available=false;
    result.renderer=QStringLiteral("V17 LumaTrace — Z Reflect");
    if(opticalMode(result)!=QStringLiteral("z_reflect"))return 4;

    result.renderer=QStringLiteral("V17 LumaTrace");
    result.zReflectEnabled=true;
    if(opticalMode(result)!=QStringLiteral("z_reflect"))return 5;

    result.zReflectEnabled=false;
    result.renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V unavailable; standard raster");
    if(opticalMode(result)!=QStringLiteral("other"))return 6;
    return 0;
}
