cmake_minimum_required(VERSION 3.0)

if(NOT OpenCV_FOUND)
    find_package(OpenCV REQUIRED)
endif()
if(NOT TARGET ::CVLight)
    find_package(CVLight)
endif()
add_executable(mosaic_train_data_gen mosaic_train_data_gen.cpp)
target_link_libraries(mosaic_train_data_gen
    ${OpenCV_LIBRARIES}
    ::CVLight
    ::plutils
)


install(TARGETS mosaic_train_data_gen DESTINATION bin)