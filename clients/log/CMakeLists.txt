cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(clients_log CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

# Only the headers, so the programs need neither the library of spdlog nor fmt.
find_path(SPDLOG_INCLUDE_DIR spdlog/spdlog.h REQUIRED)

add_library(${PROJECT_NAME} STATIC
    include/log/crash.h
    include/log/log.h
    include/log/log_files.h
    src/append.h
    src/catch_crashes.h
    src/log.cpp
    src/log_files.cpp
)
target_include_directories(${PROJECT_NAME} PUBLIC include PRIVATE src)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE ${SPDLOG_INCLUDE_DIR})
if (WIN32)
    target_sources(${PROJECT_NAME} PRIVATE src/crash_text_windows.cpp src/crash_text_windows.h src/crash_windows.cpp)
    target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    target_sources(${PROJECT_NAME} PRIVATE src/crash_linux.cpp)
    if (ANDROID)
        set_source_files_properties(src/crash_linux.cpp PROPERTIES
            COMPILE_DEFINITIONS __ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__ COMPILE_OPTIONS -Werror=unguarded-availability)
    endif()
endif()
set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER clients)

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(log_tests tests/test_log.cpp)
    target_link_libraries(log_tests PRIVATE ${PROJECT_NAME} GTest::gtest GTest::gtest_main)
    set_target_properties(log_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(log_tests)
endif()
