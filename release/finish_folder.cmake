if (NOT EXISTS "${MSVC_RUNTIME}/vcruntime140.dll")
    message(FATAL_ERROR "PIXELLIGHT_MSVC_RUNTIME is \"${MSVC_RUNTIME}\", which has no Visual C++ runtime")
endif()

list(TRANSFORM PROGRAM_FILES PREPEND "${CMAKE_INSTALL_PREFIX}/")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${PROGRAM_FILES}
    DIRECTORIES "${LIBRARY_FOLDER}"
    RESOLVED_DEPENDENCIES_VAR found
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-")
file(TO_CMAKE_PATH "$ENV{SystemRoot}" windows_folder)
string(TOLOWER "${windows_folder}/" windows_folder)
foreach(file ${found})
    get_filename_component(name "${file}" NAME)
    string(TOLOWER "${file}" lower_file)
    string(FIND "${lower_file}" "${windows_folder}" place)
    # Windows may have a library of the same name, which another computer may not have.
    if (EXISTS "${LIBRARY_FOLDER}/${name}")
        set(file "${LIBRARY_FOLDER}/${name}")
    elseif (EXISTS "${MSVC_RUNTIME}/${name}")
        set(file "${MSVC_RUNTIME}/${name}")
    elseif (place EQUAL 0)
        continue()
    endif()
    file(INSTALL "${file}" DESTINATION "${CMAKE_INSTALL_PREFIX}")
endforeach()

set(list_file "${CMAKE_INSTALL_PREFIX}/installed-files.txt")
file(WRITE "${list_file}" "")
file(GLOB_RECURSE files RELATIVE "${CMAKE_INSTALL_PREFIX}" "${CMAKE_INSTALL_PREFIX}/*")
list(JOIN files "\n" text)
file(WRITE "${list_file}" "${text}\n")
