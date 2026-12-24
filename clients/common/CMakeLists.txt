cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(clients_common CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

find_package(nlohmann_json CONFIG REQUIRED)

configure_file(src/version.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/version.cpp @ONLY)
add_library(${PROJECT_NAME} STATIC
    include/common/data_lock.h
    include/common/json_value.h
    include/common/program.h
    include/common/real_paths.h
    include/common/settings.h
    include/common/version.h
    src/data_lock.cpp
    src/json_value.cpp
    src/program.cpp
    src/real_paths.cpp
    src/settings.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/version.cpp
)
target_include_directories(${PROJECT_NAME} PUBLIC include)
target_link_libraries(${PROJECT_NAME}
    PUBLIC ::core ::model nlohmann_json::nlohmann_json
    PRIVATE ::analysis ::catalog ::rawio)
if (WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER clients)

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(common_tests tests/test_common.cpp)
    target_link_libraries(common_tests PRIVATE ${PROJECT_NAME} GTest::gtest GTest::gtest_main)
    if (WIN32)
        target_compile_definitions(common_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    set_target_properties(common_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(common_tests)
endif()
