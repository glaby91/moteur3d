#include "../telemetry/optical_mode.h"

int main(){
    using cse::telemetry::opticalMode;
    QString renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V 008C");
    if(opticalMode(renderer,false,false)!=QStringLiteral("escargot_008"))return 1;

    renderer=QStringLiteral("V17 LumaTrace — Z Escargot Object 008 GPU");
    if(opticalMode(renderer,false,false)!=QStringLiteral("escargot_008"))return 2;

    renderer=QStringLiteral("V17 LumaTrace");
    if(opticalMode(renderer,true,false)!=QStringLiteral("escargot_008"))return 3;

    renderer=QStringLiteral("V17 LumaTrace — Z Reflect");
    if(opticalMode(renderer,false,false)!=QStringLiteral("z_reflect"))return 4;

    renderer=QStringLiteral("V17 LumaTrace");
    if(opticalMode(renderer,false,true)!=QStringLiteral("z_reflect"))return 5;

    renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V unavailable; standard raster");
    if(opticalMode(renderer,false,false)!=QStringLiteral("other"))return 6;
    return 0;
}
