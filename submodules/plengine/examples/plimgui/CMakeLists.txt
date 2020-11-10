cmake_minimum_required(VERSION 3.0)

if (CMAKE_VERSION VERSION_GREATER 3.12.0)
  cmake_policy(SET CMP0074 NEW)
endif()
project(PixelLight_imgui)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

find_package(glfw3 REQUIRED)
find_package(imgui REQUIRED)

if (NOT TARGET ::plengine)
    find_package(plengine REQUIRED)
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
    gui/events.h
    gui/save_file_dialog.h
    gui/save_file_dialog.cpp
)

set(IMGUI_SRCS
    imgui/imgui_impl_glfw.h
    imgui/imgui_impl_glfw.cpp
    imgui/imgui_impl_opengl3.h
    imgui/imgui_impl_opengl3.cpp
)

add_executable(${PROJECT_NAME} ${HDRS} ${SRCS} ${GUI_SRCS} ${IMGUI_SRCS})

source_group(gui FILES ${GUI_SRCS})
source_group(app FILES ${HDRS} ${SRCS})
source_group(imgui FILES ${IMGUI_SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE 
    imgui::imgui
    ::plengine
    glfw
    )
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(${PROJECT_NAME} PROPERTIES RELWITHDEBINFO_POSTFIX _rd)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER examples)
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()
install(TARGETS ${PROJECT_NAME} DESTINATION bin)

