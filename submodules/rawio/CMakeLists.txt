cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(rawio CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

if (NOT TARGET ::color)
    find_package(color REQUIRED)
endif()
if (NOT TARGET ::model)
    find_package(model REQUIRED)
endif()
if (NOT TARGET ::rawdecode)
    find_package(rawdecode REQUIRED)
endif()
find_package(dng_sdk REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(ZLIB REQUIRED)

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/icc_reader.h
    include/${PROJECT_NAME}/jpeg_files.h
    include/${PROJECT_NAME}/lens_list.h
    include/${PROJECT_NAME}/look_merge.h
    include/${PROJECT_NAME}/photo_files.h
    include/${PROJECT_NAME}/profile_files.h
    include/${PROJECT_NAME}/user_look_files.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/capture.cpp
    src/capture.h
    src/dng_corrections.cpp
    src/dng_corrections.h
    src/dng_gain_table.cpp
    src/dng_gain_table.h
    src/dng_photo.cpp
    src/dng_photo.h
    src/dng_sdk.cpp
    src/dng_sdk.h
    src/exif.cpp
    src/exif.h
    src/exif_reader.cpp
    src/exif_reader.h
    src/failure.cpp
    src/failure.h
    src/file_writer.cpp
    src/file_writer.h
    src/icc_profile.cpp
    src/icc_profile.h
    src/icc_reader.cpp
    src/jpeg.cpp
    src/jpeg.h
    src/jpeg_files.cpp
    src/jpeg_photo.cpp
    src/jpeg_photo.h
    src/lens_list.cpp
    src/look_choices.cpp
    src/look_choices.h
    src/look_merge.cpp
    src/look_reader.cpp
    src/look_reader.h
    src/look_store.cpp
    src/look_store.h
    src/look_writer.cpp
    src/look_writer.h
    src/native_photo.cpp
    src/native_photo.h
    src/photo_files.cpp
    src/preview_choice.h
    src/profile_files.cpp
    src/profile_list.h
    src/tiff.cpp
    src/tiff.h
    src/tiff_directory.cpp
    src/tiff_directory.h
    src/user_look_files.cpp
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME}
    PUBLIC ::model ::color
    PRIVATE ::rawdecode adobe::dng_sdk ZLIB::ZLIB
        $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>
        $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>)
set_target_properties(${PROJECT_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER libs)
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
    PRIVATE src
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
    add_executable(rawio_tests
        tests/test_compressed_raf.cpp
        tests/test_damaged_files.cpp
        tests/test_dng_corrections.cpp
        tests/test_dng_files.cpp
        tests/test_jpeg_files.cpp
        tests/test_jpeg_photos.cpp
        tests/test_lens_data.cpp
        tests/test_native_files.cpp
        tests/test_profile_files.cpp
        tests/test_rw2_files.cpp
        tests/test_threads.cpp
        tests/test_tiff_files.cpp
        tests/test_user_look_files.cpp
    )
    target_compile_definitions(rawio_tests PRIVATE SHIPPED_PROFILES="${CMAKE_CURRENT_SOURCE_DIR}/../../profiles"
        SHIPPED_LENSES="${CMAKE_CURRENT_SOURCE_DIR}/../../lenses/lensfun")
    target_include_directories(rawio_tests PRIVATE tests src)
    target_link_libraries(rawio_tests PRIVATE ::${PROJECT_NAME} ::core ::rawdecode nlohmann_json::nlohmann_json ZLIB::ZLIB
        $<IF:$<TARGET_EXISTS:libjpeg-turbo::turbojpeg>,libjpeg-turbo::turbojpeg,libjpeg-turbo::turbojpeg-static>
        GTest::gtest GTest::gtest_main)
    set_target_properties(rawio_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(rawio_tests)
endif()
