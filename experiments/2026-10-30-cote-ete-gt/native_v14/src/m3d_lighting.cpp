#include "m3d_engine.h"
#include "../../../../v17/weather/solar_cycle.h"
#include <atomic>

namespace m3d {
V sun=norm({.70f,.78f,-.714f}),skyZenith={126,170,209},skyHorizon={244,185,134},sunTint={255,246,223};
float daylight=1.f,lampFactor=0.f,solarHour=14.75f;
void escargotLightingSnapshot(float& day,V& direction){day=daylight;direction=sun;}
namespace { std::atomic<bool> exteriorLighting{true}; bool sensorLightsOn=false; }
void setExteriorLightingEnabled(bool enabled) noexcept { exteriorLighting.store(enabled,std::memory_order_relaxed); }
bool exteriorLightingEnabled() noexcept { return exteriorLighting.load(std::memory_order_relaxed); }
void updateLighting(float hour){updateLighting(hour,cse::weather::SolarPolicy{});}
void updateLighting(float hour,const cse::weather::SolarPolicy& policy){
 solarHour=hour;
 // Solar elevation and azimuth change together, not elevation alone:
 // the roof and façade normal maps reveal different relief as the sun moves.
 const auto solar=cse::weather::solarMotion(hour,policy);
 daylight=solar.daylight;
 float dusk=clampf(1.f-std::abs(hour-(policy.sunset-.7f))/2.3f,0.f,1.f);
 float dawn=clampf(1.f-std::abs(hour-(policy.sunrise+1.1f))/1.8f,0.f,1.f);
 float warm=std::max(dusk,dawn*.72f);
 // Automatic dusk AND night/dawn lamps: old time-only rule turned all lamps
 // off after midnight, preventing a believable complete 24-hour cycle.
 // Roof-level daylight sensor with hysteresis: turn on below 0.40 daylight,
 // turn off only above 0.46. Fade through twilight instead of switching abruptly.
 if(!sensorLightsOn && daylight<policy.lightOn)sensorLightsOn=true;
 else if(sensorLightsOn && daylight>policy.lightOff)sensorLightsOn=false;
 lampFactor=exteriorLighting.load(std::memory_order_relaxed)&&sensorLightsOn
     ?clampf((policy.lightOff-daylight)/policy.lightFade,0.f,1.f):0.f;
 // True full-sweep 24-hour trajectory: the solar disc follows the shadows.
 // Previously the azimuth moved only ~6.9 degrees/hour and the midnight
 // altitude was stuck at -0.16, making the sun look almost stationary.
 sun={solar.east,solar.up,solar.north};
 // Neutral airy zenith, slightly warm haze near the horizon.
 // Keep day surfaces below overexposure: the shaders provide the contrast.
 const V dayZenith={122,172,217},nightZenith={11,17,32};
 const V dayHorizon={219,225,230},nightHorizon={29,35,53};
 skyZenith=dayZenith*daylight+nightZenith*(1.f-daylight);
 skyHorizon=dayHorizon*daylight+nightHorizon*(1.f-daylight);
 // Twilight warmth belongs near the sun, not as an all-frame sepia veil.
 // Small horizon-specific warm term fades out completely at full night.
 const float warmHorizon=warm*daylight*.10f;
 skyHorizon=skyHorizon*(1.f-warmHorizon)+V{235,198,174}*warmHorizon;
 sunTint=V{255,246,225}*(1.f-warm)+V{255,173,112}*warm;
}
}
