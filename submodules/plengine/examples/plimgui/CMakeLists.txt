cmake_minimum_required(VERSION 3.20)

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

# The imgui GLFW/OpenGL3 backends are provided by the vcpkg imgui port
# (features glfw-binding, opengl3-binding); the old vendored copies in imgui/
# do not compile against imgui >= 1.87.
add_executable(${PROJECT_NAME} ${HDRS} ${SRCS} ${GUI_SRCS})

source_group(gui FILES ${GUI_SRCS})
source_group(app FILES ${HDRS} ${SRCS})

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
add_custom_target(${PROJECT_NAME}_profiles ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/profiles $<TARGET_FILE_DIR:${PROJECT_NAME}>/profiles)
add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}_profiles)
install(TARGETS ${PROJECT_NAME} DESTINATION bin)
install(DIRECTORY profiles DESTINATION bin)

