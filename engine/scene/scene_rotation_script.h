#pragma once

#include "object_scene_model.h"

namespace cse::warp::scene {

// A periodic, local-axis rotation. The authored pose is always the pose at t=0.
// Normalize the phase offset so displacement from rest never exceeds amplitude.
struct RotationTrack {
    std::string instance;
    std::string control;
    Transform rest{}, pose{};
    Vec3 axis{0., 1., 0.};
    double amplitude=0., period=1., phase=0., elapsed=0., angle=0.;
    bool playing=true;
    std::uint64_t revision=0;
};

inline constexpr double rotationPi=3.14159265358979323846;

// Inspection speed changes elapsed time only. The authored pose, amplitude
// and phase remain unchanged. Two times matches the sculpture scene limit.
inline bool validRotationPlaybackRate(double rate) noexcept {
    return std::isfinite(rate) && rate>=.25 && rate<=2.;
}

inline Quaternion multiplyQuaternions(const Quaternion& a,const Quaternion& b) {
    return {a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
            a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
            a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,
            a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}

inline bool initializeRotationTrack(RotationTrack& track,const std::string& instance,
        const Transform& rest,Vec3 axis,double amplitude,double period,double phase) {
    if(instance.empty() || !validTransform(rest) || !finite(axis) ||
       !std::isfinite(amplitude) || std::abs(amplitude)>rotationPi ||
       !std::isfinite(period) || period<.1 || period>86400. ||
       !std::isfinite(phase) || std::abs(phase)>1000000.) return false;
    const double n=std::hypot(axis.x,std::hypot(axis.y,axis.z));
    if(!std::isfinite(n) || n<1.e-9)return false;
    track=RotationTrack{};
    track.instance=instance;track.rest=rest;track.pose=rest;
    track.axis={axis.x/n,axis.y/n,axis.z/n};
    track.amplitude=amplitude;track.period=period;
    track.phase=std::remainder(phase,2.*rotationPi);
    return true;
}

inline bool advanceRotationTrack(RotationTrack& track,double seconds) {
    if(!track.playing || !std::isfinite(seconds) || seconds<=0.)return false;
    track.elapsed=std::fmod(track.elapsed+std::fmod(seconds,track.period),track.period);
    const double initial=std::sin(track.phase);
    const double next=track.amplitude*
        (std::sin(2.*rotationPi*track.elapsed/track.period+track.phase)-initial)/(1.+std::abs(initial));
    if(std::abs(next-track.angle)<1.e-12)return false;
    track.angle=next;
    const double s=std::sin(next*.5);
    const Quaternion delta{track.axis.x*s,track.axis.y*s,track.axis.z*s,std::cos(next*.5)};
    track.pose=track.rest;
    track.pose.rotation=multiplyQuaternions(track.rest.rotation,delta);
    return true;
}
} // namespace cse::warp::scene
