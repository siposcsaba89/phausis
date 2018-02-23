cmake_minimum_required(VERSION 3.0)

project(PixelLight)

find_package(glew REQUIRED)
find_package(glfw3 REQUIRED)
find_package(imgui REQUIRED)

set(HDRS
    pixel_light.h
)
set(SRCS
    pixel_light.cpp
    dcraw.cpp
)

add_executable(${PROJECT_NAME} ${HDRS} ${SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE ::glew glfw ::imgui)
target_compile_definitions(${PROJECT_NAME} PRIVATE -DNO_JASPER=1 -DNO_JPEG=1 -DNO_LCMS=1)