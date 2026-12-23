cmake_minimum_required(VERSION 3.20)

if(NOT OpenCV_FOUND)
    find_package(OpenCV REQUIRED)
endif()
if(NOT TARGET ::CVLight)
    find_package(CVLight)
endif()
if(NOT TARGET ::rawio)
    find_package(rawio REQUIRED)
endif()
add_executable(mosaic_train_data_gen mosaic_train_data_gen.cpp)
target_link_libraries(mosaic_train_data_gen
    ${OpenCV_LIBRARIES}
    ::CVLight
    ::plutils
    ::rawio
)

set_target_properties(mosaic_train_data_gen PROPERTIES DEBUG_POSTFIX _d)
set_target_properties(mosaic_train_data_gen PROPERTIES RELWITHDEBINFO_POSTFIX _rd)

install(TARGETS mosaic_train_data_gen DESTINATION bin)

if (NOT CVLIGHT_DATA_COLLECTION)
    message(STATUS "mosaic_train_data_gen: configure with -DCVLIGHT_DATA_COLLECTION=ON for it to collect training data (CVLight and the tool must agree on DATA_COLLECTION_ENABLED)")
endif()
