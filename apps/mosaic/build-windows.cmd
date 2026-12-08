@echo off
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0" || exit /b 1

set "MOSAIC_PRESET=windows-x64"
if not "%~2"=="" goto usage
if /i "%~1"=="debug" set "MOSAIC_PRESET=windows-x64-debug"
if /i "%~1"=="release" set "MOSAIC_PRESET=windows-x64-release"
if not "%~1"=="" if "%MOSAIC_PRESET%"=="windows-x64" goto usage

set "VS_ROOT=%VSINSTALLDIR%"
if exist "%VS_ROOT%\VC\Auxiliary\Build\vcvars64.bat" goto found_vs
set "VS_ROOT="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_ROOT=%%I"
)
if not exist "%VS_ROOT%\VC\Auxiliary\Build\vcvars64.bat" (
    >&2 echo Install Visual Studio or Build Tools with the Desktop development with C++ workload.
    goto failed
)

:found_vs
set "MOSAIC_VCPKG_ROOT=%VCPKG_ROOT%"
if not defined MOSAIC_VCPKG_ROOT set "MOSAIC_VCPKG_ROOT=%VS_ROOT%\VC\vcpkg"
if not exist "%MOSAIC_VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" goto missing_vcpkg
if not exist "%MOSAIC_VCPKG_ROOT%\vcpkg.exe" goto missing_vcpkg
for %%I in ("%MOSAIC_VCPKG_ROOT%") do set "MOSAIC_VCPKG_ROOT=%%~fI"

call "%VS_ROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 goto failed
set "VCPKG_ROOT=%MOSAIC_VCPKG_ROOT%"

set "VS_CMAKE=%VS_ROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake"
where cmake.exe >nul 2>&1
if errorlevel 1 set "PATH=%VS_CMAKE%\CMake\bin;%PATH%"
where ninja.exe >nul 2>&1
if errorlevel 1 set "PATH=%VS_CMAKE%\Ninja;%PATH%"
where cmake.exe >nul 2>&1
if errorlevel 1 (
    >&2 echo CMake 3.23 or newer is required. Install the C++ CMake tools in Visual Studio or add CMake to PATH.
    goto failed
)
where ninja.exe >nul 2>&1
if errorlevel 1 (
    >&2 echo Ninja is required. Install the C++ CMake tools in Visual Studio or add Ninja to PATH.
    goto failed
)

cmake --preset "%MOSAIC_PRESET%" || goto failed
cmake --build build/%MOSAIC_PRESET% || goto failed
cmake --install build/%MOSAIC_PRESET% --prefix out/%MOSAIC_PRESET% || goto failed
echo Built "%CD%\out\%MOSAIC_PRESET%\mosaic.exe"
popd
exit /b 0

:missing_vcpkg
>&2 echo Set VCPKG_ROOT to a vcpkg checkout after running bootstrap-vcpkg.bat.
:failed
popd
exit /b 1

:usage
>&2 echo Usage: build-windows.cmd [debug^|release]
popd
exit /b 2
