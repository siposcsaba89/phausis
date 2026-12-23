@echo off
rem usage: print_before_move_values.bat <empty work folder>
rem Run in a Visual Studio x64 prompt with clang-cl in PATH, after building reference_render in build\reference.
setlocal
if "%~1"=="" exit /b 1
set WORK=%~f1
set ROOT=%~dp0..\..\..
set OLD=%WORK%\old
set VCPKG_INSTALLED=E:\vcpkg\installed\x64-windows
mkdir "%OLD%"
git -C "%ROOT%\submodules\CVLight" archive -o "%WORK%\old.tar" 612adab include src
if errorlevel 1 exit /b 1
"%SystemRoot%\System32\tar.exe" -xf "%WORK%\old.tar" -C "%OLD%"
if errorlevel 1 exit /b 1
cd /d "%WORK%"
clang-cl /nologo /EHsc /O2 /Ob2 /DNDEBUG /MD -clang:-std=c++23 -w /DBOOST_ALL_DYN_LINK /DBOOST_ALL_NO_LIB ^
  /I"%OLD%\include" /I"%ROOT%\submodules\napalm" /I"%ROOT%\build\reference\gen" /I"%ROOT%\build\reference\submodules\CVLight" ^
  /I"%VCPKG_INSTALLED%\include" /I"%VCPKG_INSTALLED%\include\eigen3" /I"%VCPKG_INSTALLED%\include\opencv4" ^
  "%~dp0print_before_move_values.cpp" "%OLD%\src\raw.cpp" "%OLD%\src\utils.cpp" "%OLD%\src\color_temperature.cpp" ^
  "%OLD%\src\camera_look.cpp" "%OLD%\src\cv_light.cpp" ^
  "%ROOT%\build\reference\submodules\CVLight\napalm\gen\programs\convolv.cpp" ^
  "%ROOT%\build\reference\submodules\CVLight\napalm\gen\programs\linearize.cpp" ^
  /Fe:old_values.exe /link /LIBPATH:"%VCPKG_INSTALLED%\lib" "%ROOT%\build\reference\bin\Release\napalm.lib" "%ROOT%\build\reference\bin\Release\napalm_OpenCL.lib" ^
  OpenCL.lib opengl32.lib glew32.lib opencv_core4.lib boost_filesystem-vc145-mt-x64-1_92.lib
if errorlevel 1 exit /b 1
set PATH=%VCPKG_INSTALLED%\bin;%ROOT%\build\reference\bin\Release;%PATH%
"%WORK%\old_values.exe" "%~dp0before_move_values.h"
