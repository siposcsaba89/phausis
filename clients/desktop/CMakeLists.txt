cmake_minimum_required(VERSION 3.23)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(desktop C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)
set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL RelWithDebInfo Release "")
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo Release "")

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

set(REPOSITORY ${CMAKE_CURRENT_SOURCE_DIR}/../..)
if (PROJECT_IS_TOP_LEVEL)
    if (BUILD_UNIT_TESTS)
        enable_testing()
    endif()
    foreach(module rawdecode color model rawio core)
        add_subdirectory(${REPOSITORY}/submodules/${module} ${CMAKE_BINARY_DIR}/${module})
    endforeach()
endif()

add_library(desktop_logic STATIC
    src/logic/controls.cpp
    src/logic/controls.h
    src/logic/draw_reasons.cpp
    src/logic/draw_reasons.h
    src/logic/editor.cpp
    src/logic/editor.h
    src/logic/key_commands.cpp
    src/logic/key_commands.h
    src/logic/messages.cpp
    src/logic/messages.h
    src/logic/newest.h
    src/logic/picture_requests.cpp
    src/logic/picture_requests.h
    src/logic/view.cpp
    src/logic/view.h
)
target_include_directories(desktop_logic PUBLIC src)
target_link_libraries(desktop_logic PUBLIC ::core ::model)

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(desktop_tests
        tests/test_controls.cpp
        tests/test_editor.cpp
        tests/test_window_logic.cpp
    )
    target_include_directories(desktop_tests PRIVATE ${REPOSITORY}/submodules/core/tests)
    target_link_libraries(desktop_tests PRIVATE desktop_logic GTest::gtest GTest::gtest_main)
    gtest_discover_tests(desktop_tests)
endif()
