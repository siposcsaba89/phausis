cmake_minimum_required(VERSION 3.20)

project(PixelLight)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL RelWithDebInfo Release "")
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo Release "")

option(BUILD_WITH_SUBMODULES "Build napalm and CVLight in the same project" ON)
option(BUILD_UNIT_TESTS "Build the unit tests that need no GPU, requires gtest" OFF)
option(BUILD_DESKTOP "Build the window, requires rmlui, sdl3 and volk" OFF)
if (BUILD_UNIT_TESTS)
    enable_testing()
endif()

#these are loacal submodules, but repositories will be created for them
add_subdirectory(submodules/plutils)
add_subdirectory(submodules/app_utils)
add_subdirectory(submodules/rawdecode)
add_subdirectory(submodules/color)
add_subdirectory(submodules/model)
add_subdirectory(submodules/rawio)
add_subdirectory(submodules/core)
if (BUILD_DESKTOP)
    add_subdirectory(clients/desktop)
endif()

if (BUILD_WITH_SUBMODULES)
    add_subdirectory(submodules/napalm)
    add_subdirectory(submodules/CVLight)
endif()
add_subdirectory(submodules/plengine)

add_subdirectory(mosaic_train_data_gen)
