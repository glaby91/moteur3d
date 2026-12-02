#pragma once
// CSE WARP: stable 24-hour solar path and monotonic simulation clock.
// Sun rises at 06:00, reaches its zenith at 12:30 and sets at 19:00.
// Horizontal bearing traverses 360 degrees per 24h; the sun is below
// the horizon all night (unlike the previous constant-altitude shortcut).
#include <algorithm>
#include <cmath>
namespace cse::weather {
// Authored synthetic solar path, not an astronomical ephemeris.
enum class ShadowClock { Legacy, Follow, Fixed };
struct SolarPolicy {
    float sunrise=6.f,sunset=19.f,dayAltitude=.64f,nightAltitude=.58f;
    float referenceHour=14.75f,azimuthOffsetDegrees=0.f;
    float lightOn=.40f,lightOff=.46f,lightFade=.24f;
    double cycleSeconds=360.0;
    float shadowFixedHour=12.5f,shadowStepMinutes=15.f;
    ShadowClock shadowClock=ShadowClock::Legacy;
};
struct SolarMotion {
    float east=0.f, up=0.f, north=0.f, daylight=0.f;
};
inline double cycleHour(double startHour,double elapsedSeconds,double cycleSeconds=360.0){
    if(!(cycleSeconds>0.0))return startHour;
    double hour=std::fmod(startHour+elapsedSeconds*24.0/cycleSeconds,24.0);
    return hour<0.0?hour+24.0:hour;
}
inline SolarMotion solarMotion(float hour,const SolarPolicy& policy=SolarPolicy{}){
    constexpr float pi=3.14159265358979323846f;
    const float sunrise=policy.sunrise,sunset=policy.sunset;
    const float h=float(cycleHour(hour,0.0));
    float altitude=0.f,daylight=0.f;
    if(h>=sunrise && h<sunset){
        const float phase=(h-sunrise)/(sunset-sunrise);
        daylight=std::max(0.f,std::sin(pi*phase));
        altitude=policy.dayAltitude*daylight;
    }else{
        // Night occupies the remaining 11h; continuous at 00:00 and 24:00.
        const float nightPhase=(h>=sunset?h-sunset:h+24.f-sunset)
                               /(24.f-sunset+sunrise);
        altitude=-policy.nightAltitude*std::sin(pi*nightPhase);
    }
    // Reference noon orientation retained so façades keep their visual identity.
    // Increase sweep from 6.9 degrees/hour to the correct full 15 degrees/hour.
    const float azimuth=(h-policy.referenceHour)*(2.f*pi/24.f)+policy.azimuthOffsetDegrees*(pi/180.f);
    const float c=std::cos(azimuth),s=std::sin(azimuth);
    const float east=.70f*c+.714f*s,north=.70f*s-.714f*c;
    const float norm=std::hypot(east,north);
    const float horizon=std::sqrt(std::max(0.f,1.f-altitude*altitude));
    return {east/norm*horizon,altitude,north/norm*horizon,daylight};
}
inline float shadowHour(float hour,bool animated,const SolarPolicy& p){
    const float h=float(cycleHour(hour,0.0));
    if(p.shadowClock==ShadowClock::Fixed||(p.shadowClock==ShadowClock::Legacy&&animated)||h<p.sunrise||h>=p.sunset)return p.shadowFixedHour;
    const float step=p.shadowStepMinutes/60.f;
    return std::floor(h/step)*step;
}
}
