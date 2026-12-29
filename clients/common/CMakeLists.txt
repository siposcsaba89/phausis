cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(clients_common CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

find_package(nlohmann_json CONFIG REQUIRED)
find_package(ZLIB REQUIRED)

find_package(Git QUIET)
set(REPOSITORY ${CMAKE_CURRENT_SOURCE_DIR}/../..)
add_custom_target(build_version
    COMMAND ${CMAKE_COMMAND}
        -DPIXELLIGHT_VERSION=${PIXELLIGHT_VERSION} -DGIT=${GIT_EXECUTABLE} -DSOURCE=${REPOSITORY}
        -DTEMPLATE=${CMAKE_CURRENT_SOURCE_DIR}/src/version.cpp.in -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/version.cpp
        -P ${REPOSITORY}/cmake/build_version.cmake
    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/version.cpp
    COMMENT "Checking the version"
    VERBATIM)
set_target_properties(build_version PROPERTIES FOLDER clients)
add_library(${PROJECT_NAME} STATIC
    include/common/backup.h
    include/common/computer.h
    include/common/data_lock.h
    include/common/json_value.h
    include/common/private_names.h
    include/common/problem_report.h
    include/common/program.h
    include/common/real_paths.h
    include/common/settings.h
    include/common/settings_store.h
    include/common/start_log.h
    include/common/version.h
    src/backup.cpp
    src/backup_names.h
    src/data_lock.cpp
    src/json_value.cpp
    src/private_names.cpp
    src/problem_report.cpp
    src/program.cpp
    src/real_paths.cpp
    src/restore.cpp
    src/settings.cpp
    src/settings_store.cpp
    src/start_log.cpp
    src/wide_text.cpp
    src/wide_text.h
    src/work_log.cpp
    src/work_log.h
    src/zip_file.cpp
    src/zip_file.h
    src/zip_reader.cpp
    src/zip_reader.h
    ${CMAKE_CURRENT_BINARY_DIR}/version.cpp
)
add_dependencies(${PROJECT_NAME} build_version)
target_include_directories(${PROJECT_NAME} PUBLIC include PRIVATE src ../../submodules/core/src)
target_link_libraries(${PROJECT_NAME}
    PUBLIC clients_log ::core ::model nlohmann_json::nlohmann_json
    PRIVATE ::analysis ::catalog ::lookfit ::rawio ZLIB::ZLIB)
if (WIN32)
    target_sources(${PROJECT_NAME} PRIVATE src/computer_windows.cpp)
    target_link_libraries(${PROJECT_NAME} PRIVATE ole32 shell32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
    target_sources(${PROJECT_NAME} PRIVATE src/computer_other.cpp)
endif()
set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER clients)

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(common_tests tests/test_backup.cpp tests/test_common.cpp tests/test_file_access.cpp tests/test_private_names.cpp tests/test_settings_store.cpp)
    target_include_directories(common_tests PRIVATE src)
    target_link_libraries(common_tests PRIVATE ${PROJECT_NAME} ::catalog GTest::gtest GTest::gtest_main)
    if (WIN32)
        target_compile_definitions(common_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    target_compile_definitions(common_tests PRIVATE REPOSITORY_FOLDER="${REPOSITORY}")
    set_target_properties(common_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(common_tests)
endif()
