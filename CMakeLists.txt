cmake_minimum_required(VERSION 3.0)

project(PixelLight)

option(BUILD_WITH_SUBMODULES "Build napalm and CVLight in the same project" OFF)

if (BUILD_WITH_SUBMODULES)
    add_subdirectory(submodules/napalm)
    add_subdirectory(submodules/CVLight)
endif()

add_subdirectory(RawLight)

find_package(glew REQUIRED)
find_package(glfw3 REQUIRED)
find_package(imgui REQUIRED)

if (NOT TARGET ::napalm)
    find_package(napalm REQUIRED)
endif()
if (NOT TARGET ::CVLight)
    find_package(CVLight REQUIRED)
endif()

set(HDRS
    pixel_light.h
    window.h
)
set(SRCS
    pixel_light.cpp
    window.cpp
)
set (GUI_SRCS
    gui/color_settings.h
    gui/color_settings.cpp
    gui/gui_utils.h
    gui/file_browser.h
    gui/file_browser.cpp
    gui/preview_window.h
    gui/preview_window.cpp
)

add_executable(${PROJECT_NAME} ${HDRS} ${SRCS} ${GUI_SRCS})

source_group(gui FILES ${GUI_SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE ::imgui ::napalm ::RawLight)

set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER application)
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()
install(TARGETS ${PROJECT_NAME} DESTINATION bin)

find_package(Qt5Widgets QUIET)

if (Qt5Widgets_FOUND)
    message(STATUS "Found QT adding RawPurify!")
    add_subdirectory(RawPurify)
endif()
