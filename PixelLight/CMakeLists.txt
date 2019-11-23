cmake_minimum_required(VERSION 3.10)

project(PixelLight)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

# Find includes in corresponding build directories
set(CMAKE_INCLUDE_CURRENT_DIR ON)
# Instruct CMake to run moc automatically when needed.
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC_SEARCH_PATHS widgets/ui/)
# Find the QtWidgets library
find_package(Qt5Widgets)


if (NOT TARGET ::plengine)
    find_package(plengine REQUIRED)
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

set(UI_FILES
    widgets/ui/coloreditor_widget.ui
    widgets/ui/image_preview_form.ui
)

set(QRC_FILES
    qdarkstyle/style.qrc
    #mainwindow.qrc
)

add_executable(${PROJECT_NAME}
    ${HDRS}
    ${SRCS}
    ${CMDS_SRCS}
    ${WIDGETS_SRCS}
    ${UI_FILES}
    ${QRC_FILES})
source_group("widgets" FILES ${WIDGETS_SRCS})
source_group("main" FILES ${SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt5::Widgets
    ::plengine
)

if(UNIX)
    target_link_libraries(${PROJECT_NAME} PRIVATE GL)
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(${PROJECT_NAME} PROPERTIES RELWITHDEBINFO_POSTFIX _rd)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER application)
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()
install(TARGETS ${PROJECT_NAME} DESTINATION bin)
