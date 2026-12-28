cmake_minimum_required(VERSION 3.20)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

project(android_measure CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

add_library(measure_logic STATIC
    ../cli/src/run.cpp
    ../cli/src/run.h
    src/files.cpp
    src/files.h
    src/measure.cpp
    src/measure.h
    src/report.cpp
    src/report.h
    src/speed.cpp
    src/speed.h
    src/window_images.cpp
    src/window_images.h
)
target_include_directories(measure_logic PRIVATE ../../submodules/render/src PUBLIC src)
target_link_libraries(measure_logic
    PUBLIC cli_logic clients_common
    PRIVATE ::render ::rawio ::CVLight ::napalm)
set_target_properties(measure_logic PROPERTIES FOLDER clients)

add_executable(pixellight-measure src/shell.cpp)
target_link_libraries(pixellight-measure PRIVATE measure_logic)
set_target_properties(pixellight-measure PROPERTIES FOLDER clients)

if (ANDROID)
    # its name and functions are known to the Java files
    add_library(measure SHARED src/app.cpp src/read_file.cpp)
    target_sources(measure_logic PRIVATE src/picked_trial.cpp src/picked_trial.h)
    target_link_libraries(measure_logic PRIVATE android picked ::catalog)
    target_link_libraries(measure PRIVATE measure_logic)
endif()
