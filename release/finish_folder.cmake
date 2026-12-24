if (NOT EXISTS "${MSVC_RUNTIME}/vcruntime140.dll")
    message(FATAL_ERROR "PIXELLIGHT_MSVC_RUNTIME is \"${MSVC_RUNTIME}\", which has no Visual C++ runtime")
endif()
if (LLVM_OBJDUMP)
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${LLVM_OBJDUMP}")
endif()

get_filename_component(folder "${CMAKE_INSTALL_PREFIX}" ABSOLUTE)
list(TRANSFORM PROGRAM_FILES PREPEND "${folder}/")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${PROGRAM_FILES}
    DIRECTORIES "${LIBRARY_FOLDER}"
    RESOLVED_DEPENDENCIES_VAR found
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-")
file(TO_CMAKE_PATH "$ENV{SystemRoot}" windows_folder)
string(TOLOWER "${windows_folder}/" windows_folder)
foreach(file ${found})
    file(TO_CMAKE_PATH "${file}" file)
    get_filename_component(name "${file}" NAME)
    string(TOLOWER "${file}" lower_file)
    string(FIND "${lower_file}" "${windows_folder}" place)
    # Checked first, because Windows may have a library of the same name that another computer doesn't have.
    if (EXISTS "${LIBRARY_FOLDER}/${name}")
        file(INSTALL "${LIBRARY_FOLDER}/${name}" DESTINATION "${folder}")
    elseif (EXISTS "${MSVC_RUNTIME}/${name}")
        file(INSTALL "${MSVC_RUNTIME}/${name}" DESTINATION "${folder}")
    elseif (NOT place EQUAL 0)
        message(FATAL_ERROR "${file} is from neither vcpkg, Visual C++ nor Windows")
    endif()
endforeach()

file(WRITE "${folder}/installed-files.txt" "")
file(GLOB_RECURSE files RELATIVE "${folder}" "${folder}/*")
list(JOIN files "\n" text)
file(WRITE "${folder}/installed-files.txt" "${text}\n")
