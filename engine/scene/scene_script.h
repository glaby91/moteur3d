#pragma once
#include <cmath>

namespace cse::warp::scene {
// A clock change follows the shorter arc around midnight. Endpoints are
// half-open so repeated updates at the same hour do not retrigger a rule.
inline bool crossesHour(double previous,double current,double trigger) noexcept {
    if(!std::isfinite(previous) || !std::isfinite(current) || !std::isfinite(trigger) ||
       previous<0 || previous>=24 || current<0 || current>=24 || trigger<0 || trigger>=24)return false;
    const auto wrap=[](double h){h=std::fmod(h,24.);return h<0?h+24.:h;};
    const double forward=wrap(current-previous);
    if(forward==0)return false;
    if(forward<=12) {
        const double at=wrap(trigger-previous);
        return at>0 && at<=forward+1.e-9;
    }
    const double at=wrap(previous-trigger);
    return at>0 && at<=24.-forward+1.e-9;
}
}
