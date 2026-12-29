set(VCPKG_TARGET_ARCHITECTURE arm64)
set(VCPKG_CRT_LINKAGE static)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
set(VCPKG_CMAKE_SYSTEM_NAME Android)
set(VCPKG_CMAKE_SYSTEM_VERSION 31)
set(VCPKG_MAKE_BUILD_TRIPLET "--host=aarch64-linux-android")
# scanning for modules takes the standard library of the computer that builds
set(VCPKG_CMAKE_CONFIGURE_OPTIONS -DANDROID_ABI=arm64-v8a -DCMAKE_CXX_SCAN_FOR_MODULES=OFF)
set(VCPKG_C_FLAGS "-fsigned-char")
set(VCPKG_CXX_FLAGS "-fsigned-char")
set(VCPKG_LINKER_FLAGS "-Wl,-z,max-page-size=16384")

# Meson refuses a folder with a drive letter as an absolute path when it builds for Android on Windows.
if(CMAKE_HOST_WIN32 AND DEFINED CURRENT_PACKAGES_DIR)
    string(REGEX REPLACE "^[A-Za-z]:" "" PACKAGE_FOLDER "${CURRENT_PACKAGES_DIR}")
    set(VCPKG_MESON_CONFIGURE_OPTIONS "--prefix=${PACKAGE_FOLDER}")
endif()
