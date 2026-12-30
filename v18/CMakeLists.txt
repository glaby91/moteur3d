cmake_minimum_required(VERSION 3.24)
project(CSE_WARP_V18 VERSION 18.0 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.json" V18_VERSION_JSON)
string(JSON V18_ENGINE_MAJOR GET "${V18_VERSION_JSON}" engine major)
string(JSON V18_ENGINE_BUILD GET "${V18_VERSION_JSON}" engine build)
string(JSON V18_MODULE_MANIFEST_RELATIVE GET "${V18_VERSION_JSON}" renderModules)
if(NOT V18_ENGINE_MAJOR EQUAL 18)
    message(FATAL_ERROR "The V18 project requires engine major 18")
endif()

get_filename_component(V18_REPOSITORY_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
get_filename_component(V18_MODULE_MANIFEST
    "${CMAKE_CURRENT_SOURCE_DIR}/${V18_MODULE_MANIFEST_RELATIVE}" ABSOLUTE)
include("${V18_REPOSITORY_ROOT}/cmake/RenderModules.cmake")
m3d_validate_render_modules("${V18_MODULE_MANIFEST}" "${V18_REPOSITORY_ROOT}")
m3d_render_module_revision("${V18_MODULE_MANIFEST}" object_scene_model V18_OBJECT_MODEL_REVISION)
m3d_render_module_revision("${V18_MODULE_MANIFEST}" object_scene_runtime V18_OBJECT_RUNTIME_REVISION)
m3d_render_module_revision("${V18_MODULE_MANIFEST}" scene_resources V18_SCENE_RESOURCES_REVISION)
m3d_render_module_revision("${V18_MODULE_MANIFEST}" render_request V18_RENDER_REQUEST_REVISION)
m3d_render_module_sources("${V18_MODULE_MANIFEST}" v18 "${V18_REPOSITORY_ROOT}" V18_MODULE_SOURCES)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network Multimedia)
find_package(Threads REQUIRED)
set(V17_REPOSITORY_ROOT "${V18_REPOSITORY_ROOT}/v17")
set(CSE_WARP_EXTERNAL_BACKENDS ON)
include("${V18_REPOSITORY_ROOT}/engine/CoreTarget.cmake")
target_sources(moteur3d_v16_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/backends/legacy_lighting_bridge.cpp")

add_library(warp_v18_scene_runtime STATIC ${V18_MODULE_SOURCES})
target_include_directories(warp_v18_scene_runtime PUBLIC
    "${V18_REPOSITORY_ROOT}/engine/scene"
    "${V18_REPOSITORY_ROOT}/engine/render"
    "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14"
    "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src")
target_link_libraries(warp_v18_scene_runtime PUBLIC Qt6::Core Qt6::Gui)
if(MSVC)
    target_compile_options(warp_v18_scene_runtime PRIVATE /utf-8 /MP)
endif()
target_compile_definitions(warp_v18_scene_runtime PUBLIC
    CSE_WARP_ENGINE_MAJOR=${V18_ENGINE_MAJOR}
    CSE_WARP_ENGINE_BUILD=${V18_ENGINE_BUILD}
    CSE_WARP_OBJECT_MODEL_REVISION=${V18_OBJECT_MODEL_REVISION}
    CSE_WARP_OBJECT_RUNTIME_REVISION=${V18_OBJECT_RUNTIME_REVISION}
    CSE_WARP_SCENE_RESOURCES_REVISION=${V18_SCENE_RESOURCES_REVISION}
    CSE_WARP_RENDER_REQUEST_REVISION=${V18_RENDER_REQUEST_REVISION})

option(WARP_BUILD_BACKEND_MODULES "Build V18-contract renderer modules" ON)
if(WARP_BUILD_BACKEND_MODULES)
    add_subdirectory(backends)
    add_subdirectory(nru)
endif()

if(BUILD_TESTING)
    set(V18_NATIVE_SRC "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src")
    add_executable(warp_v18_reflection_budget_test tests/reflection_budget_test.cpp)
    add_test(NAME warp_v18_reflection_budget_test COMMAND warp_v18_reflection_budget_test)
    set_tests_properties(warp_v18_reflection_budget_test PROPERTIES LABELS "quick;v18;optics")
    add_executable(warp_v18_frame_input_cache_test tests/frame_input_cache_test.cpp)
    add_test(NAME warp_v18_frame_input_cache_test COMMAND warp_v18_frame_input_cache_test)
    set_tests_properties(warp_v18_frame_input_cache_test PROPERTIES LABELS "quick;v18;frame")
    add_executable(warp_v18_shadow_depth_query_test tests/shadow_depth_query_test.cpp)
    target_include_directories(warp_v18_shadow_depth_query_test PRIVATE "${V18_NATIVE_SRC}")
    target_link_libraries(warp_v18_shadow_depth_query_test PRIVATE cse_warp::core)
    add_test(NAME warp_v18_shadow_depth_query_test COMMAND warp_v18_shadow_depth_query_test)
    set_tests_properties(warp_v18_shadow_depth_query_test PROPERTIES LABELS "quick;v18;shadows")
    add_executable(warp_v18_compute_pbr_policy_test tests/compute_pbr_policy_test.cpp)
    target_include_directories(warp_v18_compute_pbr_policy_test PRIVATE "${V18_NATIVE_SRC}")
    add_test(NAME warp_v18_compute_pbr_policy_test COMMAND warp_v18_compute_pbr_policy_test)
    set_tests_properties(warp_v18_compute_pbr_policy_test PROPERTIES LABELS "quick;v18;compute")
    add_executable(warp_v18_upload_memo_test tests/upload_memo_test.cpp)
    target_include_directories(warp_v18_upload_memo_test PRIVATE "${V18_NATIVE_SRC}")
    add_test(NAME warp_v18_upload_memo_test COMMAND warp_v18_upload_memo_test)
    set_tests_properties(warp_v18_upload_memo_test PROPERTIES LABELS "quick;v18;vulkan")
    add_executable(warp_v18_image_grade_test tests/image_grade_test.cpp)
    add_test(NAME warp_v18_image_grade_test COMMAND warp_v18_image_grade_test)
    set_tests_properties(warp_v18_image_grade_test PROPERTIES LABELS "quick;v18;image")
    add_executable(warp_v18_raster_light_pack_test tests/raster_light_pack_test.cpp)
    target_include_directories(warp_v18_raster_light_pack_test PRIVATE
        "${V18_NATIVE_SRC}" "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_raster_light_pack_test COMMAND warp_v18_raster_light_pack_test)
    set_tests_properties(warp_v18_raster_light_pack_test PROPERTIES LABELS "quick;v18;raster")
    add_executable(warp_v18_raster_material_cache_test tests/raster_material_cache_test.cpp)
    target_include_directories(warp_v18_raster_material_cache_test PRIVATE
        "${V18_NATIVE_SRC}" "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_raster_material_cache_test COMMAND warp_v18_raster_material_cache_test)
    set_tests_properties(warp_v18_raster_material_cache_test PROPERTIES LABELS "quick;v18;dx11")
    add_executable(warp_v18_raster_shadow_weights_test tests/raster_shadow_weights_test.cpp)
    add_test(NAME warp_v18_raster_shadow_weights_test COMMAND warp_v18_raster_shadow_weights_test)
    set_tests_properties(warp_v18_raster_shadow_weights_test PROPERTIES LABELS "quick;v18;shadows")
    if(WIN32)
        add_executable(warp_v18_ssr_genesis_shader_test tests/ssr_genesis_shader_test.cpp)
        target_include_directories(warp_v18_ssr_genesis_shader_test PRIVATE "${V18_NATIVE_SRC}")
        target_link_libraries(warp_v18_ssr_genesis_shader_test PRIVATE d3dcompiler)
        if(MSVC)
            target_compile_options(warp_v18_ssr_genesis_shader_test PRIVATE /utf-8 /EHsc)
        endif()
        add_test(NAME warp_v18_ssr_genesis_shader_test COMMAND warp_v18_ssr_genesis_shader_test)
        set_tests_properties(warp_v18_ssr_genesis_shader_test PROPERTIES LABELS "quick;v18;dx11;optics")
        add_executable(warp_v18_atmosphere_shader_test tests/atmosphere_shader_test.cpp)
        target_include_directories(warp_v18_atmosphere_shader_test PRIVATE "${V18_NATIVE_SRC}")
        target_link_libraries(warp_v18_atmosphere_shader_test PRIVATE d3dcompiler)
        add_test(NAME warp_v18_atmosphere_shader_test COMMAND warp_v18_atmosphere_shader_test)
        set_tests_properties(warp_v18_atmosphere_shader_test PROPERTIES LABELS "quick;v18;dx11;weather")
        add_executable(warp_v18_dx11_raster_shader_test tests/dx11_raster_shader_test.cpp)
        target_include_directories(warp_v18_dx11_raster_shader_test PRIVATE "${V18_NATIVE_SRC}")
        target_link_libraries(warp_v18_dx11_raster_shader_test PRIVATE d3dcompiler)
        if(MSVC)
            target_compile_options(warp_v18_dx11_raster_shader_test PRIVATE /utf-8)
        endif()
        add_test(NAME warp_v18_dx11_raster_shader_test COMMAND warp_v18_dx11_raster_shader_test)
        set_tests_properties(warp_v18_dx11_raster_shader_test PROPERTIES LABELS "quick;v18;dx11")
    endif()
    add_executable(warp_v18_pipeline_handoffs_test tests/pipeline_handoffs_test.cpp)
    add_test(NAME warp_v18_pipeline_handoffs_test COMMAND warp_v18_pipeline_handoffs_test)
    set_tests_properties(warp_v18_pipeline_handoffs_test PROPERTIES LABELS "quick;v18;pipeline")
    add_executable(warp_v18_shadow_build_test tests/shadow_build_test.cpp)
    target_link_libraries(warp_v18_shadow_build_test PRIVATE Threads::Threads)
    target_include_directories(warp_v18_shadow_build_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_shadow_build_test COMMAND warp_v18_shadow_build_test)
    set_tests_properties(warp_v18_shadow_build_test PROPERTIES LABELS "quick;v18;shadows")
    add_executable(warp_v18_dx11_readback_test tests/dx11_readback_test.cpp)
    target_include_directories(warp_v18_dx11_readback_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src")
    add_test(NAME warp_v18_dx11_readback_test COMMAND warp_v18_dx11_readback_test)
    set_tests_properties(warp_v18_dx11_readback_test PROPERTIES LABELS "quick;v18;dx11")
    add_executable(warp_v18_shadow_depth_ranks_test tests/shadow_depth_ranks_test.cpp)
    target_include_directories(warp_v18_shadow_depth_ranks_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_shadow_depth_ranks_test COMMAND warp_v18_shadow_depth_ranks_test)
    set_tests_properties(warp_v18_shadow_depth_ranks_test PROPERTIES LABELS "quick;v18;shadows")
    add_executable(warp_v18_benchmark_diagnostics_test tests/benchmark_diagnostics_test.cpp)
    target_link_libraries(warp_v18_benchmark_diagnostics_test PRIVATE Qt6::Core Qt6::Gui)
    add_test(NAME warp_v18_benchmark_diagnostics_test COMMAND warp_v18_benchmark_diagnostics_test)
    set_tests_properties(warp_v18_benchmark_diagnostics_test PROPERTIES LABELS "quick;v18;benchmark")
    add_executable(warp_v18_benchmark_catalog_test tests/benchmark_catalog_test.cpp app/benchmark_catalog.cpp)
    target_link_libraries(warp_v18_benchmark_catalog_test PRIVATE Qt6::Core Qt6::Network)
    add_test(NAME warp_v18_benchmark_catalog_test COMMAND warp_v18_benchmark_catalog_test)
    set_tests_properties(warp_v18_benchmark_catalog_test PROPERTIES LABELS "quick;v18;benchmark")
    add_executable(warp_v18_physics_index_test tests/physics_index_test.cpp
        "${V18_REPOSITORY_ROOT}/engine/physics/physics_core.cpp")
    add_test(NAME warp_v18_physics_index_test COMMAND warp_v18_physics_index_test)
    set_tests_properties(warp_v18_physics_index_test PROPERTIES LABELS "quick;v18;physics")
    add_executable(warp_v18_raster_updates_test tests/raster_updates_test.cpp)
    target_include_directories(warp_v18_raster_updates_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_raster_updates_test COMMAND warp_v18_raster_updates_test)
    set_tests_properties(warp_v18_raster_updates_test PROPERTIES LABELS "quick;v18;raster")
    add_executable(warp_v18_generic_instances_test tests/generic_instances_test.cpp)
    target_include_directories(warp_v18_generic_instances_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_generic_instances_test COMMAND warp_v18_generic_instances_test)
    set_tests_properties(warp_v18_generic_instances_test PROPERTIES LABELS "quick;v18;instancing")
    add_executable(warp_v18_object_visibility_test tests/object_visibility_test.cpp)
    add_test(NAME warp_v18_object_visibility_test COMMAND warp_v18_object_visibility_test)
    set_tests_properties(warp_v18_object_visibility_test PROPERTIES LABELS "quick;v18;visibility")
    add_executable(warp_v18_object_draw_spans_test tests/object_draw_spans_test.cpp)
    target_include_directories(warp_v18_object_draw_spans_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_object_draw_spans_test COMMAND warp_v18_object_draw_spans_test)
    set_tests_properties(warp_v18_object_draw_spans_test PROPERTIES LABELS "quick;v18;visibility")
    add_executable(warp_v18_scene_refit_test tests/scene_refit_test.cpp)
    target_include_directories(warp_v18_scene_refit_test PRIVATE
        "${V18_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14")
    add_test(NAME warp_v18_scene_refit_test COMMAND warp_v18_scene_refit_test)
    set_tests_properties(warp_v18_scene_refit_test PROPERTIES LABELS "quick;v18;scene-refit")
    add_executable(warp_v18_presentation_policy_test tests/presentation_policy_test.cpp)
    add_test(NAME warp_v18_presentation_policy_test COMMAND warp_v18_presentation_policy_test)
    set_tests_properties(warp_v18_presentation_policy_test PROPERTIES LABELS "quick;v18;presentation")
    set(V18_TEST_SCENE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/scenes/V17.653" CACHE PATH
        "Directory containing the converted V17.653 scene and resource manifest")
    add_executable(warp_v18_scene_pack_smoke tests/scene_pack_smoke.cpp)
    target_link_libraries(warp_v18_scene_pack_smoke PRIVATE warp_v18_scene_runtime)
    add_test(NAME warp_v18_scene_pack_smoke
        COMMAND warp_v18_scene_pack_smoke
            "${V18_TEST_SCENE_DIR}/scene.json"
            "${V18_TEST_SCENE_DIR}/scene-resources.json")
    set_tests_properties(warp_v18_scene_pack_smoke PROPERTIES
        LABELS "quick;v18;scene-pack"
        TIMEOUT 180)
    add_executable(warp_v18_physics_smoke tests/scene_physics_smoke.cpp
        app/scene_physics.cpp)
    target_link_libraries(warp_v18_physics_smoke PRIVATE warp_v18_scene_runtime cse_warp::core Threads::Threads)
    add_test(NAME warp_v18_physics_smoke COMMAND warp_v18_physics_smoke
        "${V18_TEST_SCENE_DIR}/scene.json" "${V18_TEST_SCENE_DIR}/scene-resources.json")
    set_tests_properties(warp_v18_physics_smoke PROPERTIES LABELS "quick;v18;physics" TIMEOUT 180)
    add_executable(warp_v18_collision_refit_test tests/collision_refit_test.cpp
        "${V18_REPOSITORY_ROOT}/engine/physics/collision_world.cpp")
    add_test(NAME warp_v18_collision_refit_test COMMAND warp_v18_collision_refit_test)
    set_tests_properties(warp_v18_collision_refit_test PROPERTIES LABELS "quick;v18;physics")
    add_executable(warp_v18_character_test tests/character_test.cpp
        "${V18_REPOSITORY_ROOT}/engine/physics/collision_world.cpp"
        "${V18_REPOSITORY_ROOT}/engine/physics/character_controller.cpp"
        "${V18_REPOSITORY_ROOT}/engine/physics/physics_core.cpp")
    add_test(NAME warp_v18_character_test COMMAND warp_v18_character_test)
    set_tests_properties(warp_v18_character_test PROPERTIES LABELS "quick;v18;physics")
    add_executable(warp_v18_roadmap_runtime_test tests/roadmap_runtime_test.cpp
        "${V18_REPOSITORY_ROOT}/engine/physics/physics_core.cpp")
    add_test(NAME warp_v18_roadmap_runtime_test COMMAND warp_v18_roadmap_runtime_test)
    set_tests_properties(warp_v18_roadmap_runtime_test PROPERTIES LABELS "quick;v18;physics;weather;scripts")
    add_executable(warp_v18_weather_test tests/weather_test.cpp)
    add_test(NAME warp_v18_weather_test COMMAND warp_v18_weather_test)
    set_tests_properties(warp_v18_weather_test PROPERTIES LABELS "quick;v18;weather")
endif()

option(WARP_BUILD_DX11_VIEWER "Build the Windows object viewer and its shaders" OFF)
option(WARP_BUILD_PORTABLE_VIEWER "Build the Qt viewer for portable validation" OFF)
if(WARP_BUILD_DX11_VIEWER)
    if(NOT WIN32)
        message(FATAL_ERROR "The DX11 viewer needs Windows and the Windows SDK")
    endif()
    include(cmake/Dx11Viewer.cmake)
    if(BUILD_TESTING)
        add_library(warp_v18_viewer_stage_compile OBJECT EXCLUDE_FROM_ALL
            app/backend_host.cpp app/render_settings_panel.cpp
            app/benchmark_settings.cpp app/scenario_runner.cpp)
        target_link_libraries(warp_v18_viewer_stage_compile PRIVATE
            Qt6::Widgets Qt6::Network Qt6::Multimedia warp_v18_scene_runtime)
        if(MSVC)
            target_compile_options(warp_v18_viewer_stage_compile PRIVATE /utf-8 /EHsc)
        endif()
    endif()
elseif(WARP_BUILD_PORTABLE_VIEWER)
    include(cmake/Dx11Viewer.cmake)
endif()

