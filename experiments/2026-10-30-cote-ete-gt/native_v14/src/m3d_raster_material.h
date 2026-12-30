#pragma once
#include "m3d_engine.h"
#include "m3d_zmaterial.h"
#include "m3d_raster_emission.h"
namespace m3d::raster_material {
// Backend-neutral legacy defaults. Explicit authored rasterLighting overrides
// win; the compatibility name table can later be migrated out of the engine.
struct Prepared {
    float diffuseBase,diffuseDay,diffuseDirect,spec,power,metal;
    float emissionR,emissionG,emissionB,emissionStrength;
    float glowR,glowG,glowB,glowStrength;
    zmaterial::Prepared zm;
};
inline uint32_t authoredMask(const Material& m){
    return (m.name=="v653_zorb_mirror"?(1u<<17u):0u)|
           (m.rasterAmbient>=0.f?1u:0u)|(m.rasterDayAmbient>=0.f?2u:0u)|
           (m.rasterSun>=0.f?4u:0u)|(m.rasterSpecular>=0.f?8u:0u)|(m.rasterSpecularPower>=0.f?16u:0u);
}
inline Prepared prepare(const Material& mat,float lampFactor,bool zMaterialOn){
    const auto& name=mat.name;
    const bool carPaint=name.rfind("sports",0)==0||name=="carSilver"||name=="carBlue"||name=="carGreen"||name=="classicBody";
    const bool raptureSurface=name=="raptureStone"||name=="raptureBronze"||name=="raptureGlass";
    float r=1.f,g=1.f,b=1.f,strength=0.f;
    float spec=0.f,power=34.f;
    float emissionR=0.f,emissionG=0.f,emissionB=0.f,emissionStrength=0.f;
    // Lift the general environment fill without flattening direct sun.
    // The previous .21/.34/.50 mix left shaded concrete too dark.
    float diffuseBase=.30f,diffuseDay=.44f,diffuseDirect=.56f;
    if(name=="foam"){diffuseBase=.60f;diffuseDay=.30f;diffuseDirect=.24f;}
    else if(name=="orange"){diffuseBase=.34f;diffuseDay=.43f;diffuseDirect=.26f;}
    else if(carPaint){diffuseBase=.32f;diffuseDay=.42f;diffuseDirect=.32f;}
    else if(raptureSurface){diffuseBase=.42f;diffuseDay=.28f;diffuseDirect=.50f;}
    else if(name=="prp_tile_ceramic" || name=="prp_plaster_pale"){
        // Neutral, slightly stronger diffuse fill in enclosed spaces.
        diffuseBase=.47f;diffuseDay=.37f;diffuseDirect=.38f;
    }
    else if(name=="prp_concrete_panel"){
        diffuseBase=.38f;diffuseDay=.37f;diffuseDirect=.44f;
    }
    if(name=="cse_pool_strip")strength=.38f; // subdued linear luminaire
    else if(name=="lamp")strength=1.5f*lampFactor;
    else if(name=="led")strength=1.35f*lampFactor;
    else if(name=="taillight")strength=1.05f*lampFactor;
    else if(name=="neon")strength=1.1f;
    else if(name=="windowlit")strength=.88f;
    if(name=="cse_pool_strip"){
        emissionR=.83f;emissionG=.91f;emissionB=1.f;
        emissionStrength=.24f; // do not overexpose concrete
    }
    else if(!mat.surfaceAuthored&&name=="cse_pool_water"){
        // Negative emission sentinel identifies exactly this custom
        // scene-local water material in the pixel shader.
        emissionStrength=-1.f;
        spec=.85f;power=58.f;
        diffuseBase=.25f;diffuseDay=.26f;diffuseDirect=.18f;
    }
    else if(name=="cse_neon_red"){
        emissionR=1.f;emissionG=.09f;emissionB=.035f;emissionStrength=1.65f;
        strength=.55f;
    }
    else if(name=="cse_neon_cyan"){
        emissionR=.03f;emissionG=.89f;emissionB=1.f;emissionStrength=1.5f;
        strength=.5f;
    }
    else if(name=="cse_neon_gold"){
        emissionR=1.f;emissionG=.72f;emissionB=.24f;emissionStrength=1.35f;
        strength=.45f;
    }
    else if(name=="lamp"){emissionR=1.f;emissionG=166.f/255.f;emissionB=91.f/255.f;emissionStrength=2.65f*lampFactor;}
    else if(name=="led"){emissionR=1.f;emissionG=217.f/255.f;emissionB=165.f/255.f;emissionStrength=1.33f*lampFactor;}
    else if(name=="taillight"){emissionR=1.f;emissionG=28.f/255.f;emissionB=12.f/255.f;emissionStrength=1.25f*lampFactor;}
    if(mat.surfaceAuthored && mat.waterSurface){
        // Generic authored water matches the legacy DX11 water model.
        emissionStrength=-1.f;
        spec=.85f;power=58.f;
        diffuseBase=.25f;diffuseDay=.26f;diffuseDirect=.18f;
    }
    if(name=="sea"){spec=.46f;power=25.f;}
    else if(name=="puddle"){spec=.64f;power=18.f;}
    else if(name=="glass"||name=="raptureGlass"){spec=.27f;power=34.f;}
    else if(name=="raptureBronze"){spec=.20f;power=34.f;}
    else if(name=="metal"||name=="seatSteel"){spec=.24f;power=34.f;}
    else if(name=="wheelMetal"){spec=.34f;power=42.f;}
    else if(name=="carSilver"){spec=.94f;power=52.f;}
    else if(carPaint){spec=.68f;power=30.f;}
    else if(name=="carGlass"){spec=.52f;power=38.f;}
    else if(name=="taxi"){spec=.20f;power=34.f;}
    else if(name=="mutant"){spec=.23f;power=29.f;}
    else if(name=="scar"){spec=.28f;power=35.f;}
    else if(name=="wound"){spec=.19f;power=20.f;}
    else if(name=="asphalt"){spec=.16f;power=13.f;}
    else if(name=="orange"){spec=.13f;power=42.f;}
    // The Pripyat material IDs carry generic PBR parameters rather
    // than the old hardcoded names (metal, puddle, glass). Honor
    // roughness/metalness/transmission even for unseen material IDs.
    const float metal=clampf(mat.metallic,0.f,1.f);
    const float surfaceRough=clampf(mat.roughnessScale,.08f,1.f);
    const float transmission=float(mat.transmissionPercent)/100.f;
    spec=std::max(spec,.025f+.29f*metal+.095f*(1.f-surfaceRough)
                  +.14f*transmission);
    if(mat.roughnessMip.empty())
        power=clampf(2.f/(surfaceRough*surfaceRough)-2.f,8.f,80.f);
    // Generic scene-authored emission, shared by raster backends.
    raster_emission::applyAuthoredEmission(mat,emissionR,emissionG,emissionB,emissionStrength,strength);
    if(mat.rasterAmbient>=0.f)diffuseBase=mat.rasterAmbient;
    if(mat.rasterDayAmbient>=0.f)diffuseDay=mat.rasterDayAmbient;
    if(mat.rasterSun>=0.f)diffuseDirect=mat.rasterSun;
    if(mat.rasterSpecular>=0.f)spec=mat.rasterSpecular;
    if(mat.rasterSpecularPower>=0.f)power=mat.rasterSpecularPower;
    // A nearly opaque, explicitly authored mirror retains its metallic
    // response. A small transmission value must not turn it into diffuse glass.
    const bool polishedMirror=mat.opticalMirror && metal>=.8f &&
        surfaceRough<=.15f && transmission<=.05f;
    const auto zm=zmaterial::prepare(metal,mat.roughnessScale,transmission==0.f||polishedMirror,
        emissionStrength<0.f,emissionStrength>0.f||strength>0.f,zMaterialOn||polishedMirror);
    return {diffuseBase,diffuseDay,diffuseDirect,spec,power,metal,emissionR,emissionG,emissionB,emissionStrength,r,g,b,strength,zm};
}
} // namespace m3d::raster_material
