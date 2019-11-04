cmake_minimum_required(VERSION 3.0)

project(RawPurify)

# Find includes in corresponding build directories
set(CMAKE_INCLUDE_CURRENT_DIR ON)
# Instruct CMake to run moc automatically when needed.
set(CMAKE_AUTOMOC ON)
SET(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC ON)
# Find the QtWidgets library
find_package(Qt5Widgets)


if (NOT TARGET ::napalm)
    find_package(napalm REQUIRED)
endif()
if (NOT TARGET ::CVLight)
    find_package(CVLight REQUIRED)
endif()

set(HDRS
    
)
set(SRCS
    main.cpp
    editor_window.cpp
    editor_window.h
    main_window.cpp
    main_window.h
    browser_window.cpp
    browser_window.h
    #mainwindow.qrc
    compute_state.h
    rp_utils.h
)

set(WIDGETS_SRCS 
    widgets/control_points_scene.h
    widgets/control_points_scene.cpp
    widgets/color_params_widget.cpp
    widgets/color_params_widget.h
    widgets/dockable_widget.cpp
    widgets/dockable_widget.h
    #widgets/toolbar.cpp
    #widgets/toolbar.h
    widgets/preview_widget.h
    widgets/preview_widget.cpp
    widgets/image_preview_form.h
    widgets/image_preview_form.cpp
)

qt5_wrap_ui(UI_FILES widgets/ui/coloreditor_widget.ui widgets/ui/image_preview_form.ui)
message(STATUS "UI generated: ${UI_FILES}")
add_executable(${PROJECT_NAME} ${HDRS} ${SRCS} ${UI_FILES} ${WIDGETS_SRCS}
    qdarkstyle/style.qrc
    #widgets/ui/coloreditor_widget.ui
    #widgets/ui/image_preview_form.ui
)
source_group("widgets" FILES ${WIDGETS_SRCS})
source_group("main" FILES ${SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE ::CVLight  Qt5::Widgets)

set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER application)
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()
install(TARGETS ${PROJECT_NAME} DESTINATION bin)
