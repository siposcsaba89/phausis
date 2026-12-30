cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(render CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests, requires gtest" OFF)

if (NOT TARGET ::color)
    find_package(color REQUIRED)
endif()
if (NOT TARGET ::model)
    find_package(model REQUIRED)
endif()
if (NOT TARGET ::napalm)
    find_package(napalm REQUIRED)
endif()
if (NOT TARGET ::CVLight)
    find_package(CVLight REQUIRED)
endif()
find_package(Threads REQUIRED)

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/display.h
    include/${PROJECT_NAME}/gpu_renderer.h
    include/${PROJECT_NAME}/image_version.h
    include/${PROJECT_NAME}/lens_measurement.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/checks.cpp
    src/checks.h
    src/detail_settings.cpp
    src/detail_settings.h
    src/fringe_measurement.cpp
    src/fringe_measurement.h
    src/gpu.h
    src/gpu_renderer.cpp
    src/napalm_gpu.cpp
    src/napalm_gpu.h
    src/noise_bands.cpp
    src/noise_bands.h
    src/mosaic_noise.cpp
    src/mosaic_noise.h
    src/noise_model.cpp
    src/noise_model.h
    src/photo_noise.cpp
    src/photo_noise.h
    src/probe_area.cpp
    src/probe_area.h
    src/render_setup.cpp
    src/render_setup.h
    src/scheduler.cpp
    src/scheduler.h
    src/source_search.cpp
    src/source_search.h
    src/spot_plan.cpp
    src/spot_plan.h
    src/strips.cpp
    src/strips.h
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME}
    PUBLIC ::model ::color ::napalm
    PRIVATE ::CVLight Threads::Threads)
set_target_properties(${PROJECT_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER libs)
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
    PRIVATE src
)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/gen/${PROJECT_NAME}-config-version.cmake"
    VERSION 0.0.1
    COMPATIBILITY AnyNewerVersion
)
configure_file(cmake/${PROJECT_NAME}-config.cmake.in ${PROJECT_NAME}-config.cmake @ONLY)
install(TARGETS ${PROJECT_NAME} EXPORT ${PROJECT_NAME}-targets
    ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/gen/${PROJECT_NAME}-config-version.cmake
    DESTINATION lib/cmake/${PROJECT_NAME})
install(EXPORT ${PROJECT_NAME}-targets NAMESPACE :: DESTINATION lib/cmake/${PROJECT_NAME})
install(FILES ${PUBLIC_HDRS} DESTINATION include/${PROJECT_NAME}/${PROJECT_NAME})

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)

    add_executable(render_tests
        tests/fake_gpu.h
        tests/request_support.h
        tests/test_calculations.cpp
        tests/test_scheduler.cpp
        tests/test_spots.cpp
    )
    target_include_directories(render_tests PRIVATE src)
    target_link_libraries(render_tests PRIVATE ::${PROJECT_NAME} ::CVLight GTest::gtest GTest::gtest_main)
    gtest_discover_tests(render_tests)

    # ctest -LE gpu leaves these out
    add_executable(render_gpu_tests
        tests/request_support.h
        tests/test_gpu.cpp
    )
    target_include_directories(render_gpu_tests PRIVATE src)
    target_link_libraries(render_gpu_tests PRIVATE ::${PROJECT_NAME} ::CVLight ::napalm GTest::gtest GTest::gtest_main)
    gtest_discover_tests(render_gpu_tests PROPERTIES LABELS gpu RESOURCE_LOCK gpu)

    set_target_properties(render_tests render_gpu_tests PROPERTIES
        DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
endif()
