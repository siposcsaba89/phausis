cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(model CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

if (NOT TARGET ::color)
    find_package(color REQUIRED)
endif()

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/analysis.h
    include/${PROJECT_NAME}/append.h
    include/${PROJECT_NAME}/edit.h
    include/${PROJECT_NAME}/error.h
    include/${PROJECT_NAME}/file_reader.h
    include/${PROJECT_NAME}/file_writer.h
    include/${PROJECT_NAME}/geometry.h
    include/${PROJECT_NAME}/image.h
    include/${PROJECT_NAME}/image_writer.h
    include/${PROJECT_NAME}/look_fit.h
    include/${PROJECT_NAME}/look_library.h
    include/${PROJECT_NAME}/metadata.h
    include/${PROJECT_NAME}/photo.h
    include/${PROJECT_NAME}/program_name.h
    include/${PROJECT_NAME}/render.h
    include/${PROJECT_NAME}/tone.h
)

add_library(${PROJECT_NAME} INTERFACE ${PUBLIC_HDRS})
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME} INTERFACE ::color)
target_compile_features(${PROJECT_NAME} INTERFACE cxx_std_23)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER libs)
target_include_directories(${PROJECT_NAME}
    INTERFACE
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
install(TARGETS ${PROJECT_NAME} EXPORT ${PROJECT_NAME}-targets)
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
    add_executable(model_tests tests/test_model.cpp)
    target_link_libraries(model_tests PRIVATE ::${PROJECT_NAME} GTest::gtest GTest::gtest_main)
    set_target_properties(model_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(model_tests)
endif()
