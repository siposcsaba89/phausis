cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(rawdecode CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(RAWDECODE_BUILD_C_API "Build rawdecode_c, a shared library with a C interface" ON)
option(PIXELLIGHT_PANASONIC_DIFFERENCE_CODING
    "Read Panasonic RW2 files with difference coding (RawFormat 4 and 6). US patent 8,275,207 may cover it until about January 2030" ON)
option(BUILD_EXAMPLES "Build ${PROJECT_NAME} examples!" OFF)

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/file_source.h
    include/${PROJECT_NAME}/rawdecode.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/arw.cpp
    src/bits.h
    src/camera_matrices.cpp
    src/camera_matrices.h
    src/clip_levels.cpp
    src/clip_levels.h
    src/cr2.cpp
    src/cr2_colour_data.cpp
    src/cr2_colour_data.h
    src/cr3.cpp
    src/crx.cpp
    src/crx.h
    src/file_source.cpp
    src/formats.cpp
    src/formats.h
    src/lossless_jpeg.cpp
    src/lossless_jpeg.h
    src/matrix.cpp
    src/nef.cpp
    src/nikon_compressed.cpp
    src/nikon_compressed.h
    src/orf.cpp
    src/orf_samples.cpp
    src/orf_samples.h
    src/parallel.h
    src/pef.cpp
    src/picture_settings.cpp
    src/picture_settings.h
    src/raf.cpp
    src/raf_coder.h
    src/raf_compressed.cpp
    src/raf_compressed.h
    src/raf_layout.cpp
    src/raf_layout.h
    src/raf_stripe.cpp
    src/raf_stripe.h
    src/rawdecode.cpp
    src/reader.cpp
    src/reader.h
    src/rw2.cpp
    src/rw2_blocks.h
    src/rw2_packed.cpp
    src/rw2_packed.h
    src/rw2_stripes.cpp
    src/rw2_stripes.h
    src/unpack.h
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
if (PIXELLIGHT_PANASONIC_DIFFERENCE_CODING)
    target_sources(${PROJECT_NAME} PRIVATE src/rw2_differences.cpp src/rw2_differences.h)
    target_compile_definitions(${PROJECT_NAME} PUBLIC RAWDECODE_PANASONIC_DIFFERENCE_CODING)
endif()
find_package(Threads REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE Threads::Threads)
set_target_properties(${PROJECT_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER libs)
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
)
set(INSTALL_TARGETS ${PROJECT_NAME})

if (RAWDECODE_BUILD_C_API)
    list(APPEND PUBLIC_HDRS include/${PROJECT_NAME}/rawdecode_c.h)
    add_library(rawdecode_c SHARED include/${PROJECT_NAME}/rawdecode_c.h src/rawdecode_c.cpp)
    add_library(::rawdecode_c ALIAS rawdecode_c)
    target_compile_definitions(rawdecode_c PRIVATE RAWDECODE_C_BUILD)
    target_link_libraries(rawdecode_c PRIVATE ${PROJECT_NAME})
    target_include_directories(rawdecode_c
        INTERFACE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
    )
    set_target_properties(rawdecode_c PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER libs)
    list(APPEND INSTALL_TARGETS rawdecode_c)
endif()

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/gen/${PROJECT_NAME}-config-version.cmake"
    VERSION 0.0.1
    COMPATIBILITY AnyNewerVersion
)
configure_file(cmake/${PROJECT_NAME}-config.cmake.in ${PROJECT_NAME}-config.cmake @ONLY)
install(TARGETS ${INSTALL_TARGETS} EXPORT ${PROJECT_NAME}-targets
    ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME DESTINATION bin)
install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/gen/${PROJECT_NAME}-config-version.cmake
    DESTINATION lib/cmake/${PROJECT_NAME})
install(EXPORT ${PROJECT_NAME}-targets NAMESPACE :: DESTINATION lib/cmake/${PROJECT_NAME})
install(FILES ${PUBLIC_HDRS} DESTINATION include/${PROJECT_NAME}/${PROJECT_NAME})

if (BUILD_EXAMPLES)
    add_executable(rawdecode_info examples/rawdecode_info.cpp)
    set_target_properties(rawdecode_info PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER examples)
    target_link_libraries(rawdecode_info PRIVATE ::rawdecode)
    install(TARGETS rawdecode_info DESTINATION bin)
endif()
