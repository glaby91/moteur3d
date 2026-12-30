function(warp_v18_backend name id define renderer)
    if(name STREQUAL "cpu_gi")
        set(module_id cpu_renderer)
    elseif(name STREQUAL "dx11_raster")
        set(module_id d3d11_raster)
    elseif(name STREQUAL "dx11_compute")
        set(module_id d3d11_compute)
    elseif(name STREQUAL "vulkan")
        set(module_id vulkan_raster)
    else()
        set(module_id lumatrace2)
    endif()
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" "${module_id}" module_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" object_first_visibility visibility_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" shadow_regions_v18 shadow_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" backend_progress_v18 progress_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" backend_frame_v18 frame_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" function_profile profile_revision)
    if(V18_ENGINE_BUILD LESS 10)
        set(engine_build_label "00${V18_ENGINE_BUILD}")
    elseif(V18_ENGINE_BUILD LESS 100)
        set(engine_build_label "0${V18_ENGINE_BUILD}")
    else()
        set(engine_build_label "${V18_ENGINE_BUILD}")
    endif()
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" z_escargot esc_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" zreflect_optical reflect_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" z_memory memory_revision)
    m3d_render_module_revision("${V18_MODULE_MANIFEST}" lumatrace2 lt_revision)
    add_library(warp_v18_backend_${name} MODULE
        backend_module.cpp v18_scene_adapter.cpp
        "${V18_REPOSITORY_ROOT}/v17/${renderer}")
    target_include_directories(warp_v18_backend_${name} PRIVATE
        "${V18_REPOSITORY_ROOT}/engine/render"
        "${V18_REPOSITORY_ROOT}/engine/scene"
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14"
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src"
        "${V18_REPOSITORY_ROOT}/v17")
    target_compile_definitions(warp_v18_backend_${name} PRIVATE
        CSE_WARP_BACKEND_BUILD CSE_BACKEND_BUILD CSE_WARP_V18_BACKEND_ID="${id}" ${define}
        CSE_WARP_V18_BACKEND_VERSION="${V18_ENGINE_MAJOR}.${engine_build_label}/${module_id}-${module_revision}/visibility-${visibility_revision}/shadows-${shadow_revision}/frame-${frame_revision}/progress-${progress_revision}/profile-${profile_revision}"
        CSE_WARP_V18_ESC_REV="${esc_revision}" CSE_WARP_V18_REFLECT_REV="${reflect_revision}"
        CSE_WARP_V18_MEMORY_REV="${memory_revision}" CSE_WARP_V18_LT_REV="${lt_revision}"
        NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(warp_v18_backend_${name} PRIVATE
        cse_warp::core Qt6::Core Qt6::Gui Qt6::Network)
    if(WIN32)
        target_link_libraries(warp_v18_backend_${name} PRIVATE user32 dxgi crypt32)
    endif()
    set_target_properties(warp_v18_backend_${name} PROPERTIES
        PREFIX "" OUTPUT_NAME "${name}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/modules"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/modules"
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
    if(MSVC)
        target_compile_options(warp_v18_backend_${name} PRIVATE /utf-8 /EHsc /O2)
    endif()
endfunction()

warp_v18_backend(cpu_gi cpu_gi CSE_WARP_V18_CPU moteur3d_v17_render_cpu.cpp)
warp_v18_backend(vulkan vulkan CSE_WARP_V18_VULKAN moteur3d_v17_render_vulkan.cpp)
if(WIN32 OR WARP_BUILD_PORTABLE_VIEWER)
    warp_v18_backend(dx11_raster dx11_raster CSE_WARP_V18_DX11 moteur3d_v17_render_d3d11.cpp)
    # The DX11 optical path is implemented by the retained LumaTrace module.
    target_sources(warp_v18_backend_dx11_raster PRIVATE
        "${V18_REPOSITORY_ROOT}/v17/moteur3d_v17_render_lumatrace.cpp")
    warp_v18_backend(dx11_compute dx11_compute CSE_WARP_V18_COMPUTE moteur3d_v17_render_compute.cpp)
    warp_v18_backend(lumatrace lumatrace CSE_WARP_V18_LUMATRACE moteur3d_v17_render_lumatrace.cpp)
endif()
