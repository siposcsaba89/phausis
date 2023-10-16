cmake_minimum_required(VERSION 3.20)

if (CMAKE_VERSION VERSION_GREATER 3.12.0)
  cmake_policy(SET CMP0074 NEW)
endif()
project(PixelLight)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED TRUE)

#Empty mapping for qt autorcc, bug in cmake, see https://gitlab.kitware.com/cmake/cmake/issues/18134
set(CMAKE_MAP_IMPORTED_CONFIG_MINSIZEREL RelWithDebInfo Release "")
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO RelWithDebInfo Release "")

option(BUILD_WITH_SUBMODULES "Build napalm and CVLight in the same project" ON)

#these are loacal submodules, but repositories will be created for them
add_subdirectory(submodules/plutils)
add_subdirectory(submodules/app_utils)

if (BUILD_WITH_SUBMODULES)
    add_subdirectory(submodules/napalm)
    add_subdirectory(submodules/CVLight)
endif()
add_subdirectory(submodules/plengine)

add_subdirectory(mosaic_train_data_gen)
#add_subdirectory(PixelLight)
