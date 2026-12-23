find_package(OpenCV REQUIRED)
add_executable(render_check ${CMAKE_CURRENT_LIST_DIR}/render_check.cpp)
target_include_directories(render_check PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../submodules/render/src)
target_link_libraries(render_check PRIVATE ::render ::CVLight ::rawio ${OpenCV_LIBRARIES})
