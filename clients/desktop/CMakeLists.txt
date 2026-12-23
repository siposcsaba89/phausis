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

find_package(RmlUi CONFIG REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(volk CONFIG REQUIRED)
find_path(VMA_INCLUDE_DIR vk_mem_alloc.h PATH_SUFFIXES vma REQUIRED)
find_program(GLSLC glslc REQUIRED HINTS ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/shaderc)

set(SHADER_FOLDER ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_FOLDER})
foreach(shader ui.vert colour.frag texture.frag gradient.frag)
    add_custom_command(OUTPUT ${SHADER_FOLDER}/${shader}.inc
        COMMAND ${GLSLC} -O -mfmt=c -o ${SHADER_FOLDER}/${shader}.inc ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
        DEPENDS shaders/${shader})
    list(APPEND SHADER_FILES ${SHADER_FOLDER}/${shader}.inc)
endforeach()

add_library(desktop_gpu STATIC
    src/gpu/device.cpp
    src/gpu/device.h
    src/gpu/graphics.cpp
    src/gpu/graphics.h
    src/gpu/memory.cpp
    src/gpu/memory.h
    src/gpu/picture_display.cpp
    src/gpu/picture_display.h
    src/gpu/screen.cpp
    src/gpu/screen.h
    src/gpu/shared_pictures.cpp
    src/gpu/shared_pictures.h
    src/gpu/ui_renderer.cpp
    src/gpu/ui_renderer.h
    src/gpu/vulkan.cpp
    src/gpu/vulkan.h
    src/system/system.h
    src/system/title_bar.h
    ${SHADER_FILES}
)
target_include_directories(desktop_gpu PUBLIC src PRIVATE ${SHADER_FOLDER})
target_include_directories(desktop_gpu SYSTEM PUBLIC ${VMA_INCLUDE_DIR})
target_link_libraries(desktop_gpu PUBLIC ::model volk::volk_headers RmlUi::RmlUi SDL3::SDL3)
target_compile_definitions(desktop_gpu PUBLIC VK_NO_PROTOTYPES)
if (WIN32)
    target_sources(desktop_gpu PRIVATE src/system/system_windows.cpp)
    target_compile_definitions(desktop_gpu PUBLIC VK_USE_PLATFORM_WIN32_KHR NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(desktop_gpu PUBLIC comctl32 dwmapi user32)
else()
    target_sources(desktop_gpu PRIVATE src/system/system_linux.cpp)
    target_compile_definitions(desktop_gpu PUBLIC VK_USE_PLATFORM_WAYLAND_KHR VK_USE_PLATFORM_XLIB_KHR)
endif()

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
