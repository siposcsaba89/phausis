get_filename_component(folder "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}" ABSOLUTE)
set(EVERY_LINUX "^(ld-linux.*|lib(c|m|dl|rt|pthread|gcc_s|stdc\\+\\+))\\.so")
file(GLOB libraries "${folder}/lib/*.so*")
if (CMAKE_INSTALL_DO_STRIP)
    foreach(library ${libraries})
        if (NOT IS_SYMLINK "${library}")
            execute_process(COMMAND "${STRIP}" --strip-unneeded "${library}" COMMAND_ERROR_IS_FATAL ANY)
        endif()
    endforeach()
endif()

list(TRANSFORM PROGRAM_FILES PREPEND "${folder}/")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${PROGRAM_FILES}
    LIBRARIES ${libraries}
    RESOLVED_DEPENDENCIES_VAR used
    UNRESOLVED_DEPENDENCIES_VAR missing)
foreach(file ${used})
    get_filename_component(name "${file}" NAME)
    string(FIND "${file}" "${folder}/lib/" position)
    if (NOT position EQUAL 0 AND NOT name MATCHES "${EVERY_LINUX}")
        message(FATAL_ERROR "${file} is needed but not in the folder")
    endif()
endforeach()
if (missing)
    message(FATAL_ERROR "Not found: ${missing}")
endif()
