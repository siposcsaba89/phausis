cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(cli CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

add_library(cli_logic STATIC
    src/call.cpp
    src/call.h
    src/help.cpp
    src/help.h
    src/output.cpp
    src/output.h
)
target_include_directories(cli_logic PUBLIC src)
target_link_libraries(cli_logic PUBLIC ::core ::model)
set_target_properties(cli_logic PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER clients)

add_executable(${PROJECT_NAME}
    src/main.cpp
    src/run.cpp
    src/run.h
)
target_link_libraries(${PROJECT_NAME} PRIVATE cli_logic clients_common ::render ::rawio)
add_file_properties(${PROJECT_NAME} "PixelLight command line")
set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME pixellight-cli
    DEBUG_POSTFIX _d
    RELWITHDEBINFO_POSTFIX _rd
    FOLDER clients)

set(PROFILES ${CMAKE_CURRENT_SOURCE_DIR}/../../profiles)
set(LENSES ${CMAKE_CURRENT_SOURCE_DIR}/../../lenses)
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROFILES} $<TARGET_FILE_DIR:${PROJECT_NAME}>/profiles
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${LENSES} $<TARGET_FILE_DIR:${PROJECT_NAME}>/lenses)
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)
install(DIRECTORY ${PROFILES} DESTINATION bin FILES_MATCHING PATTERN "*.json")
install(DIRECTORY ${LENSES} DESTINATION bin)

if (BUILD_UNIT_TESTS)
    enable_testing()
    add_test(NAME cli_version COMMAND ${PROJECT_NAME} --version)
    set_tests_properties(cli_version PROPERTIES PASS_REGULAR_EXPRESSION "pixellight-cli ${PIXELLIGHT_VERSION}")
    find_package(GTest CONFIG REQUIRED)
    include(GoogleTest)
    add_executable(cli_tests tests/test_call.cpp)
    target_link_libraries(cli_tests PRIVATE cli_logic GTest::gtest GTest::gtest_main)
    set_target_properties(cli_tests PROPERTIES DEBUG_POSTFIX _d RELWITHDEBINFO_POSTFIX _rd FOLDER tests)
    gtest_discover_tests(cli_tests)
endif()
