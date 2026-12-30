#pragma once

// Optional per-render-thread overrides. -1 preserves the renderer's legacy
// defaults. A scope prevents one frame's settings from leaking into another.
namespace cse::warp::optical {
struct Options {
    int zReflect=-1, reflectionCull=-1, reflectionPrepass=-1, ssr=0;
    int localProbes=0, hybrid=0, ssao=0, hdrBloom=0, ssrTemporal=0, effectTiming=0;
    int ze2=-1, ze2Temporal=-1, ze2SharedLight=-1, ze2AtomicSources=-1, widthBucket=-1;
    float atmosphereDensity=-1.f, rainStrength=0.f, weatherSeconds=0.f;
    float fogDensity=0.f, fogBaseHeight=0.f, fogHeightFalloff=.04f;
    int memorySplit=-1, memoryTextures=-1, memoryGrid=-1, memoryShared=-1, memoryDepth=-1, memoryTiming=-1;
    bool atmosphereApplied=false, rainApplied=false, fogApplied=false;
};
// Defined in the shared engine library so the host module and native
// renderer see the same thread-local state across DLL boundaries.
Options& currentOptions();
class Scope {
public:
    explicit Scope(Options options) : previous_(currentOptions()) { currentOptions()=options; }
    ~Scope() { currentOptions()=previous_; }
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
private:
    Options previous_;
};
}
