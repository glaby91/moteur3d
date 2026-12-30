#ifndef CSE_WARP_BACKEND_CONTRACT_H
#define CSE_WARP_BACKEND_CONTRACT_H

/*
 * Versioned C transport boundary between the WARP V18 host and renderer DLLs.
 * The V18 scene model is defined by the object-scene and resource contracts;
 * this header is only a render-facing projection of that model.
 * No Qt, STL, V17 runtime types, exceptions, or backend-owned allocations
 * cross this boundary. All arrays and byte spans passed by the host are valid
 * until the current call returns. A backend must upload or copy resources it
 * needs to retain before create_scene/update_scene returns.
 */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CSE_WARP_BACKEND_ABI_MAJOR 1u
#define CSE_WARP_BACKEND_ABI_MINOR 5u
#define CSE_WARP_BACKEND_NO_INDEX UINT32_MAX

#if defined(_WIN32)
#define CSE_WARP_BACKEND_CALL __cdecl
#if defined(CSE_WARP_BACKEND_BUILD)
#define CSE_WARP_BACKEND_EXPORT __declspec(dllexport)
#else
#define CSE_WARP_BACKEND_EXPORT __declspec(dllimport)
#endif
#else
#define CSE_WARP_BACKEND_CALL
#define CSE_WARP_BACKEND_EXPORT __attribute__((visibility("default")))
#endif

typedef int32_t CseWarpBackendStatus;
enum {
    CSE_WARP_BACKEND_OK = 0,
    CSE_WARP_BACKEND_INVALID_ARGUMENT = 1,
    CSE_WARP_BACKEND_UNSUPPORTED = 2,
    CSE_WARP_BACKEND_OUT_OF_MEMORY = 3,
    CSE_WARP_BACKEND_DEVICE_LOST = 4,
    CSE_WARP_BACKEND_CANCELLED = 5,
    CSE_WARP_BACKEND_FAILURE = 6
};

enum {
    CSE_WARP_CAP_RASTER = UINT64_C(1) << 0,
    CSE_WARP_CAP_COMPUTE = UINT64_C(1) << 1,
    CSE_WARP_CAP_RAY_TRACING = UINT64_C(1) << 2,
    CSE_WARP_CAP_NATIVE_PRESENT = UINT64_C(1) << 3,
    CSE_WARP_CAP_PIXEL_READBACK = UINT64_C(1) << 4,
    CSE_WARP_CAP_TRANSFORMS = UINT64_C(1) << 5,
    CSE_WARP_CAP_PROGRESSIVE = UINT64_C(1) << 6,
    CSE_WARP_CAP_DENOISE = UINT64_C(1) << 7,
    CSE_WARP_CAP_REFLECTIONS = UINT64_C(1) << 8,
    CSE_WARP_CAP_LOCAL_LIGHTS = UINT64_C(1) << 9,
    CSE_WARP_CAP_OBJECT_COMPOSITION = UINT64_C(1) << 10,
    CSE_WARP_CAP_RASTER_MSAA = UINT64_C(1) << 11
};

typedef struct CseWarpBackendInfoV1 {
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t reserved;
    uint64_t capabilities;
    const char* backend_id;       /* stable ASCII id, e.g. "dx11_raster" */
    const char* backend_version;  /* informational; not used for dispatch */
    uint32_t extension_count;
    uint32_t reserved2;
    const char* const* extension_ids;
} CseWarpBackendInfoV1;

/* Mesh data uses asset-local coordinates. Indices are uint32. */
typedef struct CseWarpMeshVertexV1 {
    float position[3];
    float normal[3];
    float uv[2];
} CseWarpMeshVertexV1;

typedef struct CseWarpMeshV1 {
    uint32_t struct_size;
    uint32_t vertex_count;
    uint32_t index_count;
    uint32_t reserved;
    const CseWarpMeshVertexV1* vertices;
    const uint32_t* indices;
} CseWarpMeshV1;

/* Encoded bytes mirror the V18 resource catalog. The backend decodes/uploads
   them using the same color-space rules as its retained V17 renderer. */
typedef struct CseWarpTextureV1 {
    uint32_t struct_size;
    uint32_t reserved;
    const char* mime_type;
    const char* resource_id;
    const uint8_t* encoded_bytes;
    uint64_t byte_count;
} CseWarpTextureV1;

typedef struct CseWarpMaterialV1 {
    uint32_t struct_size;
    uint32_t base_color_texture;
    uint32_t normal_texture;
    uint32_t metallic_roughness_texture;
    uint32_t emission_texture;
    uint32_t flags;
    uint32_t alpha_mode;
    float base_color[4];       /* linear RGBA */
    float emission_color[3];   /* linear RGB */
    float emission_intensity;
    float metallic;
    float roughness;
    float transmission;
    float refractive_index;
    float alpha_cutoff;
    const char* source_properties_json; /* optional V18 material extension fields */
} CseWarpMaterialV1;

enum {
    CSE_WARP_MATERIAL_OPTICAL_MIRROR = 1u << 0,
    CSE_WARP_MATERIAL_DOUBLE_SIDED = 1u << 1
};

enum {
    CSE_WARP_ALPHA_OPAQUE = 0,
    CSE_WARP_ALPHA_MASK = 1,
    CSE_WARP_ALPHA_BLEND = 2
};

enum {
    CSE_WARP_DRAW_REFLECTOR = 1u << 0,
    CSE_WARP_DRAW_WATER = 1u << 1,
    CSE_WARP_DRAW_CUTOUT = 1u << 2,
    CSE_WARP_DRAW_DOUBLE_SIDED = 1u << 3
};

typedef struct CseWarpDrawItemV1 {
    uint64_t item_id;   /* stable for the lifetime of this scene handle */
    uint64_t object_id; /* shared by all parts of one V18 object instance */
    uint32_t mesh_index;
    uint32_t material_index;
    uint32_t semantic_flags;
    uint32_t semantic_count;
    const char* const* semantic_ids; /* namespaced V18 semantics; borrowed */
    float world_from_local[16]; /* column-major affine matrix */
    const char* properties_json; /* optional instance/asset properties; borrowed */
} CseWarpDrawItemV1;

/* Versioned, typed extension payload. IDs are namespaced ASCII identifiers.
   Payload bytes are borrowed for the duration of the containing call. */
typedef struct CseWarpExtensionV1 {
    uint32_t struct_size;
    uint32_t version;
    const char* id;
    const void* data;
    uint32_t data_size;
    uint32_t reserved;
} CseWarpExtensionV1;

/* Standard V17 feature extensions. Backends advertise the IDs they accept. */
#define CSE_WARP_EXT_CPU_GI_PROFILE "org.cse.warp.cpu.gi-profile"
#define CSE_WARP_EXT_COMPUTE_GI_PROFILE "org.cse.warp.compute.gi-profile"
#define CSE_WARP_EXT_Z_ESCARGOT "org.cse.warp.z-escargot"
#define CSE_WARP_EXT_LUMATRACE_PROFILE "org.cse.warp.lumatrace.profile"
#define CSE_WARP_EXT_NRU_COMPOSITION "org.cse.warp.nru.composition"
#define CSE_WARP_EXT_RASTER_MSAA "org.cse.warp.raster.msaa"
#define CSE_WARP_EXT_SHADOW_FOCUS "org.cse.warp.scene.shadow-focus"
#define CSE_WARP_EXT_OPTICAL_OPTIONS "org.cse.warp.optical-options"
#define CSE_WARP_EXT_FUNCTION_PROFILE "org.cse.warp.function-profile"
#define CSE_WARP_EXT_RASTER_QUALITY "org.cse.warp.raster.quality"
#define CSE_WARP_EXT_Z_ATMOSPHERE "org.cse.warp.z-atmosphere"
#define CSE_WARP_EXT_Z_MEMORY "org.cse.warp.z-memory"
typedef struct CseWarpMemoryOptionsV1 { uint32_t struct_size; uint32_t flags; } CseWarpMemoryOptionsV1;
enum { CSE_WARP_MEMORY_SPLIT=1u<<0, CSE_WARP_MEMORY_TEXTURES=1u<<1,
       CSE_WARP_MEMORY_GRID=1u<<2, CSE_WARP_MEMORY_SHARED=1u<<3,
       CSE_WARP_MEMORY_DEPTH=1u<<4, CSE_WARP_MEMORY_TIMING=1u<<5 };
#define CSE_WARP_EXT_WEATHER "org.cse.warp.weather"
#define CSE_WARP_EXT_PROGRESS "org.cse.warp.progress"
/* Synchronous, lightweight progress notification. The callback and user data
   remain valid only for the duration of render(). Stage zero is dispatch idle;
   1..N are profile stages plus one. Host stages occupy the high range. */
#define CSE_WARP_PROGRESS_QUEUE UINT32_C(0xfffffff0)
#define CSE_WARP_PROGRESS_SELECT UINT32_C(0xfffffff1)
#define CSE_WARP_PROGRESS_PREPARE UINT32_C(0xfffffff2)
#define CSE_WARP_PROGRESS_READBACK UINT32_C(0xfffffff3)
typedef void (CSE_WARP_BACKEND_CALL *CseWarpProgressCallbackV1)(void*, uint32_t);
typedef struct CseWarpProgressV1 {
    uint32_t struct_size;
    CseWarpProgressCallbackV1 report;
    void* user_data;
} CseWarpProgressV1;
typedef struct CseWarpFunctionProfileV1 {
    uint32_t struct_size;
    uint32_t enabled;
} CseWarpFunctionProfileV1;
enum {
    CSE_WARP_OPT_ZREFLECT = 1u << 0,
    CSE_WARP_OPT_REFLECTION_CULL = 1u << 1,
    CSE_WARP_OPT_REFLECTION_PREPASS = 1u << 2,
    CSE_WARP_OPT_ZE2_TEMPORAL = 1u << 3,
    CSE_WARP_OPT_ZE2_SHARED_LIGHT = 1u << 4,
    CSE_WARP_OPT_ZE2_ATOMIC_SOURCES = 1u << 5,
    CSE_WARP_OPT_WIDTH_BUCKET = 1u << 6,
    CSE_WARP_OPT_ZE2 = 1u << 7,
    CSE_WARP_OPT_SSR = 1u << 8,
    CSE_WARP_OPT_LOCAL_PROBES = 1u << 9,
    CSE_WARP_OPT_HYBRID = 1u << 10,
    CSE_WARP_OPT_SSAO = 1u << 11,
    CSE_WARP_OPT_HDR_BLOOM = 1u << 12,
    CSE_WARP_OPT_SSR_TEMPORAL = 1u << 13,
    CSE_WARP_OPT_EFFECT_TIMING = 1u << 14
};
typedef struct CseWarpWeatherOptionsV1 {
    uint32_t struct_size;
    float rain_strength;
    float seconds;
    uint32_t reserved;
} CseWarpWeatherOptionsV1;

typedef struct CseWarpZAtmosphereOptionsV1 {
    uint32_t struct_size;
    uint32_t enabled;
    float grain_gain;
    uint32_t reserved;
} CseWarpZAtmosphereOptionsV1;

/* V2 extends the V1 prefix. Fog density is measured in inverse metres.
   Backends that only understand V1 safely ignore the appended fields. */
typedef struct CseWarpZAtmosphereOptionsV2 {
    uint32_t struct_size;
    uint32_t enabled;
    float grain_gain;
    uint32_t reserved;
    uint32_t fog_enabled;
    float fog_density;
    float fog_base_height;
    float fog_height_falloff;
} CseWarpZAtmosphereOptionsV2;

typedef struct CseWarpOpticalOptionsV1 {
    uint32_t struct_size;
    uint32_t flags; /* explicit ON/OFF for each option when extension is present */
} CseWarpOpticalOptionsV1;
/* Scene extension. Points are packed XYZ triples in world coordinates. */
typedef struct CseWarpShadowFocusV1 {
    uint32_t struct_size;
    uint32_t point_count;
    const float* xyz;
} CseWarpShadowFocusV1;
enum {
    CSE_WARP_RASTER_CULL = 1u << 0,
    CSE_WARP_RASTER_DYNAMIC_LOD = 1u << 1,
    CSE_WARP_RASTER_HYBRID_LIGHT = 1u << 2,
    CSE_WARP_RASTER_COLOR_BALANCE = 1u << 3,
    CSE_WARP_RASTER_FILMIC = 1u << 4,
    CSE_WARP_RASTER_CLOUDS = 1u << 5
};
typedef struct CseWarpRasterQualityV1 {
    uint32_t struct_size;
    uint32_t anisotropy;
    uint32_t lod_percent;
    uint32_t flags;
} CseWarpRasterQualityV1;
typedef struct CseWarpRasterMsaaV1 {
    uint32_t struct_size;
    uint32_t samples; /* 1, 2, 4 or 8 */
} CseWarpRasterMsaaV1;

enum {
    CSE_WARP_GI_PROFILE_LOW = 0,
    CSE_WARP_GI_PROFILE_PREMIUM = 1,
    CSE_WARP_GI_PROFILE_HIGH_END = 2
};
typedef struct CseWarpGiProfileOptionsV1 {
    uint32_t struct_size;
    uint32_t profile_id;
} CseWarpGiProfileOptionsV1;

enum {
    CSE_WARP_ESCARGOT_ENABLED = 1u << 0,
    CSE_WARP_ESCARGOT_DIAGNOSTIC_MARKERS = 1u << 1,
    CSE_WARP_ESCARGOT_SNAIL_VISION = 1u << 2
};
typedef struct CseWarpEscargotOptionsV1 {
    uint32_t struct_size;
    uint32_t flags;
} CseWarpEscargotOptionsV1;

enum {
    CSE_WARP_LUMATRACE_LT2_PREPARE = 1u << 0,
    CSE_WARP_LUMATRACE_DENOISE_DIRECT = 1u << 1
};
typedef struct CseWarpLumaTraceOptionsV1 {
    uint32_t struct_size;
    uint32_t profile_id;
    uint32_t flags;
    uint32_t reserved;
} CseWarpLumaTraceOptionsV1;

typedef struct CseWarpNruOptionsV1 {
    uint32_t struct_size;
    uint32_t quality_profile;
    uint32_t flags;
    uint32_t reserved;
} CseWarpNruOptionsV1;

typedef struct CseWarpSceneDescV1 {
    uint32_t struct_size;
    uint32_t mesh_count;
    uint32_t texture_count;
    uint32_t material_count;
    uint32_t draw_item_count;
    uint32_t extension_count;
    uint32_t reserved[2];
    uint64_t resource_revision;   /* changes when meshes/materials/textures change */
    uint64_t transform_revision;  /* initial placement revision */
    const CseWarpMeshV1* meshes;
    const CseWarpTextureV1* textures;
    const CseWarpMaterialV1* materials;
    const CseWarpDrawItemV1* draw_items;
    const CseWarpExtensionV1* extensions;
} CseWarpSceneDescV1;

typedef struct CseWarpTransformUpdateV1 {
    uint64_t item_id;
    float world_from_local[16];
} CseWarpTransformUpdateV1;

typedef struct CseWarpSceneDeltaV1 {
    uint32_t struct_size;
    uint32_t transform_count;
    uint64_t resource_revision;   /* must match the prepared scene handle */
    uint64_t transform_revision;  /* must increase for each accepted update */
    const CseWarpTransformUpdateV1* transforms;
} CseWarpSceneDeltaV1;

typedef struct CseWarpCameraV1 {
    float position[3];
    float target[3];
    float up[3];
    float field_of_view_radians;
    uint32_t field_of_view_axis; /* 0 horizontal, 1 vertical */
    float near_plane;
    float far_plane;
} CseWarpCameraV1;

enum {
    CSE_WARP_FOV_HORIZONTAL = 0,
    CSE_WARP_FOV_VERTICAL = 1
};

typedef struct CseWarpLightV1 {
    float position_or_direction[3];
    float color[3]; /* linear RGB */
    float intensity;
    float radius;
    float emission_direction[3]; /* spot direction; ignored for other kinds */
    float cone_cos; /* outer-cone cosine; ignored for other kinds */
    uint32_t kind; /* 0 directional, 1 point, 2 spot */
    uint32_t enabled;
    uint32_t flags;
    uint32_t reserved;
} CseWarpLightV1;

enum {
    CSE_WARP_LIGHT_EXTERIOR = 1u << 0
};

typedef struct CseWarpLightingV1 {
    uint32_t struct_size;
    uint32_t light_count;
    float ambient_color[3]; /* linear RGB */
    float ambient_intensity;
    uint32_t color_encoding; /* 0 linear sRGB primaries, 1 sRGB encoded input */
    const CseWarpLightV1* lights;
} CseWarpLightingV1;

typedef uint32_t (CSE_WARP_BACKEND_CALL *CseWarpIsCancelledV1)(
    void* user_data, uint64_t generation);

typedef struct CseWarpFrameV1 {
    uint32_t struct_size;
    uint32_t sample_count;
    uint32_t maximum_ray_bounces;
    uint32_t flags;
    uint64_t frame_id;
    uint64_t generation;
    CseWarpCameraV1 camera;
    CseWarpLightingV1 lighting;
    float exposure;
    float delta_seconds;
    float render_hour;
    float shadow_hour;
    float shadow_prefetch_hour;
    uint32_t extension_count;
    uint32_t reserved;
    const CseWarpExtensionV1* extensions;
    CseWarpIsCancelledV1 is_cancelled;
    void* cancellation_user_data;
} CseWarpFrameV1;

enum {
    CSE_WARP_FRAME_SHADOWS = 1u << 0,
    CSE_WARP_FRAME_REFLECTIONS = 1u << 1,
    CSE_WARP_FRAME_EDGE_AA = 1u << 2,
    CSE_WARP_FRAME_PROGRESSIVE = 1u << 3,
    CSE_WARP_FRAME_DENOISE = 1u << 4
};

enum {
    CSE_WARP_PIXEL_RGBA8 = 1,
    CSE_WARP_PIXEL_BGRA8 = 2,
    CSE_WARP_PIXEL_RGBA16F = 3,
    CSE_WARP_PIXEL_RGBA32F = 4
};
enum {
    CSE_WARP_NATIVE_NONE = 0,
    CSE_WARP_NATIVE_D3D11 = 1,
    CSE_WARP_NATIVE_VULKAN = 2,
    CSE_WARP_NATIVE_METAL = 3,
    CSE_WARP_NATIVE_OPENGL = 4
};

typedef struct CseWarpOutputV1 {
    uint32_t struct_size;
    uint32_t width;
    uint32_t height;
    uint32_t pixel_format;
    uint64_t row_stride_bytes;
    uint8_t* pixels; /* host-owned; optional when rendering to native target */
    uint32_t native_api;
    uint32_t flags;
    struct {
        uint64_t window;
        uint64_t display;
        uint64_t instance;
        uint64_t physical_device;
        uint64_t device;
        uint64_t graphics_queue;
        uint64_t present_queue;
        uint64_t surface;
        uint64_t swapchain;
        uint64_t render_target;
        uint64_t command_context;
        uint64_t platform_layer;
    } native;
    void* publish_user_data;
    void (CSE_WARP_BACKEND_CALL *publish_progressive_frame)(
        void* user_data, uint64_t frame_id, uint32_t width, uint32_t height,
        uint32_t pixel_format, uint64_t row_stride_bytes, const uint8_t* pixels,
        uint32_t samples_completed, uint32_t samples_total);
} CseWarpOutputV1;

enum {
    CSE_WARP_OUTPUT_PRESENT = 1u << 0,
    CSE_WARP_OUTPUT_READBACK = 1u << 1,
    CSE_WARP_OUTPUT_ALLOW_FALLBACK = 1u << 2
};

enum {
    CSE_WARP_RESULT_DIRECT_PRESENTED = 1u << 0,
    CSE_WARP_RESULT_NATIVE_FALLBACK = 1u << 1,
    CSE_WARP_RESULT_FEATURE_FALLBACK = 1u << 2
};

typedef struct CseWarpFrameResultV1 {
    uint32_t struct_size;
    CseWarpBackendStatus status;
    uint32_t flags;
    uint32_t reserved;
    uint64_t frame_id;
    uint64_t draw_calls;
    uint64_t triangles_submitted;
    uint64_t triangles_skipped;
    uint64_t rays_traced;
    double cpu_milliseconds;
    double gpu_milliseconds;
    uint32_t gpu_timing_available;
    uint32_t message_capacity;
    char* message; /* host-owned buffer; backend writes a NUL-terminated error */
    uint32_t backend_metrics_capacity;
    uint32_t backend_metrics_bytes_written;
    char* backend_metrics_json; /* optional UTF-8 diagnostic payload; host-owned */
} CseWarpFrameResultV1;

typedef struct CseWarpBackendApiV1 {
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t reserved;
    const CseWarpBackendInfoV1* (CSE_WARP_BACKEND_CALL *get_info)(void);
    CseWarpBackendStatus (CSE_WARP_BACKEND_CALL *create)(
        void** backend_instance, char* message, uint32_t message_capacity);
    void (CSE_WARP_BACKEND_CALL *destroy)(void* backend_instance);
    CseWarpBackendStatus (CSE_WARP_BACKEND_CALL *create_scene)(
        void* backend_instance, const CseWarpSceneDescV1* scene, void** backend_scene,
        char* message, uint32_t message_capacity);
    CseWarpBackendStatus (CSE_WARP_BACKEND_CALL *update_scene)(
        void* backend_instance, void* backend_scene, const CseWarpSceneDeltaV1* delta,
        char* message, uint32_t message_capacity);
    void (CSE_WARP_BACKEND_CALL *destroy_scene)(void* backend_instance, void* backend_scene);
    CseWarpBackendStatus (CSE_WARP_BACKEND_CALL *render)(
        void* backend_instance, void* backend_scene, const CseWarpFrameV1* frame,
        CseWarpOutputV1* output, CseWarpFrameResultV1* result);
} CseWarpBackendApiV1;

typedef const CseWarpBackendApiV1* (CSE_WARP_BACKEND_CALL *CseWarpBackendQueryV1)(
    uint32_t requested_abi_major, uint32_t requested_abi_minor);

CSE_WARP_BACKEND_EXPORT const CseWarpBackendApiV1* CSE_WARP_BACKEND_CALL
cse_warp_backend_query(uint32_t requested_abi_major, uint32_t requested_abi_minor);

#ifdef __cplusplus
}
#endif

#endif
