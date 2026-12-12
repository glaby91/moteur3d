# Experimental backend modules are opt-in and never replace the production path.
if(NOT CSE_WARP_EXTERNAL_BACKENDS)
    return()
endif()
# A per-configure token prevents mixing modules with another build tree or
# revision. Reconfiguration regenerates both host and module headers.
string(RANDOM LENGTH 40 ALPHABET 0123456789abcdef CSE_NATIVE_BUILD_TOKEN)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/backend_native_build.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/backend_native_build.h" @ONLY)
function(cse_backend_module name kind source)
    add_library(cse_backend_${name} MODULE backend_preview.cpp backend_native_entry.cpp "${CMAKE_CURRENT_SOURCE_DIR}/../${source}")
    target_include_directories(cse_backend_${name} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(cse_backend_${name} PRIVATE CSE_BACKEND_BUILD CSE_BACKEND_NAME="${name}" CSE_BACKEND_${kind} CSE_NATIVE_CONFIGURATION="$<CONFIG>")
    target_link_libraries(cse_backend_${name} PRIVATE cse_warp::core Qt6::Core Qt6::Gui Qt6::Network)
    if(WIN32)
        target_link_libraries(cse_backend_${name} PRIVATE user32 dxgi crypt32)
    endif()
    set_target_properties(cse_backend_${name} PROPERTIES PREFIX "" OUTPUT_NAME "${name}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/modules"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/modules"
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
    if(UNIX AND NOT APPLE)
        set_target_properties(cse_backend_${name} PROPERTIES INSTALL_RPATH "$ORIGIN/..")
    endif()
    if(APPLE)
        set_target_properties(cse_backend_${name} PROPERTIES SUFFIX ".dylib")
    endif()
    if(MSVC)
        target_compile_options(cse_backend_${name} PRIVATE /utf-8 /EHsc)
    endif()
endfunction()
cse_backend_module(cpu CPU moteur3d_v17_render_cpu.cpp)
if(WIN32)
    cse_backend_module(d3d11_compute COMPUTE moteur3d_v17_render_compute.cpp)
    cse_backend_module(d3d11_raster DX11 moteur3d_v17_render_d3d11.cpp)
    cse_backend_module(lumatrace LUMATRACE moteur3d_v17_render_lumatrace.cpp)
endif()
if(TARGET v17_vulkan_spirv)
    cse_backend_module(vulkan VULKAN moteur3d_v17_render_vulkan.cpp)
endif()

# Enable the real renderer ABI in the application and parity probe.
# Functions are invoked from the original render worker with the original
# Request, result, camera and shadow. Unsupported platform stubs stay local.
set(CSE_NATIVE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE INTERNAL "Native backend source directory" FORCE)
set(CSE_NATIVE_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}" CACHE INTERNAL "Native backend generated header directory" FORCE)
function(cse_enable_native_dispatch host)
    target_sources(${host} PRIVATE "${CSE_NATIVE_SOURCE_DIR}/backend_native_dispatch.cpp")
    target_include_directories(${host} PRIVATE "${CSE_NATIVE_BINARY_DIR}")
    target_compile_definitions(${host} PRIVATE CSE_NATIVE_CONFIGURATION="$<CONFIG>")
    set(modules cse_backend_cpu)
    if(WIN32)
        target_compile_definitions(${host} PRIVATE CSE_NATIVE_DX11)
        list(APPEND modules cse_backend_d3d11_compute cse_backend_d3d11_raster cse_backend_lumatrace)
    else()
        target_sources(${host} PRIVATE
            "${CSE_NATIVE_SOURCE_DIR}/../moteur3d_v17_render_compute.cpp"
            "${CSE_NATIVE_SOURCE_DIR}/../moteur3d_v17_render_d3d11.cpp"
            "${CSE_NATIVE_SOURCE_DIR}/../moteur3d_v17_render_lumatrace.cpp")
    endif()
    # LT2-only diagnostic does not depend on unavailable Vulkan SPIR-V entry points.
    if("${host}" STREQUAL "v17_escargot009_diagnostic")
        target_sources(${host} PRIVATE "${CSE_NATIVE_SOURCE_DIR}/../tools/escargot009_no_vulkan.cpp")
    elseif(TARGET cse_backend_vulkan)
        target_compile_definitions(${host} PRIVATE CSE_NATIVE_VULKAN)
        list(APPEND modules cse_backend_vulkan)
    else()
        target_sources(${host} PRIVATE "${CSE_NATIVE_SOURCE_DIR}/../moteur3d_v17_render_vulkan.cpp")
    endif()
    add_custom_target(${host}_native_modules
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${host}>/backends"
        VERBATIM)
    foreach(module IN LISTS modules)
        add_dependencies(${host}_native_modules ${module})
        add_custom_command(TARGET ${host}_native_modules POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${module}>"
                "$<TARGET_FILE_DIR:${host}>/backends/"
            VERBATIM)
    endforeach()
    add_dependencies(${host} ${host}_native_modules)
endfunction()

# Production packages need the native renderer targets, not the QA executables.
option(CSE_WARP_BACKEND_TESTS "Configure experimental backend QA targets" ON)
if(NOT CSE_WARP_BACKEND_TESTS)
    return()
endif()
find_package(Threads REQUIRED)
add_executable(v17_lt2_async_prepare_test ../tools/lt2_async_prepare_test.cpp)
target_link_libraries(v17_lt2_async_prepare_test PRIVATE Threads::Threads)
add_test(NAME v17_lt2_async_prepare COMMAND v17_lt2_async_prepare_test)
add_executable(v17_lt2_visibility_prepare_test ../tools/lt2_visibility_prepare_test.cpp)
target_include_directories(v17_lt2_visibility_prepare_test PRIVATE
    "${V17_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14"
    "${V17_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src")
target_link_libraries(v17_lt2_visibility_prepare_test PRIVATE Threads::Threads)
add_test(NAME v17_lt2_visibility_prepare COMMAND v17_lt2_visibility_prepare_test)
add_executable(v17_lt2_async_1000_test ../tools/lt2_async_1000_test.cpp)
target_include_directories(v17_lt2_async_1000_test PRIVATE "${V17_REPOSITORY_ROOT}/v17/escargot")
add_test(NAME v17_lt2_async_1000 COMMAND v17_lt2_async_1000_test)
add_executable(v17_lt2_rank_parity_test ../tools/lt2_rank_parity_test.cpp)
target_link_libraries(v17_lt2_rank_parity_test PRIVATE cse_warp::core Qt6::Core Qt6::Gui Threads::Threads)
if(MSVC)
    target_compile_options(v17_lt2_rank_parity_test PRIVATE /utf-8 /EHsc)
endif()
add_test(NAME v17_lt2_rank_parity COMMAND v17_lt2_rank_parity_test
    "${V17_REPOSITORY_ROOT}/scenes/v16/pavillon01/scene.json")
set_tests_properties(v17_lt2_rank_parity PROPERTIES RUN_SERIAL TRUE TIMEOUT 180
    ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:cse_warp::core>")
add_executable(v17_backend_lifecycle_test resource_lifecycle_test.cpp)
add_test(NAME v17_backend_lifecycle COMMAND v17_backend_lifecycle_test)
add_executable(v17_backend_catalog_test backend_catalog_test.cpp)
add_test(NAME v17_backend_catalog COMMAND v17_backend_catalog_test)
add_executable(v17_backend_policy_test backend_policy_test.cpp)
add_test(NAME v17_backend_policy COMMAND v17_backend_policy_test)
add_library(cse_backend_fixture MODULE backend_fixture.cpp)
target_compile_definitions(cse_backend_fixture PRIVATE CSE_BACKEND_BUILD)
set_target_properties(cse_backend_fixture PROPERTIES PREFIX "" OUTPUT_NAME "fixture")
if(APPLE)
    set_target_properties(cse_backend_fixture PROPERTIES SUFFIX ".dylib")
endif()
add_executable(v17_backend_loader_test backend_loader_test.cpp)
target_link_libraries(v17_backend_loader_test PRIVATE Qt6::Core Threads::Threads)
add_dependencies(v17_backend_loader_test cse_backend_fixture)
add_test(NAME v17_backend_loader COMMAND v17_backend_loader_test "$<TARGET_FILE_DIR:cse_backend_fixture>")
add_executable(v17_backend_probe backend_probe.cpp)
target_link_libraries(v17_backend_probe PRIVATE cse_warp::core Qt6::Core Qt6::Gui)
# Probe and module binaries share one folder. Copy the original shader assets
# even when only the optional backend targets are built.
function(cse_stage_probe target)
    if(TARGET v17_vulkan_spirv)
        add_dependencies(${target} v17_vulkan_spirv)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/vulkan"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${V17_VULKAN_SPIRV} "$<TARGET_FILE_DIR:${target}>/vulkan"
            VERBATIM)
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/shaders"
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/materials"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${V17_REPOSITORY_ROOT}/v17/materials/zmaterial8192.json"
            "$<TARGET_FILE_DIR:${target}>/materials"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${V17_REPOSITORY_ROOT}/experiments/2026-10-30-cote-ete-gt/native_v14/src/shaders/m3d_raytrace_compute.hlsl"
            "$<TARGET_FILE_DIR:${target}>/shaders"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:cse_warp::core>" "$<TARGET_FILE_DIR:${target}>"
        VERBATIM)
    add_dependencies(${target} moteur3d_v16_core)
endfunction()
cse_stage_probe(v17_backend_probe)
if(WIN32)
    add_executable(v17_modular_benchmark backend_stability_benchmark.cpp
        ../moteur3d_v17_render.cpp ../radio_audio.cpp)
    target_link_libraries(v17_modular_benchmark PRIVATE cse_warp::core Qt6::Core Qt6::Gui Qt6::Network user32 dxgi crypt32 xaudio2 psapi)
    if(MSVC)
        target_compile_options(v17_modular_benchmark PRIVATE /utf-8 /EHsc)
    endif()
    cse_enable_native_dispatch(v17_modular_benchmark)
    cse_stage_probe(v17_modular_benchmark)
    add_executable(v17_escargot009_diagnostic ../tools/escargot009_diagnostic.cpp ../moteur3d_v17_render.cpp)
    target_link_libraries(v17_escargot009_diagnostic PRIVATE cse_warp::core Qt6::Core Qt6::Gui Qt6::Network user32 dxgi crypt32 psapi)
    if(MSVC)
        target_compile_options(v17_escargot009_diagnostic PRIVATE /utf-8 /EHsc)
    endif()
    cse_enable_native_dispatch(v17_escargot009_diagnostic)
    cse_stage_probe(v17_escargot009_diagnostic)
endif()
add_dependencies(v17_backend_probe cse_backend_cpu)
if(TARGET cse_backend_vulkan)
    add_dependencies(v17_backend_probe cse_backend_vulkan)
endif()
if(WIN32)
    add_dependencies(v17_backend_probe cse_backend_d3d11_compute cse_backend_d3d11_raster cse_backend_lumatrace)
endif()
add_executable(v17_backend_reference_probe backend_reference_probe.cpp
    ../moteur3d_v17_render.cpp ../moteur3d_v17_render_cpu.cpp
    ../moteur3d_v17_render_compute.cpp ../moteur3d_v17_render_d3d11.cpp
    ../moteur3d_v17_render_vulkan.cpp ../moteur3d_v17_render_lumatrace.cpp)
target_link_libraries(v17_backend_reference_probe PRIVATE cse_warp::core Qt6::Core Qt6::Gui Qt6::Network)
if(WIN32)
    target_link_libraries(v17_backend_reference_probe PRIVATE user32 dxgi crypt32)
endif()
if(MSVC)
    target_compile_options(v17_backend_reference_probe PRIVATE /utf-8 /EHsc)
endif()
cse_stage_probe(v17_backend_reference_probe)
add_executable(v17_backend_native_probe backend_reference_probe.cpp ../moteur3d_v17_render.cpp)
target_link_libraries(v17_backend_native_probe PRIVATE cse_warp::core Qt6::Core Qt6::Gui Qt6::Network)
if(WIN32)
    target_link_libraries(v17_backend_native_probe PRIVATE user32 dxgi crypt32)
endif()
if(MSVC)
    target_compile_options(v17_backend_native_probe PRIVATE /utf-8 /EHsc)
endif()
cse_enable_native_dispatch(v17_backend_native_probe)
cse_stage_probe(v17_backend_native_probe)
add_executable(v17_backend_shared_probe backend_shared_probe.cpp)
target_link_libraries(v17_backend_shared_probe PRIVATE cse_warp::core Qt6::Core Qt6::Gui)
add_dependencies(v17_backend_shared_probe v17_backend_probe)
cse_stage_probe(v17_backend_shared_probe)
# Real scene tests are explicit. Run one path at a time to bound memory.
set(CSE_BACKEND_TEST_SCENE "" CACHE FILEPATH "Exact scene.json for real preview module probes")
option(CSE_BACKEND_TEST_GPU "Run hardware-dependent exact GPU parity tests" OFF)
if(CSE_BACKEND_TEST_SCENE)
    if(NOT EXISTS "${CSE_BACKEND_TEST_SCENE}")
        message(FATAL_ERROR "Backend probe scene not found")
    endif()
    add_test(NAME v17_backend_shared_cpu COMMAND v17_backend_shared_probe "$<TARGET_FILE_DIR:cse_backend_cpu>" "${CSE_BACKEND_TEST_SCENE}" cpu_gi)
    set_tests_properties(v17_backend_shared_cpu PROPERTIES RUN_SERIAL TRUE TIMEOUT 1250 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    if(WIN32 AND CSE_BACKEND_TEST_GPU)
        foreach(mode IN ITEMS d3d11_raster lumatrace)
            add_test(NAME "v17_backend_present_${mode}" COMMAND v17_backend_native_probe
                "${mode}" "${CSE_BACKEND_TEST_SCENE}" day --native-window)
            set_tests_properties("v17_backend_present_${mode}" PROPERTIES RUN_SERIAL TRUE TIMEOUT 600
                ENVIRONMENT "QT_QPA_PLATFORM=windows")
        endforeach()
    endif()
    set(modes cpu cpu_gi cpu_gi_extended)
    if(CSE_BACKEND_TEST_GPU)
        if(TARGET cse_backend_vulkan)
            list(APPEND modes vulkan)
        endif()
        if(WIN32)
            list(APPEND modes d3d11_compute d3d11_raster lumatrace)
        endif()
    endif()
    foreach(mode IN LISTS modes)
        foreach(period IN ITEMS day night)
            set(test_name "v17_backend_parity_${mode}_${period}")
            add_test(NAME "${test_name}" COMMAND ${CMAKE_COMMAND}
                "-DMODULE_EXE=$<TARGET_FILE:v17_backend_probe>"
                "-DREFERENCE_EXE=$<TARGET_FILE:v17_backend_reference_probe>"
                "-DMODULE_DIR=$<TARGET_FILE_DIR:cse_backend_cpu>"
                "-DMODE=${mode}" "-DSCENE=${CSE_BACKEND_TEST_SCENE}" "-DPERIOD=${period}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/backend_parity.cmake")
            set(native_test "v17_backend_native_parity_${mode}_${period}")
            add_test(NAME "${native_test}" COMMAND ${CMAKE_COMMAND}
                "-DMODULE_EXE=$<TARGET_FILE:v17_backend_native_probe>"
                "-DREFERENCE_EXE=$<TARGET_FILE:v17_backend_reference_probe>"
                "-DMODULE_DIR=$<TARGET_FILE_DIR:cse_backend_cpu>"
                "-DMODE=${mode}" "-DSCENE=${CSE_BACKEND_TEST_SCENE}" "-DPERIOD=${period}" -DNATIVE_HOST=ON
                -P "${CMAKE_CURRENT_SOURCE_DIR}/backend_parity.cmake")
            set_tests_properties("${native_test}" PROPERTIES RUN_SERIAL TRUE TIMEOUT 1250
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:cse_warp::core>")
            set_tests_properties("${test_name}" PROPERTIES RUN_SERIAL TRUE TIMEOUT 1250
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:cse_warp::core>")
        endforeach()
    endforeach()
endif()
