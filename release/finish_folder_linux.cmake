get_filename_component(folder "${CMAKE_INSTALL_PREFIX}" ABSOLUTE)
list(TRANSFORM PROGRAM_FILES PREPEND "${folder}/")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${PROGRAM_FILES}
    DIRECTORIES "${LIBRARY_FOLDER}"
    RESOLVED_DEPENDENCIES_VAR found)
file(REAL_PATH "${LIBRARY_FOLDER}" library_folder)
foreach(file ${found})
    get_filename_component(name "${file}" NAME)
    if (EXISTS "${library_folder}/${name}")
        file(INSTALL "${library_folder}/${name}" DESTINATION "${folder}/lib" FOLLOW_SYMLINK_CHAIN)
    elseif (NOT name MATCHES "^(ld-linux.*|lib(c|m|dl|rt|pthread|gcc_s|stdc\\+\\+))\\.so")
        message(FATAL_ERROR "${file} is from neither vcpkg nor the C++ runtime that every Linux has")
    endif()
endforeach()
