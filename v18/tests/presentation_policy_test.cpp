#include <initializer_list>
#include <cassert>
#include "../app/presentation_policy.h"
using namespace cse::warp::viewer;
static_assert(presentationRoute(false,true,false)==PresentationRoute::Offscreen);
static_assert(presentationRoute(true,true,false)==PresentationRoute::NativeBackend);
static_assert(presentationRoute(true,false,false)==PresentationRoute::GpuUpload);
static_assert(presentationRoute(true,true,true)==PresentationRoute::GpuUpload);
int main() {
    for (bool target:{false,true}) for (bool native:{false,true}) for (bool readback:{false,true}) {
        const auto route=presentationRoute(target,native,readback);
        assert(target || route==PresentationRoute::Offscreen);
        assert(route!=PresentationRoute::NativeBackend || (target && native && !readback));
    }
}
