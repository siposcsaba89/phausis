set(PLIMGUI_DIR ${CMAKE_CURRENT_LIST_DIR}/../../submodules/plengine/examples/plimgui)
find_package(glfw3 REQUIRED)
find_package(imgui REQUIRED)
find_package(OpenGL REQUIRED)

add_executable(render_check ${CMAKE_CURRENT_LIST_DIR}/render_check.cpp)
target_link_libraries(render_check PRIVATE ::plengine ::CVLight)

add_executable(viewer_check ${CMAKE_CURRENT_LIST_DIR}/viewer_check.cpp
    ${PLIMGUI_DIR}/window.cpp
    ${PLIMGUI_DIR}/gui/color_settings.cpp
    ${PLIMGUI_DIR}/gui/file_browser.cpp
    ${PLIMGUI_DIR}/gui/preview_window.cpp
    ${PLIMGUI_DIR}/gui/save_file_dialog.cpp)
target_include_directories(viewer_check PRIVATE ${PLIMGUI_DIR})
target_link_libraries(viewer_check PRIVATE imgui::imgui ::plengine glfw OpenGL::GL)
add_custom_command(TARGET viewer_check POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PLIMGUI_DIR}/profiles $<TARGET_FILE_DIR:viewer_check>/profiles)
