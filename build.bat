@echo off
setlocal EnableExtensions
cd /d "%~dp0"

if not exist build mkdir build
if not exist assets mkdir assets
if not exist shots mkdir shots

set "CXX=g++"
set "RC=windres"
set "CXXFLAGS=-std=c++20 -O2 -Wall -Wextra -Wno-unused-parameter -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -finput-charset=UTF-8"
set "LDFLAGS=-municode -mwindows -static -static-libgcc -static-libstdc++"
set "LIBS=-lgdiplus -luser32 -lgdi32 -lshell32 -lcomdlg32 -lole32 -luuid -ladvapi32 -lshlwapi -ldwmapi"

echo [1/5] Building icon generator...
%CXX% -std=c++17 -O2 -static -static-libgcc -static-libstdc++ tools\make_icon.cpp -o build\make_icon.exe -lgdiplus -lgdi32 -luser32
if errorlevel 1 goto :fail

echo [2/5] Generating assets\icon.ico...
build\make_icon.exe assets\icon.ico
if errorlevel 1 goto :fail

echo [3/5] Compiling resources...
%RC% -c 65001 -i resources\app.rc -o build\app_res.o --include-dir .
if errorlevel 1 goto :fail

echo [4/5] Compiling and linking gta5Loader.exe...
%CXX% %CXXFLAGS% src\main.cpp src\ui_core.cpp src\ui_pages.cpp src\detect.cpp src\config.cpp build\app_res.o -o build\gta5Loader.exe %LDFLAGS% %LIBS%
if errorlevel 1 goto :fail

echo [5/5] Copying deliverable...
copy /Y build\gta5Loader.exe gta5Loader.exe >nul
if errorlevel 1 goto :fail

echo [+] Build complete: build\gta5Loader.exe and gta5Loader.exe
endlocal
exit /b 0

:fail
echo [!] Build failed.
endlocal
exit /b 1
