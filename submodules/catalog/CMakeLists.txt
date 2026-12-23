cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(catalog CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

if (NOT TARGET ::color)
    find_package(color REQUIRED)
endif()
if (NOT TARGET ::model)
    find_package(model REQUIRED)
endif()
if (NOT TARGET ::core)
    find_package(core REQUIRED)
endif()
find_package(unofficial-sqlite3 CONFIG REQUIRED)

set(PUBLIC_HDRS
    include/${PROJECT_NAME}/catalogue_file.h
    include/${PROJECT_NAME}/imported_files.h
    include/${PROJECT_NAME}/photo_cache.h
    include/${PROJECT_NAME}/thumbnail.h
)

add_library(${PROJECT_NAME} STATIC
    ${PUBLIC_HDRS}
    src/cache_file.cpp
    src/cache_file.h
    src/catalogue_file.cpp
    src/database.cpp
    src/database.h
    src/imported_files.cpp
    src/photo_cache.cpp
    src/thumbnail.cpp
)
add_library(::${PROJECT_NAME} ALIAS ${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME} PUBLIC ::core ::model ::color PRIVATE unofficial::sqlite3::sqlite3)
set_target_properties(${PROJECT_NAME} PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER libs)
target_include_directories(${PROJECT_NAME}
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/${PROJECT_NAME}>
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
    add_executable(catalog_tests tests/test_catalogue.cpp tests/test_imported_files.cpp tests/test_photo_cache.cpp tests/test_thumbnail.cpp)
    target_link_libraries(catalog_tests PRIVATE ::${PROJECT_NAME} unofficial::sqlite3::sqlite3 GTest::gtest GTest::gtest_main)
    set_target_properties(catalog_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(catalog_tests)
endif()
