cmake_minimum_required(VERSION 3.23)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(desktop C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)
set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL RelWithDebInfo Release "")
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo Release "")

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)
option(BUILD_DESKTOP_DEV "Build the window with a test renderer and its checks, requires mimalloc" OFF)

set(PHAUSIS_UPDATE_ADDRESS "https://siposcsaba89.github.io/phausis/latest.json" CACHE STRING "Address of the file with the newest versions, https only. Empty: the program does not look for them")
if (NOT PHAUSIS_UPDATE_ADDRESS MATCHES "^(https://[A-Za-z0-9.-]+(:[0-9]+)?/[A-Za-z0-9._~/+-]*)?$")
    message(FATAL_ERROR "PHAUSIS_UPDATE_ADDRESS is \"${PHAUSIS_UPDATE_ADDRESS}\", but must be a plain https address or empty")
endif()

set(REPOSITORY ${CMAKE_CURRENT_SOURCE_DIR}/../..)

add_library(desktop_logic STATIC
    src/logic/actions.cpp
    src/logic/actions.h
    src/logic/compare_line.cpp
    src/logic/compare_line.h
    src/logic/controls.cpp
    src/logic/controls.h
    src/logic/copy_speed.cpp
    src/logic/copy_speed.h
    src/logic/crop_frame.cpp
    src/logic/crop_frame.h
    src/logic/crop_tool.cpp
    src/logic/crop_tool.h
    src/logic/curve_points.cpp
    src/logic/curve_points.h
    src/logic/curve_tones.cpp
    src/logic/curve_tones.h
    src/logic/curve_tool.cpp
    src/logic/curve_tool.h
    src/logic/dialog_content.h
    src/logic/draw_reasons.cpp
    src/logic/draw_reasons.h
    src/logic/drive_threads.cpp
    src/logic/drive_threads.h
    src/logic/editor.cpp
    src/logic/editor.h
    src/logic/feedback_page.cpp
    src/logic/feedback_page.h
    src/logic/file_messages.cpp
    src/logic/file_messages.h
    src/logic/folder_tree.cpp
    src/logic/folder_tree.h
    src/logic/gallery.cpp
    src/logic/gallery.h
    src/logic/grid.cpp
    src/logic/grid.h
    src/logic/grid_sections.cpp
    src/logic/grid_sections.h
    src/logic/histogram.cpp
    src/logic/histogram.h
    src/logic/history_list.cpp
    src/logic/history_list.h
    src/logic/import_messages.cpp
    src/logic/import_messages.h
    src/logic/import_photos.cpp
    src/logic/import_photos.h
    src/logic/insertions.cpp
    src/logic/insertions.h
    src/logic/key_table.cpp
    src/logic/key_table.h
    src/logic/key_texts.cpp
    src/logic/key_texts.h
    src/logic/layout.cpp
    src/logic/layout.h
    src/logic/linked_views.cpp
    src/logic/linked_views.h
    src/logic/log_error.cpp
    src/logic/log_error.h
    src/logic/look_credits.cpp
    src/logic/look_credits.h
    src/logic/look_messages.cpp
    src/logic/look_messages.h
    src/logic/memory_relief.cpp
    src/logic/memory_relief.h
    src/logic/messages.cpp
    src/logic/messages.h
    src/logic/moving_size.cpp
    src/logic/moving_size.h
    src/logic/newest.h
    src/logic/overview_map.cpp
    src/logic/overview_map.h
    src/logic/photo_counts.cpp
    src/logic/photo_counts.h
    src/logic/photo_bursts.cpp
    src/logic/photo_bursts.h
    src/logic/photo_data.cpp
    src/logic/photo_data.h
    src/logic/photo_days.cpp
    src/logic/photo_days.h
    src/logic/photo_formats.cpp
    src/logic/photo_formats.h
    src/logic/photo_groups.cpp
    src/logic/photo_groups.h
    src/logic/photo_listing.cpp
    src/logic/photo_listing.h
    src/logic/photo_order.cpp
    src/logic/photo_order.h
    src/logic/photo_selection.cpp
    src/logic/photo_selection.h
    src/logic/photo_tool.h
    src/logic/picker_tool.h
    src/logic/picture_place.cpp
    src/logic/picture_place.h
    src/logic/picture_requests.cpp
    src/logic/picture_requests.h
    src/logic/label_timer.cpp
    src/logic/label_timer.h
    src/logic/popup.cpp
    src/logic/popup.h
    src/logic/read_ahead.cpp
    src/logic/read_ahead.h
    src/logic/screen_matrix.cpp
    src/logic/screen_matrix.h
    src/logic/section_order.cpp
    src/logic/section_order.h
    src/logic/side_by_side.cpp
    src/logic/side_by_side.h
    src/logic/gradient_tool.cpp
    src/logic/gradient_tool.h
    src/logic/photo_on_canvas.cpp
    src/logic/photo_on_canvas.h
    src/logic/spot_tool.cpp
    src/logic/spot_tool.h
    src/logic/texts.cpp
    src/logic/touch_gesture.cpp
    src/logic/touch_gesture.h
    src/logic/texts.h
    src/logic/thumbnail_loader.cpp
    src/logic/thumbnail_loader.h
    src/logic/updates.cpp
    src/logic/updates.h
    src/logic/view.cpp
    src/logic/view.h
    src/logic/window_content.cpp
    src/logic/window_content.h
    src/system/collation.h
)
target_include_directories(desktop_logic PUBLIC src)
find_package(SDL3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
target_link_libraries(desktop_logic PUBLIC clients_log ::catalog ::core ::model PRIVATE ::rawio SDL3::SDL3 nlohmann_json::nlohmann_json)
if (WIN32)
    target_sources(desktop_logic PRIVATE src/system/collation_windows.cpp)
    target_compile_definitions(desktop_logic PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
elseif (ANDROID)
    target_sources(desktop_logic PRIVATE
        src/system/collation_android.cpp
        src/system/folder_watcher_linux.cpp
        src/system/java_collation_android.cpp
        src/system/java_collation_android.h
        src/system/return_android.cpp
        src/system/return_android.h
    )
    set_source_files_properties(src/system/collation_android.cpp PROPERTIES
        COMPILE_DEFINITIONS __ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__ COMPILE_OPTIONS -Werror=unguarded-availability)
    target_link_libraries(desktop_logic PRIVATE icu picked)
else()
    target_sources(desktop_logic PRIVATE src/system/collation_linux.cpp src/system/folder_watcher_linux.cpp)
endif()

find_package(RmlUi CONFIG REQUIRED)
find_package(volk CONFIG REQUIRED)
find_path(VMA_INCLUDE_DIR vk_mem_alloc.h PATH_SUFFIXES vma REQUIRED)
find_program(GLSLC glslc REQUIRED)

set(SHADER_FOLDER ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_FOLDER})
foreach(shader ui.vert colour.frag texture.frag marked_texture.frag gradient.frag)
    add_custom_command(OUTPUT ${SHADER_FOLDER}/${shader}.inc
        COMMAND ${GLSLC} -O -mfmt=c -o ${SHADER_FOLDER}/${shader}.inc ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
        DEPENDS shaders/${shader} shaders/to_screen.glsl)
    list(APPEND SHADER_FILES ${SHADER_FOLDER}/${shader}.inc)
endforeach()

add_library(desktop_gpu STATIC
    src/gpu/device.cpp
    src/gpu/device.h
    src/gpu/device_notes.cpp
    src/gpu/device_notes.h
    src/gpu/display_pictures.cpp
    src/gpu/display_pictures.h
    src/gpu/free_memory.cpp
    src/gpu/free_memory.h
    src/gpu/graphics.cpp
    src/gpu/graphics.h
    src/gpu/memory.cpp
    src/gpu/memory.h
    src/gpu/photo_texture.cpp
    src/gpu/photo_texture.h
    src/gpu/picture_display.cpp
    src/gpu/picture_display.h
    src/gpu/screen.cpp
    src/gpu/screen.h
    src/gpu/thumbnail_atlas.cpp
    src/gpu/thumbnail_atlas.h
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
target_link_libraries(desktop_gpu PUBLIC clients_log ::model ::render volk::volk RmlUi::RmlUi SDL3::SDL3)
if (WIN32)
    target_sources(desktop_gpu PRIVATE src/system/system_windows.cpp)
    set_source_files_properties(src/system/system_windows.cpp PROPERTIES COMPILE_DEFINITIONS VK_USE_PLATFORM_WIN32_KHR)
    target_compile_definitions(desktop_gpu PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(desktop_gpu PUBLIC comctl32 dwmapi ole32 shell32 user32)
elseif (ANDROID)
    target_sources(desktop_gpu PRIVATE src/system/process_linux.cpp src/system/system_android.cpp)
    set_source_files_properties(src/system/system_android.cpp PROPERTIES COMPILE_DEFINITIONS VK_USE_PLATFORM_ANDROID_KHR)
else()
    target_sources(desktop_gpu PRIVATE src/system/process_linux.cpp src/system/system_linux.cpp)
    set_source_files_properties(src/system/system_linux.cpp PROPERTIES
        COMPILE_DEFINITIONS "VK_USE_PLATFORM_WAYLAND_KHR;VK_USE_PLATFORM_XLIB_KHR")
endif()

add_library(desktop_app STATIC
    src/app/alive.h
    src/app/application.cpp
    src/app/application.h
    src/app/backup_tasks.cpp
    src/app/backup_tasks.h
    src/app/change_steps.cpp
    src/app/change_steps.h
    src/app/comparison.cpp
    src/app/comparison.h
    src/app/crop_element.cpp
    src/app/crop_element.h
    src/app/curve_element.cpp
    src/app/curve_element.h
    src/app/day_headings.cpp
    src/app/day_headings.h
    src/app/dialog_tiles.cpp
    src/app/dialog_tiles.h
    src/app/dialogs.cpp
    src/app/dialogs.h
    src/app/editor_menu.cpp
    src/app/editor_menu.h
    src/app/element_pointer.h
    src/app/explorer.cpp
    src/app/explorer.h
    src/app/export_dialog.cpp
    src/app/export_dialog.h
    src/app/file_tasks.cpp
    src/app/file_tasks.h
    src/app/filter_tasks.cpp
    src/app/filter_tasks.h
    src/app/folder_dialog.h
    src/app/folder_view.cpp
    src/app/folder_view.h
    src/app/gallery_view.cpp
    src/app/gallery_view.h
    src/app/graphics_tasks.cpp
    src/app/graphics_tasks.h
    src/app/group_tasks.cpp
    src/app/group_tasks.h
    src/app/help_tasks.cpp
    src/app/help_tasks.h
    src/app/histogram_element.cpp
    src/app/histogram_element.h
    src/app/icon_element.cpp
    src/app/icon_element.h
    src/app/idle_thumbnails.cpp
    src/app/idle_thumbnails.h
    src/app/ended_job.cpp
    src/app/ended_job.h
    src/app/import_dialog.cpp
    src/app/import_dialog.h
    src/app/job_progress.cpp
    src/app/job_progress.h
    src/app/kept_photos.cpp
    src/app/kept_photos.h
    src/app/jpeg_pictures.cpp
    src/app/jpeg_pictures.h
    src/app/key_press.cpp
    src/app/key_press.h
    src/app/key_page.cpp
    src/app/key_page.h
    src/app/language_tasks.cpp
    src/app/language_tasks.h
    src/app/filmstrip.cpp
    src/app/large_view.cpp
    src/app/large_view.h
    src/app/layout_tasks.cpp
    src/app/layout_tasks.h
    src/app/touch_tasks.cpp
    src/app/touch_tasks.h
    src/app/touch_gallery.cpp
    src/app/touch_gallery.h
    src/app/look_list.cpp
    src/app/look_list.h
    src/app/look_pictures.cpp
    src/app/look_pictures.h
    src/app/look_tasks.cpp
    src/app/look_tasks.h
    src/app/main_loop.cpp
    src/app/main_loop.h
    src/app/map_view.cpp
    src/app/map_view.h
    src/app/mark_tasks.cpp
    src/app/mark_tasks.h
    src/app/memory_tasks.cpp
    src/app/memory_tasks.h
    src/app/next_photo.cpp
    src/app/next_photo.h
    src/app/panel_tasks.cpp
    src/app/panel_tasks.h
    src/app/part.cpp
    src/app/part.h
    src/app/photo_element.cpp
    src/app/photo_element.h
    src/app/photo_map.cpp
    src/app/photo_map.h
    src/app/picture_flow.cpp
    src/app/picture_flow.h
    src/app/picture_source.cpp
    src/app/picture_source.h
    src/app/preset_tasks.cpp
    src/app/preset_tasks.h
    src/app/preview_pictures.cpp
    src/app/preview_pictures.h
    src/app/rendered_photo.cpp
    src/app/rendered_photo.h
    src/app/rename_dialog.cpp
    src/app/rename_dialog.h
    src/app/report_tasks.cpp
    src/app/report_tasks.h
    src/app/resources.cpp
    src/app/resources.h
    src/app/resting_photo.cpp
    src/app/resting_photo.h
    src/app/screen_colour_tasks.cpp
    src/app/screen_colour_tasks.h
    src/app/screen_notes.cpp
    src/app/screen_notes.h
    src/app/settings_tasks.cpp
    src/app/settings_tasks.h
    src/app/settings_window.cpp
    src/app/settings_window.h
    src/app/shapes.cpp
    src/app/sharpness_tasks.cpp
    src/app/sharpness_tasks.h
    src/app/shapes.h
    src/app/shown_photo.cpp
    src/app/shown_photo.h
    src/app/side_by_side_view.cpp
    src/app/side_by_side_view.h
    src/app/start.cpp
    src/app/start.h
    src/app/drawn_element.cpp
    src/app/drawn_element.h
    src/app/gradient_element.cpp
    src/app/gradient_element.h
    src/app/spot_element.cpp
    src/app/spot_element.h
    src/app/stars_element.cpp
    src/app/stars_element.h
    src/app/thumbnail_store.cpp
    src/app/thumbnail_store.h
    src/app/thumbnail_element.cpp
    src/app/thumbnail_element.h
    src/app/tone_source.cpp
    src/app/tone_source.h
    src/app/touch_input.cpp
    src/app/touch_input.h
    src/app/ui.cpp
    src/app/ui.h
    src/app/update_tasks.cpp
    src/app/update_tasks.h
    src/app/view_thumbnails.cpp
    src/app/view_thumbnails.h
    src/app/whole_picture.cpp
    src/app/whole_picture.h
    src/app/window_place.cpp
    src/app/window_place.h
    src/app/work_tasks.cpp
    src/app/work_tasks.h
    src/system/other_programs.h
    src/system/work_notice.h
    src/system/bars.h
    src/system/file_browser.h
    src/system/folders.h
    src/system/screen_colours.h
    src/system/web_page.h
    third_party/rmlui/RmlUi_Platform_SDL.cpp
    third_party/rmlui/RmlUi_Platform_SDL.h
)
target_include_directories(desktop_app SYSTEM PUBLIC third_party/rmlui)
target_compile_definitions(desktop_app PUBLIC RMLUI_SDL_VERSION_MAJOR=3)
if (WIN32)
    target_sources(desktop_app PRIVATE src/app/folder_dialog.cpp src/system/file_browser_windows.cpp
        src/system/folder_watcher_windows.cpp src/system/folders_windows.cpp src/system/screen_colours_windows.cpp
        src/system/web_page_windows.cpp)
    target_link_libraries(desktop_app PUBLIC cfgmgr32 dxgi gdi32 winhttp)
elseif (ANDROID)
    target_sources(desktop_app PRIVATE src/app/folder_dialog_android.cpp src/system/android_calls.cpp src/system/android_calls.h
        src/system/bars_android.cpp src/system/file_browser_android.cpp src/system/folders_android.cpp
        src/system/other_programs_android.cpp src/system/screen_colours_linux.cpp src/system/work_notice_android.cpp)
    target_link_libraries(desktop_app PRIVATE picked)
else()
    target_sources(desktop_app PRIVATE src/app/folder_dialog.cpp src/system/drives_linux.cpp src/system/file_browser_linux.cpp
        src/system/folders_linux.cpp src/system/screen_colours_linux.cpp src/system/web_page_linux.cpp)
endif()
target_link_libraries(desktop_app PUBLIC desktop_logic desktop_gpu clients_common ::rawio)

set(PROGRAM_FOLDER ${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>)
set(LICENCES_FOLDER ${PROGRAM_FOLDER}/licences)
set(COPY ${CMAKE_COMMAND} -E copy_if_different)
set(LICENCE_COMMANDS)
foreach(package
        rmlui itlib robin-hood-hashing freetype bzip2 libpng
        sdl3 volk vulkan-headers vulkan-memory-allocator spirv-headers
        dng-sdk xmp-toolkit-sdk expat libjxl brotli highway lcms
        libjpeg-turbo libspng zlib sqlite3 nlohmann-json eigen3 spdlog)
    list(APPEND LICENCE_COMMANDS COMMAND ${COPY}
        ${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/${package}/copyright ${LICENCES_FOLDER}/${package}.txt)
endforeach()
add_custom_target(desktop_files
    COMMAND ${CMAKE_COMMAND} -E make_directory ${LICENCES_FOLDER}
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/ui ${PROGRAM_FOLDER}/ui
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fonts ${PROGRAM_FOLDER}/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${REPOSITORY}/manual ${PROGRAM_FOLDER}/manual
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${REPOSITORY}/profiles ${PROGRAM_FOLDER}/profiles
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${REPOSITORY}/lenses ${PROGRAM_FOLDER}/lenses
    COMMAND ${COPY} ${CMAKE_CURRENT_SOURCE_DIR}/CREDITS.md ${PROGRAM_FOLDER}/CREDITS.md
    COMMAND ${COPY} ${CMAKE_CURRENT_SOURCE_DIR}/fonts/OFL.txt ${LICENCES_FOLDER}/inter.txt
    COMMAND ${COPY} ${REPOSITORY}/submodules/rawdecode/licences/CDDL-1.0.txt ${LICENCES_FOLDER}/CDDL-1.0.txt
    ${LICENCE_COMMANDS}
    VERBATIM)

if (NOT ANDROID) # clients/android has the start of the program there
    add_executable(phausis WIN32 src/app/main.cpp $<$<BOOL:${WIN32}>:icon/phausis.rc>)
    target_link_libraries(phausis PRIVATE desktop_app ::render)
    target_compile_definitions(phausis PRIVATE PHAUSIS_UPDATE_ADDRESS="${PHAUSIS_UPDATE_ADDRESS}")
    add_file_properties(phausis "Phausis RAW")
    add_dependencies(phausis desktop_files)
endif()

if (BUILD_DESKTOP_DEV)
    add_library(desktop_dev STATIC
        dev/checks.cpp
        dev/comparison_checks.cpp
        dev/crash_on_purpose.cpp
        dev/crash_on_purpose.h
        dev/crop_checks.cpp
        dev/day_checks.cpp
        dev/explorer_checks.cpp
        dev/export_checks.cpp
        dev/file_checks.cpp
        dev/gallery_checks.cpp
        dev/history_checks.cpp
        dev/import_checks.cpp
        dev/backup_checks.cpp
        dev/burst_checks.cpp
        dev/catalogue_measure.cpp
        dev/filter_checks.cpp
        dev/jpeg_checks.cpp
        dev/look_checks.cpp
        dev/manual_pictures.cpp
        dev/large_checks.cpp
        dev/large_file_checks.cpp
        dev/mark_checks.cpp
        dev/measure.cpp
        dev/overview_checks.cpp
        dev/panel_checks.cpp
        dev/preset_checks.cpp
        dev/preview_renderer.cpp
        dev/preview_renderer.h
        dev/report.h
        dev/report_checks.cpp
        dev/screen_colour_checks.cpp
        dev/screenshots.cpp
        dev/settings_checks.cpp
        dev/side_by_side_checks.cpp
        dev/gradient_checks.cpp
        dev/spot_checks.cpp
        dev/script.cpp
        dev/script.h
        dev/selection_checks.cpp
        dev/tile_checks.cpp
        dev/fingers.h
        dev/touch_checks.cpp
        dev/touch_tour.cpp
        dev/update_answers.h
        dev/update_checks.cpp
        dev/gallery_tour.cpp
    )
    target_include_directories(desktop_dev PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${REPOSITORY}/submodules/core/tests)
    target_link_libraries(desktop_dev PUBLIC desktop_app ::render)

    add_executable(phausis_dev dev/main.cpp $<$<BOOL:${WIN32}>:icon/phausis.rc>)
    target_include_directories(phausis_dev PRIVATE ${REPOSITORY}/submodules/core/tests)
    target_link_libraries(phausis_dev PRIVATE desktop_dev)
    add_dependencies(phausis_dev desktop_files)

    if (WIN32)
        # The validation layer of vcpkg corrupts the heap unless mimalloc is loaded at the start.
        find_package(mimalloc CONFIG REQUIRED)
        add_executable(phausis_validated dev/main.cpp)
        target_include_directories(phausis_validated PRIVATE ${REPOSITORY}/submodules/core/tests)
        target_link_libraries(phausis_validated PRIVATE mimalloc desktop_dev)
        target_link_options(phausis_validated PRIVATE /INCLUDE:mi_version)
        add_dependencies(phausis_validated desktop_files)
    endif()
endif()

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(desktop_tests
        tests/test_bursts.cpp
        tests/test_controls.cpp
        tests/test_crop.cpp
        tests/test_curve.cpp
        tests/test_editor.cpp
        tests/test_feedback_page.cpp
        tests/test_files.cpp
        tests/test_folder_reading.cpp
        tests/test_folders.cpp
        tests/test_gallery.cpp
        tests/test_gradients.cpp
        tests/test_grid_sections.cpp
        tests/test_histogram.cpp
        tests/test_history_list.cpp
        tests/test_import.cpp
        tests/test_key_table.cpp
        tests/test_layout.cpp
        tests/test_manual.cpp
        tests/test_overview_map.cpp
        tests/test_photo_data.cpp
        tests/test_photo_days.cpp
        tests/test_photo_formats.cpp
        tests/test_read_ahead.cpp
        tests/test_screen_colours.cpp
        tests/test_section_order.cpp
        tests/test_selection.cpp
        tests/test_side_by_side.cpp
        tests/test_texts.cpp
        tests/test_touch.cpp
        tests/test_updates.cpp
        tests/test_window_logic.cpp
    )
    if (NOT WIN32)
        target_sources(desktop_tests PRIVATE tests/test_folder_watcher.cpp)
    endif()
    target_include_directories(desktop_tests PRIVATE tests ${REPOSITORY}/submodules/core/tests)
    target_compile_definitions(desktop_tests PRIVATE DESKTOP_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(desktop_tests PRIVATE desktop_logic ::rawdecode nlohmann_json::nlohmann_json GTest::gtest GTest::gtest_main)
    gtest_discover_tests(desktop_tests)

    if (BUILD_DESKTOP_DEV)
        add_executable(desktop_window_tests tests/test_window.cpp)
        target_include_directories(desktop_window_tests PRIVATE tests)
        target_compile_definitions(desktop_window_tests PRIVATE DESKTOP_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(desktop_window_tests PRIVATE desktop_dev GTest::gtest GTest::gtest_main)
        gtest_discover_tests(desktop_window_tests)
    endif()
endif()
