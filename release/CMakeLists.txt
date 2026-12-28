set(REPOSITORY ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(RAWDECODE ${REPOSITORY}/submodules/rawdecode/src)
set(PROGRAMS pixellight cli pixellight-mcp)

file(TO_CMAKE_PATH "$ENV{VCINSTALLDIR}" visual_c)
file(GLOB crt_folders "${visual_c}/Redist/MSVC/*/x64/Microsoft.VC*.CRT")
list(SORT crt_folders COMPARE NATURAL)
if (crt_folders)
    list(GET crt_folders -1 crt_folder)
endif()
set(PIXELLIGHT_MSVC_RUNTIME "${crt_folder}" CACHE PATH "Folder Microsoft.VC*.CRT in the redistributable folder of Visual Studio")

cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH compiler_folder)
find_program(LLVM_OBJDUMP llvm-objdump HINTS ${compiler_folder})

foreach(program ${PROGRAMS})
    install(TARGETS ${program} RUNTIME DESTINATION . COMPONENT release)
    list(APPEND PROGRAM_FILES "$<TARGET_FILE_NAME:${program}>")
endforeach()
install(DIRECTORY ${REPOSITORY}/clients/desktop/ui ${REPOSITORY}/clients/desktop/fonts ${REPOSITORY}/lenses ${REPOSITORY}/manual
    ${desktop_BINARY_DIR}/$<CONFIG>/licences DESTINATION . COMPONENT release)
install(DIRECTORY ${REPOSITORY}/profiles DESTINATION . COMPONENT release FILES_MATCHING PATTERN "*.json")
install(FILES ${REPOSITORY}/clients/desktop/CREDITS.md COPYRIGHT.txt connect-ai-programs.txt DESTINATION . COMPONENT release)
install(FILES
        libraw-source/README.txt
        ${RAWDECODE}/camera_matrices.cpp
        ${RAWDECODE}/camera_matrices.h
        ${RAWDECODE}/crx.cpp
        ${RAWDECODE}/crx.h
        ${RAWDECODE}/nikon_compressed.cpp
        ${RAWDECODE}/nikon_compressed.h
        ${RAWDECODE}/reader.h
    DESTINATION licences/libraw-source COMPONENT release)
install(FILES dng-sdk-licence.txt DESTINATION licences COMPONENT release OPTIONAL)
if (LINUX)
    set_target_properties(${PROGRAMS} PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
    install(CODE "
        set(PROGRAM_FILES \"${PROGRAM_FILES}\")
        set(LIBRARY_FOLDER \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/lib\")" COMPONENT release)
    install(SCRIPT finish_folder_linux.cmake COMPONENT release)
    return()
endif()
install(CODE "
    set(PROGRAM_FILES \"${PROGRAM_FILES}\")
    set(LIBRARY_FOLDER \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin\")
    set(MSVC_RUNTIME \"${PIXELLIGHT_MSVC_RUNTIME}\")
    set(LLVM_OBJDUMP \"${LLVM_OBJDUMP}\")" COMPONENT release)
install(SCRIPT finish_folder.cmake COMPONENT release)
