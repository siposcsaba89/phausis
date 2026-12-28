add_executable(reference_render ${CMAKE_CURRENT_LIST_DIR}/reference_render.cpp)
target_include_directories(reference_render PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../submodules/render/src)
target_link_libraries(reference_render PRIVATE ::render ::CVLight ::rawio ::core)
