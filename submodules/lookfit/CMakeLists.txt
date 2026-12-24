cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(lookfit CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

if (NOT TARGET ::color)
    find_package(color REQUIRED)
endif()
if (NOT TARGET ::model)
    find_package(model REQUIRED)
endif()

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/camera_look_fitter.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/alignment.cpp
    src/alignment.h
    src/camera_look_fitter.cpp
    src/fft2d.cpp
    src/fft2d.h
    src/fine_match.cpp
    src/learn_look.cpp
    src/learn_look.h
    src/look_fit.cpp
    src/look_fit.h
    src/look_model.cpp
    src/look_model.h
    src/look_problem.cpp
    src/look_problem.h
    src/make_report.cpp
    src/photo_checks.cpp
    src/photo_checks.h
    src/photo_planes.h
    src/photo_survey.cpp
    src/photo_survey.h
    src/picture_planes.cpp
    src/plane.cpp
    src/plane.h
    src/prepare_photo.cpp
    src/progress_report.h
    src/raw_planes.cpp
    src/rough_match.cpp
    src/samples.cpp
    src/samples.h
    src/scene_choice.cpp
    src/scene_choice.h
    src/scene_facts.cpp
    src/scene_facts.h
    src/scene_groups.cpp
    src/scene_groups.h
    src/scene_key.cpp
    src/scene_key.h
    src/scene_tests.cpp
    src/scene_tests.h
    src/solver.cpp
    src/solver.h
    src/statistics.h
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME} PUBLIC ::model ::color)
set_target_properties(${PROJECT_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER libs)
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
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
    add_executable(lookfit_tests
        tests/synthetic_photo.h
        tests/test_alignment.cpp
        tests/test_fitter.cpp
        tests/test_look_fit.cpp
        tests/test_solver.cpp
        tests/test_survey.cpp
    )
    target_include_directories(lookfit_tests PRIVATE src)
    target_link_libraries(lookfit_tests PRIVATE ::${PROJECT_NAME} GTest::gtest GTest::gtest_main)
    set_target_properties(lookfit_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(lookfit_tests)
endif()
