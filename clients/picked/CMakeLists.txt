cmake_minimum_required(VERSION 3.23)

project(picked CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

add_library(picked STATIC
    include/picked/documents.h
    include/picked/picked_files.h
    src/documents.cpp
    src/picked_files.cpp
)
target_include_directories(picked PUBLIC include PRIVATE ../../submodules/core/src)
target_link_libraries(picked PUBLIC ::core)
set_target_properties(picked PROPERTIES FOLDER clients)
