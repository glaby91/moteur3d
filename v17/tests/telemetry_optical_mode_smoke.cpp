#include "../telemetry/optical_mode.h"
#include "../escargot_mode.h"

int main(){
    using cse::telemetry::opticalMode;
    QString renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V 016 (ZE2)");
    if(opticalMode(renderer,false,false)!=QStringLiteral("escargot_ze2"))return 1;

    renderer=QStringLiteral("V17 Vulkan Raster — Z-Escargot-SPIR-V 008C");
    if(opticalMode(renderer,false,false)!=QStringLiteral("escargot_008"))return 12;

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
    using cse::v17render::EscargotConfig;
    EscargotConfig config;
    if(!config.label().contains(QStringLiteral("module 016"))||
       opticalMode(config.label(),false,false)!=QStringLiteral("escargot_ze2"))return 7;
    config.atlas=true;config.ze2=false;config.sharedLight=false;
    if(opticalMode(config.label(),true,false)!=QStringLiteral("escargot_010"))return 8;
    config.ze2=true;
    if(!config.label().contains(QStringLiteral("direct"))||
       opticalMode(config.label(),true,false)!=QStringLiteral("escargot_ze2"))return 9;
    config.sharedLight=true;
    if(!config.label().contains(QStringLiteral("GPU"))||
       opticalMode(config.label(),false,false)!=QStringLiteral("escargot_ze2"))return 10;
    if(opticalMode(QStringLiteral("ZE2 Visibility"),true,false)!=QStringLiteral("escargot_ze2"))return 11;
    return 0;
}
