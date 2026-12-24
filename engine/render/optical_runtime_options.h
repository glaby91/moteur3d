#pragma once

// Optional per-render-thread overrides. -1 preserves the renderer's legacy
// defaults. A scope prevents one frame's settings from leaking into another.
namespace cse::warp::optical {
struct Options {
    int zReflect=-1, reflectionCull=-1, reflectionPrepass=-1;
    int ze2=-1, ze2Temporal=-1, ze2SharedLight=-1, ze2AtomicSources=-1, widthBucket=-1;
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
