find_package(nlohmann_json CONFIG REQUIRED)
add_executable(look_fit_check ${CMAKE_CURRENT_LIST_DIR}/look_fit_check.cpp)
target_include_directories(look_fit_check PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../submodules/lookfit/src)
target_link_libraries(look_fit_check PRIVATE ::lookfit ::rawio ::core nlohmann_json::nlohmann_json)
set_target_properties(look_fit_check PROPERTIES FOLDER tools)

add_executable(look_survey_check ${CMAKE_CURRENT_LIST_DIR}/look_survey_check.cpp)
target_link_libraries(look_survey_check PRIVATE ::lookfit ::rawio ::core)
set_target_properties(look_survey_check PROPERTIES FOLDER tools)
