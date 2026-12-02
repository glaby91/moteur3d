#include "backend_abi.h"
#include "backend_policy.h"
#include <new>
struct CseBackendInstance {};
struct CseBackendScene { CseBackendInstance* owner; };
namespace {
CseBackendStatus CSE_BACKEND_CALL create(CseBackendInstance** out){
    if(!out)return CSE_BACKEND_INVALID;
    *out=new(std::nothrow) CseBackendInstance;return *out?CSE_BACKEND_OK:CSE_BACKEND_FAILED;
}
CseBackendStatus CSE_BACKEND_CALL prepare(CseBackendInstance* i,const uint8_t* data,uint64_t n,CseBackendScene** out){
    if(!out)return CSE_BACKEND_INVALID;*out=nullptr;
    if(!i||!cse::backends::validPayload(data,n))return CSE_BACKEND_INVALID;
    if(data[n-1]=='!')return CSE_BACKEND_FAILED;
    *out=new(std::nothrow) CseBackendScene{i};return *out?CSE_BACKEND_OK:CSE_BACKEND_FAILED;
}
CseBackendStatus CSE_BACKEND_CALL render(CseBackendInstance* i,CseBackendScene* s,const CseBackendFrame* f,CseBackendOutput* o){
    if(!i||!s||s->owner!=i||!f||!o||!cse::backends::validFrame(*f,*o,CSE_BACKEND_CAP_PREVIEW))return CSE_BACKEND_INVALID;
    const uint64_t n=uint64_t(f->width)*f->height;
    if(f->generation==99){o->pixels_written=n-1;return CSE_BACKEND_OK;}
    for(uint64_t j=0;j<n;++j)o->pixels[j]=UINT32_C(0xff010203);
    o->pixels_written=n;o->render_ms=1.;return CSE_BACKEND_OK;
}
void CSE_BACKEND_CALL release(CseBackendInstance*,CseBackendScene* s){delete s;}
void CSE_BACKEND_CALL destroy(CseBackendInstance* i){delete i;}
const CseBackendApi api={sizeof(CseBackendApi),CSE_BACKEND_ABI_VERSION,"fixture","1",CSE_BACKEND_CAP_PREVIEW,create,prepare,render,release,destroy,nullptr};
}
extern "C" CSE_BACKEND_EXPORT const CseBackendApi* CSE_BACKEND_CALL cse_backend_query(uint32_t v){return v==CSE_BACKEND_ABI_VERSION?&api:nullptr;}
