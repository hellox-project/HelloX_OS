@echo off
rem Build mkmedia on Windows.
rem Auto-detects the installed Visual Studio (with the C++ toolset) and uses a
rem Windows-only build directory (build-win), so a build/ copied from Linux
rem does not collide.
setlocal EnableExtensions
cd /d "%~dp0.."

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"

set "GEN="
set "VMAJ="
if exist "%VSWHERE%" (
  for /f "usebackq delims=." %%v in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion 2^>nul`) do set "VMAJ=%%v"
)

if "%VMAJ%"=="17" set "GEN=Visual Studio 17 2022"
if "%VMAJ%"=="16" set "GEN=Visual Studio 16 2019"
if "%VMAJ%"=="15" set "GEN=Visual Studio 15 2017"

if not defined GEN (
  echo.
  echo [ERROR] No Visual Studio with the C++ toolset was found.
  echo   - Install "Visual Studio Build Tools 2022" with the
  echo     "Desktop development with C++" workload, or full Visual Studio.
  echo   - Or build with MinGW:
  echo       cmake -S . -B build-win -G "MinGW Makefiles"
  echo       cmake --build build-win -j
  echo.
  echo Run vswhere for details:
  echo   "%VSWHERE%" -all -products * -format json
  exit /b 1
)

echo Using CMake generator: %GEN%
cmake -S . -B build-win -G "%GEN%" -A Win32
if errorlevel 1 exit /b 1
cmake --build build-win --config Release
if errorlevel 1 exit /b 1
echo Built: %CD%\build-win\Release\mkmedia.exe
