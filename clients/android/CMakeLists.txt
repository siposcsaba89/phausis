cmake_minimum_required(VERSION 3.23)

project(android_app CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

# its name is known to MainActivity.java
add_library(pixellight_app SHARED
    src/main.cpp
    src/photo_access.cpp
    src/photo_access.h
)
target_include_directories(pixellight_app PRIVATE src)
target_link_libraries(pixellight_app PRIVATE desktop_app picked ::render)
target_link_options(pixellight_app PRIVATE -Wl,-u,JNI_OnLoad -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map)
set_target_properties(pixellight_app PROPERTIES OUTPUT_NAME pixellight FOLDER clients LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/exports.map)
add_dependencies(pixellight_app desktop_files)
