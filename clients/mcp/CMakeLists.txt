cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(mcp CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)

add_library(${PROJECT_NAME} STATIC
    include/mcp/line_reader.h
    include/mcp/server.h
    src/line_reader.cpp
    src/server.cpp
    src/tools.cpp
    src/tools.h
)
target_include_directories(${PROJECT_NAME} PUBLIC include)
target_link_libraries(${PROJECT_NAME} PUBLIC clients_common ::core ::model)
set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER clients)

add_executable(pixellight-mcp src/main.cpp)
target_link_libraries(pixellight-mcp PRIVATE ${PROJECT_NAME} ::render ::rawio)
add_file_properties(pixellight-mcp "PixelLight for AI programs (MCP server)")
set_target_properties(pixellight-mcp PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER clients)

set(PROFILES ${CMAKE_CURRENT_SOURCE_DIR}/../../profiles)
set(LENSES ${CMAKE_CURRENT_SOURCE_DIR}/../../lenses)
add_custom_command(TARGET pixellight-mcp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROFILES} $<TARGET_FILE_DIR:pixellight-mcp>/profiles
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${LENSES} $<TARGET_FILE_DIR:pixellight-mcp>/lenses)
install(TARGETS pixellight-mcp RUNTIME DESTINATION bin)
install(DIRECTORY ${LENSES} DESTINATION bin)

if (BUILD_UNIT_TESTS)
    enable_testing()
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(mcp_tests tests/test_server.cpp)
    target_include_directories(mcp_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../submodules/core/tests)
    target_link_libraries(mcp_tests PRIVATE ${PROJECT_NAME} GTest::gtest GTest::gtest_main)
    set_target_properties(mcp_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(mcp_tests)
endif()
