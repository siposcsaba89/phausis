set(REPOSITORY ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(RAWDECODE ${REPOSITORY}/submodules/rawdecode/src)
set(PROGRAMS phausis cli phausis-mcp)

file(TO_CMAKE_PATH "$ENV{VCINSTALLDIR}" visual_c)
set(architecture x64)
if (VCPKG_TARGET_TRIPLET MATCHES "^arm64")
    set(architecture arm64)
endif()
file(GLOB crt_folders "${visual_c}/Redist/MSVC/*/${architecture}/Microsoft.VC*.CRT")
list(SORT crt_folders COMPARE NATURAL)
if (crt_folders)
    list(GET crt_folders -1 crt_folder)
endif()
set(PHAUSIS_MSVC_RUNTIME "${crt_folder}" CACHE PATH "Folder Microsoft.VC*.CRT in the redistributable folder of Visual Studio")

cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH compiler_folder)
find_program(LLVM_OBJDUMP llvm-objdump HINTS ${compiler_folder})

if (LINUX)
    set(COLLECT_LIBRARIES RUNTIME_DEPENDENCY_SET phausis_libraries)
endif()
foreach(program ${PROGRAMS})
    install(TARGETS ${program} ${COLLECT_LIBRARIES} RUNTIME DESTINATION . COMPONENT release)
    list(APPEND PROGRAM_FILES "$<TARGET_FILE_NAME:${program}>")
endforeach()
install(DIRECTORY ${REPOSITORY}/clients/desktop/ui ${REPOSITORY}/clients/desktop/fonts ${REPOSITORY}/lenses ${REPOSITORY}/manual
    ${desktop_BINARY_DIR}/$<CONFIG>/licences DESTINATION . COMPONENT release)
install(DIRECTORY ${REPOSITORY}/profiles DESTINATION . COMPONENT release FILES_MATCHING PATTERN "*.json")
install(FILES ${REPOSITORY}/clients/desktop/CREDITS.md COPYRIGHT.txt LICENCE.txt LICENCE.hu.txt connect-ai-programs.txt DESTINATION . COMPONENT release)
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
    string(REGEX REPLACE "([][+.*?()^$|\\\\])" "\\\\\\1" installed "${VCPKG_INSTALLED_DIR}")
    install(RUNTIME_DEPENDENCY_SET phausis_libraries
        POST_INCLUDE_REGEXES "^${installed}/"
        POST_EXCLUDE_REGEXES "."
        LIBRARY DESTINATION lib COMPONENT release)
    install(CODE "
        set(PROGRAM_FILES \"${PROGRAM_FILES}\")
        set(STRIP \"${CMAKE_STRIP}\")" COMPONENT release)
    install(SCRIPT finish_folder_linux.cmake COMPONENT release)
    install(PROGRAMS linux/uninstall.sh DESTINATION . COMPONENT release)
    install(FILES ${REPOSITORY}/clients/desktop/icon/phausis.svg DESTINATION . COMPONENT release)
    install(DIRECTORY ${REPOSITORY}/clients/desktop/icon/linux/ DESTINATION icons COMPONENT release)
    set(CPACK_GENERATOR STGZ)
    set(CPACK_PACKAGE_NAME Phausis)
    set(CPACK_PACKAGE_VENDOR "${PHAUSIS_PUBLISHER}")
    set(CPACK_PACKAGE_VERSION ${PHAUSIS_VERSION})
    set(CPACK_PACKAGE_FILE_NAME Phausis-${PHAUSIS_VERSION}-linux-x64)
    set(CPACK_STGZ_HEADER_FILE ${CMAKE_CURRENT_SOURCE_DIR}/linux/install.sh.in)
    set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};Phausis;release;/")
    set(CPACK_STRIP_FILES TRUE)
    include(CPack)
    return()
endif()
install(CODE "
    set(PROGRAM_FILES \"${PROGRAM_FILES}\")
    set(LIBRARY_FOLDER \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin\")
    set(MSVC_RUNTIME \"${PHAUSIS_MSVC_RUNTIME}\")
    set(LLVM_OBJDUMP \"${LLVM_OBJDUMP}\")" COMPONENT release)
install(SCRIPT finish_folder.cmake COMPONENT release)
