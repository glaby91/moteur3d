get_filename_component(M3D_REPOSITORY_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(DEFINED V17_REPOSITORY_ROOT)
    set(M3D_ENGINE_FLAVOR v17)
else()
    set(M3D_ENGINE_FLAVOR v16)
endif()
set(M3D_MODULE_MANIFEST "${M3D_REPOSITORY_ROOT}/engine/render_modules.json")
include("${M3D_REPOSITORY_ROOT}/cmake/RenderModules.cmake")
m3d_validate_render_modules("${M3D_MODULE_MANIFEST}" "${M3D_REPOSITORY_ROOT}")
m3d_render_module_sources("${M3D_MODULE_MANIFEST}" "${M3D_ENGINE_FLAVOR}"
    "${M3D_REPOSITORY_ROOT}" M3D_RENDER_SOURCES)
set(NATIVE "${M3D_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
set(NATIVE_SRC "${NATIVE}/src")
m3d_render_module_source("${M3D_MODULE_MANIFEST}" vulkan_raster 0
    "${M3D_REPOSITORY_ROOT}" M3D_VULKAN_SOURCE)
m3d_render_module_source("${M3D_MODULE_MANIFEST}" vulkan_raster 1
    "${M3D_REPOSITORY_ROOT}" M3D_VULKAN_STUB_SOURCE)
m3d_render_module_source("${M3D_MODULE_MANIFEST}" vulkan_resources 0
    "${M3D_REPOSITORY_ROOT}" M3D_VULKAN_RESOURCES_SOURCE)
m3d_render_module_source("${M3D_MODULE_MANIFEST}" lumatrace_gpu_compute 0
    "${M3D_REPOSITORY_ROOT}" M3D_LUMATRACE_GPU_SOURCE)
configure_file("${M3D_MODULE_MANIFEST}"
    "${CMAKE_CURRENT_BINARY_DIR}/render_modules.json" COPYONLY)
# ARM64 keeps the original scalar CPU path; AVX2 units are x86-only.
if(ANDROID)
    # Both diagnostic emulator and ARM64 tablet use the scalar reference.
    list(FILTER M3D_RENDER_SOURCES EXCLUDE REGEX "/src/simd/avx2/")
elseif(APPLE AND CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
    list(FILTER M3D_RENDER_SOURCES EXCLUDE REGEX "/src/simd/avx2/")
elseif(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)$" AND NOT CMAKE_OSX_ARCHITECTURES)
    list(FILTER M3D_RENDER_SOURCES EXCLUDE REGEX "/src/simd/avx2/")
endif()
# The registry also owns runtime shader assets. They must not become native
# translation units: Visual Studio otherwise invokes FXC with its default main.
# Runtime shader compilation and the explicit shader copy/install rules remain unchanged.
list(FILTER M3D_RENDER_SOURCES EXCLUDE REGEX "[.](hlsl|hlsli|glsl|vert|frag|comp|spv|metal)$")
add_library(moteur3d_v16_core SHARED ${M3D_RENDER_SOURCES})
target_sources(moteur3d_v16_core PRIVATE "${M3D_REPOSITORY_ROOT}/engine/render/optical_runtime_options.cpp")
target_sources(moteur3d_v16_core PRIVATE "${M3D_REPOSITORY_ROOT}/engine/render/function_profile.cpp")
# Stable engine-neutral target for new code; retain the physical binary name for existing packages.
add_library(cse_warp::core ALIAS moteur3d_v16_core)
if(CSE_WARP_EXTERNAL_BACKENDS)
    target_sources(moteur3d_v16_core PRIVATE "${M3D_REPOSITORY_ROOT}/v17/backends/backend_shared_scene.cpp")
endif()
if(ANDROID AND ANDROID_ABI STREQUAL "x86_64")
    # Dedicated emulator artifact; ARM64 and desktop never get this definition.
    target_compile_definitions(moteur3d_v16_core PRIVATE CSE_ANDROID_EMULATOR_TEST=1)
endif()
if(WIN32)
    set_target_properties(moteur3d_v16_core PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()
target_include_directories(moteur3d_v16_core PUBLIC "${NATIVE}" "${NATIVE_SRC}")
target_link_libraries(moteur3d_v16_core PUBLIC Threads::Threads Qt6::Core Qt6::Gui)
if(WIN32)
    # LumaTrace compute is an independent optional backend module, separate
    # from the DX11 raster frame path that consumes its radiance buffer.
    target_sources(moteur3d_v16_core PRIVATE "${M3D_LUMATRACE_GPU_SOURCE}")
    target_link_libraries(moteur3d_v16_core PUBLIC d3d11 d3d12 dxgi d3dcompiler)
endif()
if(WIN32 OR APPLE OR ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Vulkan renderer lives in the shared engine library on Windows and Linux.
    # An optional backend must not break the stock DX11-only V17 build.
    option(M3D_REQUIRE_VULKAN "Require Vulkan SDK 1.3.204+ for native raster" OFF)
    find_package(Vulkan 1.3.204 QUIET)
    if(M3D_REQUIRE_VULKAN AND NOT Vulkan_FOUND)
        message(FATAL_ERROR "Vulkan SDK 1.3.204+ is mandatory for this build")
    endif()
    if(Vulkan_FOUND)
        target_sources(moteur3d_v16_core PRIVATE
            "${M3D_VULKAN_SOURCE}"
            "${M3D_VULKAN_RESOURCES_SOURCE}")
        target_include_directories(moteur3d_v16_core PRIVATE
            "${M3D_REPOSITORY_ROOT}/v17/vulkan")
        target_link_libraries(moteur3d_v16_core PRIVATE Vulkan::Vulkan)
        # Vulkan is optional at runtime. Avoid an eager vulkan-1.dll import,
        # otherwise ALL V17.493 CPU and DX11 tools fail with STATUS_DLL_NOT_FOUND
        # on clean CI or systems without the Vulkan runtime installed.
        if(MSVC)
            target_link_options(moteur3d_v16_core PRIVATE "/DELAYLOAD:vulkan-1.dll")
            target_link_libraries(moteur3d_v16_core PRIVATE delayimp)
        endif()
        target_compile_definitions(moteur3d_v16_core PUBLIC M3D_V17_VULKAN_ENABLED=1)
    else()
        target_sources(moteur3d_v16_core PRIVATE
            "${M3D_VULKAN_STUB_SOURCE}")
        target_compile_definitions(moteur3d_v16_core PUBLIC M3D_V17_VULKAN_ENABLED=0)
    endif()
else()
    target_sources(moteur3d_v16_core PRIVATE
        "${M3D_VULKAN_STUB_SOURCE}")
    target_compile_definitions(moteur3d_v16_core PUBLIC M3D_V17_VULKAN_ENABLED=0)
endif()
set(M3D_AVX_SOURCES)
foreach(M3D_SOURCE IN LISTS M3D_RENDER_SOURCES)
    if(M3D_SOURCE MATCHES "/src/simd/avx2/")
        list(APPEND M3D_AVX_SOURCES "${M3D_SOURCE}")
    endif()
endforeach()
if(MSVC)
    set_source_files_properties(${M3D_AVX_SOURCES} PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    target_compile_options(moteur3d_v16_core PRIVATE /O2 /EHsc /utf-8)
else()
    if(M3D_AVX_SOURCES)
        set_source_files_properties(${M3D_AVX_SOURCES} PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
    target_compile_options(moteur3d_v16_core PRIVATE -O2 -Wall -Wextra -Wpedantic)
endif()
