find_package(OpenCV REQUIRED)
add_executable(render_check ${CMAKE_CURRENT_LIST_DIR}/render_check.cpp)
target_link_libraries(render_check PRIVATE ::plengine ::CVLight ::rawio ${OpenCV_LIBRARIES})
