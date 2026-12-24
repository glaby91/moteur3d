#pragma once
#include <QString>
#include <cstdlib>
#include <cstring>
#include "../engine/render/optical_runtime_options.h"

namespace cse::v17render {
struct EscargotConfig {
    bool gpuResident=true, adaptive=true, objectGpu=false, legacy=false, atlas=false,ze2=false,sharedLight=false,hits=false;
    static EscargotConfig read() {
        const auto equals=[](const char* name,const char* value){
            const char* raw=std::getenv(name);
            return raw&&std::strcmp(raw,value)==0;
        };
        EscargotConfig c;
        c.gpuResident=!equals("CSE_WARP_ESCARGOT_RESIDENT_007","0");
        c.adaptive=c.gpuResident&&!equals("CSE_WARP_ESCARGOT_ADAPTIVE_008","0");
        c.objectGpu=equals("CSE_WARP_ESCARGOT_OBJECT_GPU","1");
        c.legacy=equals("CSE_WARP_ESCARGOT_LEGACY_F16","1");
        c.atlas=c.adaptive&&!c.objectGpu&&!c.legacy&&!equals("CSE_WARP_ESCARGOT_ATLAS_010","0");
        const auto& options=cse::warp::optical::currentOptions();
        c.ze2=c.atlas&&(options.ze2>=0 ? options.ze2!=0 : !equals("CSE_WARP_ZE2_VISIBILITY","0"));
        c.sharedLight=c.ze2&&(options.ze2SharedLight>=0 ? options.ze2SharedLight!=0 : !equals("CSE_WARP_ZE2_SHARED_LIGHT","0"));
        c.hits=c.ze2&&equals("CSE_WARP_ZE2_HITS","1");
        return c;
    }
    QString label() const {
        if(objectGpu)return QStringLiteral("Z Escargot Object 004");
        if(legacy)return QStringLiteral("Z Escargot G F16");
        if(hits)return sharedLight?QStringLiteral("Z Escargot 2 (ZE2) — Spirale + GPU partagé (module 016)"):
                                   QStringLiteral("Z Escargot 2 (ZE2) — Spirale (module 016)");
        if(ze2)return sharedLight?QStringLiteral("Z Escargot 2 (ZE2) — GPU partagé (module 016)"):
                                  QStringLiteral("Z Escargot 2 (ZE2) — éclairage direct (module 016)");
        if(atlas)return QStringLiteral("Z Escargot 010 Atlas");
        if(adaptive)return QStringLiteral("Z Escargot 008C");
        if(gpuResident)return QStringLiteral("Z Escargot Object 007 GPU");
        return QStringLiteral("Z Escargot Object 006 Resident");
    }
};
}
