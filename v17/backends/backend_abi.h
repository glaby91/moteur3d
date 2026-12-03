#ifndef CSE_WARP_BACKEND_ABI_H
#define CSE_WARP_BACKEND_ABI_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define CSE_BACKEND_ABI_VERSION 2u
#if defined(_WIN32)
#define CSE_BACKEND_CALL __cdecl
#if defined(CSE_BACKEND_BUILD)
#define CSE_BACKEND_EXPORT __declspec(dllexport)
#else
#define CSE_BACKEND_EXPORT
#endif
#else
#define CSE_BACKEND_CALL
#define CSE_BACKEND_EXPORT __attribute__((visibility("default")))
#endif
typedef int32_t CseBackendStatus;
enum { CSE_BACKEND_OK=0, CSE_BACKEND_INVALID=1, CSE_BACKEND_UNSUPPORTED=2,
       CSE_BACKEND_FAILED=3, CSE_BACKEND_CANCELLED=4 };
/* V2 preview-only contract. A scene payload is UTF-8:
   CSE_SCENE_PATH_V1\n<absolute path to scene.json>, without a trailing NUL.
   Preview dimensions are limited to 4096 pixels per axis.
   Calls for all modules must be serialized on the same owning render thread.
   Native presentation, cancellation and full telemetry require a future ABI. */
#define CSE_BACKEND_CAP_PREVIEW UINT64_C(1)
#define CSE_BACKEND_CAP_CPU_GI UINT64_C(2)
#define CSE_BACKEND_CAP_EDGE_AA UINT64_C(4)
#define CSE_BACKEND_CAP_DENOISE UINT64_C(8)
#define CSE_BACKEND_CAP_SHARED_SCENE UINT64_C(16)
#define CSE_BACKEND_FRAME_GI UINT32_C(1)
#define CSE_BACKEND_FRAME_DENOISE UINT32_C(2)
#define CSE_BACKEND_FRAME_EDGE_AA UINT32_C(4)
#define CSE_BACKEND_FRAME_FLAGS UINT32_C(7)
typedef struct CseBackendInstance CseBackendInstance;
typedef struct CseBackendScene CseBackendScene;
/* Opaque, reference-counted handle from this installation's shared core. */
typedef struct CseBackendSharedScene CseBackendSharedScene;
typedef struct CseBackendFrame {
    uint32_t struct_size, width, height, samples, bounces;
    float eye[3], target[3], fov, render_hour, shadow_hour;
    uint64_t generation;
    uint32_t flags;
} CseBackendFrame;
typedef struct CseBackendOutput {
    uint32_t struct_size;
    uint32_t* pixels;
    uint64_t pixel_capacity;
    uint64_t pixels_written;
    double render_ms;
} CseBackendOutput;
typedef struct CseBackendApi {
    uint32_t struct_size, abi_version;
    const char* name;
    const char* version;
    uint64_t capabilities;
    CseBackendStatus (CSE_BACKEND_CALL *create)(CseBackendInstance**);
    CseBackendStatus (CSE_BACKEND_CALL *prepare_scene)(CseBackendInstance*, const uint8_t*, uint64_t, CseBackendScene**);
    CseBackendStatus (CSE_BACKEND_CALL *render)(CseBackendInstance*, CseBackendScene*, const CseBackendFrame*, CseBackendOutput*);
    void (CSE_BACKEND_CALL *release_scene)(CseBackendInstance*, CseBackendScene*);
    void (CSE_BACKEND_CALL *destroy)(CseBackendInstance*);
    CseBackendStatus (CSE_BACKEND_CALL *prepare_shared_scene)(CseBackendInstance*, CseBackendSharedScene*, CseBackendScene**);
} CseBackendApi;
typedef const CseBackendApi* (CSE_BACKEND_CALL *CseBackendQuery)(uint32_t);
CSE_BACKEND_EXPORT const CseBackendApi* CSE_BACKEND_CALL cse_backend_query(uint32_t abi_version);
#ifdef __cplusplus
}
#endif
#endif
