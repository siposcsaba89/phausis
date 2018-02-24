cmake_minimum_required(VERSION 3.0)

project(PixelLight)

option(BUILD_WITH_SUBMODULES "Build napalm and CVLight in the same project" OFF)

if (BUILD_WITH_SUBMODULES)
    add_subdirectory(submodules/napalm)
    add_subdirectory(submodules/CVLight)
endif()

find_package(glew REQUIRED)
find_package(glfw3 REQUIRED)
find_package(imgui REQUIRED)

if (NOT TARGET ::napalm)
    find_package(napalm REQUIRED)
endif()
if (NOT TARGET ::CVLight)
    find_package(CVLight REQUIRED)
endif()

set(HDRS
    pixel_light.h
    window.h
)
set(SRCS
    pixel_light.cpp
    dcraw.cpp
    window.cpp
)

add_executable(${PROJECT_NAME} ${HDRS} ${SRCS})

target_link_libraries(${PROJECT_NAME} PRIVATE ::imgui ::napalm)
target_compile_definitions(${PROJECT_NAME} PRIVATE -DNO_JASPER=1 -DNO_JPEG=1 -DNO_LCMS=1)

set_target_properties(${PROJECT_NAME} PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(${PROJECT_NAME} PROPERTIES FOLDER application)
if (MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "/MP")
endif()
install(TARGETS ${PROJECT_NAME} DESTINATION bin)