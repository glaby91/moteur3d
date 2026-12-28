# Independent reference backend. No V17 renderer, Qt or graphics SDK dependency.
m3d_render_module_sources("${V18_MODULE_MANIFEST}" v18_nru "${V18_REPOSITORY_ROOT}" NRU_SOURCES INCLUDE_OPTIONAL)
m3d_render_module_revision("${V18_MODULE_MANIFEST}" nru_reference NRU_REVISION)
add_library(warp_v18_backend_nru MODULE ${NRU_SOURCES})
target_compile_features(warp_v18_backend_nru PRIVATE cxx_std_17)
target_compile_definitions(warp_v18_backend_nru PRIVATE CSE_WARP_BACKEND_BUILD
    CSE_WARP_NRU_REVISION="${NRU_REVISION}")
set_target_properties(warp_v18_backend_nru PROPERTIES PREFIX "" OUTPUT_NAME "nru"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/nru/modules"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/nru/modules"
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(MSVC)
    target_compile_options(warp_v18_backend_nru PRIVATE /utf-8 /EHsc /O2)
endif()
if(BUILD_TESTING)
    add_executable(warp_v18_nru_reference_test "${CMAKE_CURRENT_SOURCE_DIR}/../tests/nru_reference_test.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/nru_composer.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/nru_render.cpp")
    target_compile_features(warp_v18_nru_reference_test PRIVATE cxx_std_17)
    add_test(NAME warp_v18_nru_reference_test COMMAND warp_v18_nru_reference_test)
    set_tests_properties(warp_v18_nru_reference_test PROPERTIES LABELS "quick;v18;nru")
endif()

