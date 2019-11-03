cmake_minimum_required(VERSION 3.0)

if (CMAKE_VERSION VERSION_GREATER 3.12.0)
  cmake_policy(SET CMP0074 NEW)
endif()
project(PixelLight)

option(BUILD_WITH_SUBMODULES "Build napalm and CVLight in the same project" OFF)

add_subdirectory(submodules/plutils)
add_subdirectory(submodules/app_utils)


if (BUILD_WITH_SUBMODULES)
    add_subdirectory(submodules/napalm)
    add_subdirectory(submodules/CVLight)
endif()



#add_subdirectory(RawLight)

find_package(glfw3 REQUIRED)
find_package(imgui REQUIRED)

if (NOT TARGET ::napalm)
    find_package(napalm REQUIRED)
endif()
if (NOT TARGET ::CVLight)
    find_package(CVLight REQUIRED)
endif()
if (NOT TARGET ::app_utils)
    find_package(app_utils REQUIRED)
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

set (CMDS_SRCS
    commands/debayer.h
    commands/debayer.cpp
    commands/hsv_correction.h
    commands/hsv_correction.cpp
    commands/tone_mapping.h
    commands/tone_mapping.cpp
    commands/cmd_histogram.h
    commands/cmd_histogram.cpp
    commands/operands.h
)

add_executable(${PROJECT_NAME} ${HDRS} ${SRCS} ${GUI_SRCS} ${CMDS_SRCS})

source_group(gui FILES ${GUI_SRCS})
source_group(commands FILES ${CMDS_SRCS})
source_group(app FILES ${HDRS} ${SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE 
    ::imgui ::napalm ::app_utils ::CVLight)

set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER application)
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()
install(TARGETS ${PROJECT_NAME} DESTINATION bin)

option (BUILD_PIXEL_LIGHT_QT "Build qt UI application" 0)

if (BUILD_PIXEL_LIGHT_QT)

    message(STATUS "Trying to find QT libraries and build RawPurify!")
    find_package(Qt5Widgets REQUIRED)
    
    if (Qt5Widgets_FOUND)
        message(STATUS "Found QT adding RawPurify!")
        add_subdirectory(RawPurify)
    endif()

endif()

add_subdirectory(mosaic_train_data_gen)



