cmake_minimum_required(VERSION 3.24)
project(CSE_WARP_V18 VERSION 18.0 LANGUAGES CXX)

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
m3d_render_module_sources("${V18_MODULE_MANIFEST}" v18 "${V18_REPOSITORY_ROOT}" V18_MODULE_SOURCES)

find_package(Qt6 6.2 REQUIRED COMPONENTS Core)

add_library(warp_v18_scene_runtime STATIC ${V18_MODULE_SOURCES})
target_include_directories(warp_v18_scene_runtime PUBLIC
    "${V18_REPOSITORY_ROOT}/engine/scene")
target_link_libraries(warp_v18_scene_runtime PUBLIC Qt6::Core)
target_compile_definitions(warp_v18_scene_runtime PUBLIC
    CSE_WARP_ENGINE_MAJOR=${V18_ENGINE_MAJOR}
    CSE_WARP_ENGINE_BUILD=${V18_ENGINE_BUILD}
    CSE_WARP_OBJECT_MODEL_REVISION=${V18_OBJECT_MODEL_REVISION}
    CSE_WARP_OBJECT_RUNTIME_REVISION=${V18_OBJECT_RUNTIME_REVISION}
    CSE_WARP_SCENE_RESOURCES_REVISION=${V18_SCENE_RESOURCES_REVISION})
