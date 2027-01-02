cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(core CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

if (NOT TARGET ::color)
    find_package(color REQUIRED)
endif()
if (NOT TARGET ::model)
    find_package(model REQUIRED)
endif()
find_package(expat CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(Threads REQUIRED)

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/action.h
    include/${PROJECT_NAME}/command_list.h
    include/${PROJECT_NAME}/camera.h
    include/${PROJECT_NAME}/commands.h
    include/${PROJECT_NAME}/document.h
    include/${PROJECT_NAME}/edit_files.h
    include/${PROJECT_NAME}/edit_rules.h
    include/${PROJECT_NAME}/edit_session.h
    include/${PROJECT_NAME}/export.h
    include/${PROJECT_NAME}/export_files.h
    include/${PROJECT_NAME}/file_changes.h
    include/${PROJECT_NAME}/file_saver.h
    include/${PROJECT_NAME}/file_system.h
    include/${PROJECT_NAME}/folder_changes.h
    include/${PROJECT_NAME}/gallery_history.h
    include/${PROJECT_NAME}/history.h
    include/${PROJECT_NAME}/import_folders.h
    include/${PROJECT_NAME}/import_list.h
    include/${PROJECT_NAME}/import_places.h
    include/${PROJECT_NAME}/import_source.h
    include/${PROJECT_NAME}/import_thumbnails.h
    include/${PROJECT_NAME}/imported_store.h
    include/${PROJECT_NAME}/jobs.h
    include/${PROJECT_NAME}/jpeg_pairs.h
    include/${PROJECT_NAME}/local_adjustments.h
    include/${PROJECT_NAME}/local_time.h
    include/${PROJECT_NAME}/looks.h
    include/${PROJECT_NAME}/mark.h
    include/${PROJECT_NAME}/moved_files.h
    include/${PROJECT_NAME}/parallel.h
    include/${PROJECT_NAME}/param_list.h
    include/${PROJECT_NAME}/photo_import.h
    include/${PROJECT_NAME}/photo_catalogue.h
    include/${PROJECT_NAME}/photo_changes.h
    include/${PROJECT_NAME}/presets.h
    include/${PROJECT_NAME}/photo_filter.h
    include/${PROJECT_NAME}/photo_search.h
    include/${PROJECT_NAME}/picture_tools.h
    include/${PROJECT_NAME}/photo_names.h
    include/${PROJECT_NAME}/photo_profiles.h
    include/${PROJECT_NAME}/spots.h
    include/${PROJECT_NAME}/value.h
    include/${PROJECT_NAME}/verified_copy.h
    include/${PROJECT_NAME}/workers.h
    include/${PROJECT_NAME}/workspace.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/action.cpp
    src/arguments.cpp
    src/arguments.h
    src/camera_source.cpp
    $<$<PLATFORM_ID:Windows>:src/camera_windows.cpp>
    $<$<PLATFORM_ID:Windows>:src/camera_windows.h>
    src/command_list.cpp
    src/command_support.cpp
    src/command_support.h
    src/commands.cpp
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/device_search.cpp>
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/device_search.h>
    src/document.cpp
    src/drive_copy.cpp
    src/drive_copy.h
    src/earliest_time.h
    src/edit_commands.cpp
    src/edit_commands.h
    src/edit_files.cpp
    src/edit_format.cpp
    src/edit_format.h
    src/edit_rules.cpp
    src/edit_session.cpp
    src/exceptions.h
    src/export.cpp
    src/export_files.cpp
    src/file_changes.cpp
    src/desktop_camera.cpp
    src/desktop_camera.h
    src/file_commands.cpp
    src/file_commands.h
    src/file_names.cpp
    src/file_names.h
    src/file_replacing.cpp
    src/file_replacing.h
    src/file_saver.cpp
    src/file_system.cpp
    src/folder_changes.cpp
    src/folder_source.cpp
    src/gallery_history.cpp
    src/history.cpp
    src/import_commands.cpp
    src/import_commands.h
    src/import_folders.cpp
    src/import_list.cpp
    src/import_places.cpp
    src/import_place_names.h
    $<$<PLATFORM_ID:Windows>:src/import_places_windows.cpp>
    $<$<PLATFORM_ID:Linux>:src/import_places_linux.cpp>
    $<$<NOT:$<PLATFORM_ID:Windows,Linux>>:src/import_places_other.cpp>
    src/import_previews.cpp
    src/import_previews.h
    src/import_thumbnails.cpp
    src/imported_store.cpp
    src/job_commands.cpp
    src/job_commands.h
    src/jobs.cpp
    src/jpeg_pairs.cpp
    src/jpeg_preview.cpp
    src/jpeg_preview.h
    src/learn_look.cpp
    src/local_adjustment_commands.cpp
    src/local_adjustment_commands.h
    src/local_adjustments.cpp
    src/local_time.cpp
    src/look_commands.cpp
    src/look_commands.h
    src/look_photos.cpp
    src/look_photos.h
    src/looks.cpp
    src/main_queue.cpp
    src/main_queue.h
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/network_camera.cpp>
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/network_camera.h>
    src/parallel.cpp
    src/param_list.cpp
    src/photo_catalogue.cpp
    src/photo_changes.cpp
    src/photo_commands.cpp
    src/photo_commands.h
    src/photo_data.cpp
    src/photo_data.h
    src/photo_filter.cpp
    src/photo_import.cpp
    src/photo_names.cpp
    src/photo_profiles.cpp
    src/photo_search.cpp
    src/picture_tools.cpp
    src/preset_commands.cpp
    src/preset_commands.h
    src/presets.cpp
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/ptp_ip_camera.cpp>
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/ptp_ip_camera.h>
    src/recycle_bin.h
    $<$<PLATFORM_ID:Windows>:src/recycle_bin_windows.cpp>
    $<$<PLATFORM_ID:Linux>:src/recycle_bin_linux.cpp>
    $<$<NOT:$<PLATFORM_ID:Windows,Linux>>:src/recycle_bin_other.cpp>
    src/rename_steps.h
    src/renaming.cpp
    src/search_commands.cpp
    src/search_commands.h
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/socket_calls.h>
    $<$<PLATFORM_ID:Linux,Android>:src/socket_calls_posix.cpp>
    $<$<PLATFORM_ID:Windows>:src/socket_calls_windows.cpp>
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/sockets.cpp>
    $<$<PLATFORM_ID:Windows,Linux,Android>:src/sockets.h>
    src/source_thread.cpp
    src/source_thread.h
    src/spot_commands.cpp
    src/spot_commands.h
    src/spots.cpp
    src/temporary_copies.cpp
    src/temporary_copies.h
    src/text.cpp
    src/text.h
    src/value.cpp
    src/workers.cpp
    src/workspace.cpp
    src/xmp_marks.cpp
    src/xmp_marks.h
    src/xmp_rating.cpp
    src/xmp_rating.h
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME}
    PUBLIC ::model ::color
    PRIVATE Threads::Threads expat::expat $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>)
if (WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE advapi32 cfgmgr32 iphlpapi ole32 PortableDeviceGuids ws2_32)
endif()
# A new ParamId must be described in the parameter list.
target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<CXX_COMPILER_ID:Clang,AppleClang,GNU>:-Werror=switch>
    $<$<CXX_COMPILER_ID:MSVC>:/we4062>)
set_target_properties(${PROJECT_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER libs)
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
    PRIVATE
        src
)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/gen/${PROJECT_NAME}-config-version.cmake"
    VERSION 0.0.1
    COMPATIBILITY AnyNewerVersion
)
configure_file(cmake/${PROJECT_NAME}-config.cmake.in ${PROJECT_NAME}-config.cmake @ONLY)
install(TARGETS ${PROJECT_NAME} EXPORT ${PROJECT_NAME}-targets
    ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/gen/${PROJECT_NAME}-config-version.cmake
    DESTINATION lib/cmake/${PROJECT_NAME})
install(EXPORT ${PROJECT_NAME}-targets NAMESPACE :: DESTINATION lib/cmake/${PROJECT_NAME})
install(FILES ${PUBLIC_HDRS} DESTINATION include/${PROJECT_NAME}/${PROJECT_NAME})

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(core_tests
        tests/test_camera.cpp
        tests/test_command_list.cpp
        tests/test_commands.cpp
        $<$<PLATFORM_ID:Windows,Linux,Android>:tests/test_device_search.cpp>
        tests/test_document.cpp
        tests/test_edit_files.cpp
        tests/test_edit_rules.cpp
        tests/test_edit_session.cpp
        tests/test_export.cpp
        tests/test_file_changes.cpp
        tests/test_file_reader.cpp
        tests/test_file_saver.cpp
        tests/test_folder_changes.cpp
        tests/test_history.cpp
        tests/test_import.cpp
        tests/test_jobs.cpp
        tests/test_jpeg_photos.cpp
        tests/test_local_adjustments.cpp
        tests/test_local_time.cpp
        tests/test_looks.cpp
        tests/test_param_list.cpp
        tests/test_photo_changes.cpp
        tests/test_photo_names.cpp
        tests/test_photo_profiles.cpp
        tests/test_photo_search.cpp
        tests/test_picture_tools.cpp
        tests/test_presets.cpp
        $<$<PLATFORM_ID:Windows,Linux,Android>:tests/test_ptp_ip_camera.cpp>
        tests/test_saving.cpp
        tests/test_spots.cpp
        tests/test_threads.cpp
        tests/test_workspace.cpp
        tests/test_xmp_marks.cpp
    )
    target_compile_definitions(core_tests PRIVATE CORE_SOURCES="${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_include_directories(core_tests PRIVATE src tests)
    target_link_libraries(core_tests PRIVATE ::${PROJECT_NAME} GTest::gtest GTest::gtest_main)
    set_target_properties(core_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(core_tests)
endif()
