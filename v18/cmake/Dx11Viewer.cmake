option(WARP_SELECTIVE_BUILD "Keep unchanged runtime modules from a verified base package" OFF)
find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Network Multimedia)
set(WARP_GIT_SHA "local" CACHE STRING "Git commit used for the viewer")
set(WARP_GIT_BRANCH "local" CACHE STRING "Exact Git branch used for the viewer")
if(NOT WARP_GIT_BRANCH MATCHES "^[A-Za-z0-9._/-]+$")
    message(FATAL_ERROR "WARP_GIT_BRANCH contains unsupported characters")
endif()
string(SUBSTRING "${WARP_GIT_SHA}" 0 12 WARP_SHORT_SHA)

add_executable(warp_viewer WIN32
    "${V18_REPOSITORY_ROOT}/v18/app/main.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/viewer_scene.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/backend_host.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/gpu_presenter.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/render_settings_panel.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/render_worker.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/scene_physics.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/scene_physics_runner.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/scene_collision.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/rain_overlay.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/benchmark_settings.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/scene_audio.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/scene_inspector.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/hardware_lab.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/memory_benchmark.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/profile_window.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/scenario_runner.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/benchmark.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/benchmark_window.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/benchmark_catalog.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/github_store.cpp"
    "${V18_REPOSITORY_ROOT}/v18/app/update_service.cpp"
)
target_compile_definitions(warp_viewer PRIVATE WARP_GIT_SHA="${WARP_SHORT_SHA}"
    WARP_GIT_FULL_SHA="${WARP_GIT_SHA}" WARP_GIT_BRANCH="${WARP_GIT_BRANCH}")
target_link_libraries(warp_viewer PRIVATE Qt6::Widgets Qt6::Network Qt6::Multimedia Threads::Threads warp_v18_scene_runtime cse_warp::core)
set_target_properties(warp_viewer PROPERTIES OUTPUT_NAME "CSE_WARP")
set(branding "${V18_REPOSITORY_ROOT}/assets/branding")
qt_add_resources(warp_viewer viewer_branding PREFIX "/branding"
    BASE "${branding}" FILES "${branding}/warp-v18-icon-01.svg")

qt_add_resources(warp_viewer viewer_benchmark_scripts PREFIX "/benchmark"
    BASE "${V18_REPOSITORY_ROOT}/v18/tools" FILES "${V18_REPOSITORY_ROOT}/v18/tools/Invoke-WarpRemoteBenchmark.ps1")

# The installer is embedded in the executable.
qt_add_resources(warp_viewer viewer_updater PREFIX "/updater"
    BASE "${V18_REPOSITORY_ROOT}/v18/updater" FILES
    "${V18_REPOSITORY_ROOT}/v18/updater/install.ps1"
    "${V18_REPOSITORY_ROOT}/v18/updater/Warp-PathSafety.ps1")

foreach(backend IN ITEMS warp_v18_backend_cpu_gi warp_v18_backend_vulkan
    warp_v18_backend_dx11_raster warp_v18_backend_dx11_compute warp_v18_backend_lumatrace
    warp_v18_backend_nru)
    if(TARGET ${backend} AND NOT WARP_SELECTIVE_BUILD)
        add_dependencies(warp_viewer ${backend})
        add_custom_command(TARGET warp_viewer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:warp_viewer>/backends"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${backend}>"
                "$<TARGET_FILE_DIR:warp_viewer>/backends/" VERBATIM)
    endif()
endforeach()
if(WIN32)
    target_link_libraries(warp_viewer PRIVATE dxgi d3d11)
    add_custom_command(TARGET warp_viewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:moteur3d_v16_core>"
            "$<TARGET_FILE_DIR:warp_viewer>/" VERBATIM)
endif()
add_custom_command(TARGET warp_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:warp_viewer>/audio"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${V18_REPOSITORY_ROOT}/v18/audio/radio-test-v17.wav"
        "$<TARGET_FILE_DIR:warp_viewer>/audio/"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:warp_viewer>/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src/shaders/m3d_raytrace_compute.hlsl"
        "$<TARGET_FILE_DIR:warp_viewer>/shaders/"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:warp_viewer>/materials"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${V18_REPOSITORY_ROOT}/v17/materials/zmaterial8192.json"
        "$<TARGET_FILE_DIR:warp_viewer>/materials/" VERBATIM)

if(Vulkan_FOUND)
    target_compile_definitions(warp_viewer PRIVATE CSE_WARP_MEMORY_VULKAN=1)
    target_include_directories(warp_viewer PRIVATE ${Vulkan_INCLUDE_DIRS})
    find_program(WARP_GLSLANG NAMES glslangValidator glslangValidator.exe
        HINTS "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin")
    if(NOT WARP_GLSLANG)
        message(FATAL_ERROR "glslangValidator is required for the V18 Vulkan viewer")
    endif()
    set(shader_dir "${V18_REPOSITORY_ROOT}/v17/vulkan")
    set(spv_dir "${CMAKE_CURRENT_BINARY_DIR}/vulkan-shaders")
    set(spv_outputs)
    function(warp_glsl output source)
        set(path "${spv_dir}/${output}.spv")
        add_custom_command(OUTPUT "${path}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${spv_dir}"
            COMMAND "${WARP_GLSLANG}" -V --target-env vulkan1.3 ${ARGN}
                "${shader_dir}/${source}" -o "${path}"
            DEPENDS "${shader_dir}/${source}" VERBATIM)
        set(spv_outputs ${spv_outputs} "${path}" PARENT_SCOPE)
    endfunction()
    foreach(shader IN ITEMS raster.vert raster.frag sky.vert sky.frag raster_box.vert raster_foliage.vert)
        warp_glsl("${shader}" "shaders/${shader}")
    endforeach()
    warp_glsl(object_cull.comp shaders/object_cull.comp)
    warp_glsl(raster_instance.vert shaders/raster_instance.vert)
    warp_glsl(raster_fast.frag shaders/raster.frag -DCSE_WARP_VK_FAST_FRAGMENT=1)
    warp_glsl(atmosphere.frag shaders/atmosphere.frag)
    warp_glsl(atmosphere_ms.frag shaders/atmosphere.frag -DZATM_MSAA=1)
    foreach(stage IN ITEMS vert frag)
        warp_glsl("z_escargot_spirv.resident.${stage}" "escargot_spirv/resident.${stage}")
    endforeach()
    warp_glsl(z_escargot_spirv.raster.vert shaders/raster.vert -DCSE_Z_ESCARGOT_SPIRV=1)
    warp_glsl(z_escargot_spirv.raster.baseline.frag shaders/raster.frag -DCSE_Z_ESCARGOT_SPIRV=1)
    warp_glsl(z_escargot_spirv.raster.fast.frag shaders/raster.frag -DCSE_Z_ESCARGOT_SPIRV=1 -DCSE_WARP_VK_FAST_FRAGMENT=1)
    add_custom_target(warp_v18_spirv DEPENDS ${spv_outputs})
    if(NOT WARP_SELECTIVE_BUILD)
        add_dependencies(warp_viewer warp_v18_spirv)
        add_custom_command(TARGET warp_viewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:warp_viewer>/vulkan"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${spv_outputs}
            "$<TARGET_FILE_DIR:warp_viewer>/vulkan/" VERBATIM)
    endif()
endif()
if(MSVC)
    target_compile_options(warp_viewer PRIVATE /utf-8 /MP)
endif()


