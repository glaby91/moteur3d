#include "backend_native_api.h"
#include <utility>
namespace cse::backends::native {
namespace {
using namespace cse::v17render;
void CSE_BACKEND_CALL draw(const Request* r,const m3d::Camera* camera,
        const m3d::ShadowMap* shadow,bool reused,BackendResult* result){
    if(!result)return;
    if(!r||!camera){
        result->reason=L"Invalid native request";return;
    }
#ifndef CSE_BACKEND_COMPUTE
    if(!shadow){result->reason=L"Missing shadow map";return;}
#endif
#if defined(CSE_BACKEND_CPU)
    *result=renderCpu(*r,*camera,*shadow,reused);
#elif defined(CSE_BACKEND_COMPUTE)
    (void)shadow;(void)reused;*result=renderD3D11Compute(*r,*camera);
#elif defined(CSE_BACKEND_DX11)
    (void)reused;*result=renderD3D11Raster(*r,*camera,*shadow);
#elif defined(CSE_BACKEND_VULKAN)
    (void)reused;*result=renderVulkanRaster(*r,*camera,*shadow);
#elif defined(CSE_BACKEND_LUMATRACE)
    (void)reused;*result=renderLumaTrace(*r,*camera,*shadow);
#else
#error Missing native backend selection
#endif
}
#ifdef CSE_BACKEND_LUMATRACE
bool CSE_BACKEND_CALL prepare(scenecompat::Runtime* rt){
    return rt&&prepareEscargotScene(*rt);
}
#endif
const Api api{sizeof(Api),version,CSE_BACKEND_NAME,CSE_NATIVE_BUILD_TOKEN,draw,
#ifdef CSE_BACKEND_LUMATRACE
    prepare
#else
    nullptr
#endif
};
}
}
extern "C" CSE_BACKEND_EXPORT const cse::backends::native::Api*
CSE_BACKEND_CALL cse_backend_native_query(uint32_t revision){
    using namespace cse::backends::native;
    return revision==version?&api:nullptr;
}
