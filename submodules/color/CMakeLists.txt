cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(color CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

find_package(Eigen3 REQUIRED CONFIG)

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/camera_look.h
    include/${PROJECT_NAME}/color_temperature.h
    include/${PROJECT_NAME}/conversion.h
    include/${PROJECT_NAME}/curve.h
    include/${PROJECT_NAME}/gain_map.h
    include/${PROJECT_NAME}/geometry.h
    include/${PROJECT_NAME}/lens.h
    include/${PROJECT_NAME}/levels.h
    include/${PROJECT_NAME}/look_check.h
    include/${PROJECT_NAME}/output_space.h
    include/${PROJECT_NAME}/profile.h
    include/${PROJECT_NAME}/profile_store.h
    include/${PROJECT_NAME}/mosaic.h
    include/${PROJECT_NAME}/sensor.h
    include/${PROJECT_NAME}/srgb.h
    include/${PROJECT_NAME}/types.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/camera_look.cpp
    src/color_temperature.cpp
    src/conversion.cpp
    src/curve.cpp
    src/gain_map.cpp
    src/geometry.cpp
    src/interpolate.h
    src/lens.cpp
    src/levels.cpp
    src/look_check.cpp
    src/output_space.cpp
    src/profile.cpp
    src/profile_store.cpp
    src/srgb.cpp
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME} PUBLIC Eigen3::Eigen)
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
    find_package(nlohmann_json CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(color_tests
        tests/test_camera_look.cpp
        tests/test_conversion.cpp
        tests/test_curve.cpp
        tests/test_geometry.cpp
        tests/test_levels.cpp
        tests/test_look_check.cpp
        tests/test_mosaic.cpp
        tests/test_output_space.cpp
        tests/test_profile.cpp
    )
    target_link_libraries(color_tests PRIVATE ::${PROJECT_NAME} GTest::gtest GTest::gtest_main nlohmann_json::nlohmann_json)
    target_compile_definitions(color_tests PRIVATE PROFILES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../profiles")
    set_target_properties(color_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(color_tests)
endif()
