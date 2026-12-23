add_executable(reference_render ${CMAKE_CURRENT_LIST_DIR}/reference_render.cpp)
target_link_libraries(reference_render PRIVATE ::plengine ::CVLight ::rawio)
