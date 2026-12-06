@echo off
rem ==========================================================================
rem  ECHO - single command build (MSVC cl.exe or MinGW-w64 g++)
rem    build.bat            -> Release build into build\ECHO.exe
rem    build.bat test       -> build + run --selftest
rem ==========================================================================
setlocal EnableDelayedExpansion
cd /d "%~dp0"
if not exist build mkdir build

set SOURCES=src\main.cpp src\core\json.cpp src\core\ducker.cpp src\core\audio_engine.cpp src\core\selftest.cpp src\ui\d2d_renderer.cpp src\ui\themed_dialogs.cpp src\ui\mic_pill.cpp src\ui\main_window.cpp
set LIBS_BASE=d2d1 dwrite dwmapi windowscodecs ole32 oleaut32 shell32 shlwapi uuid user32 gdi32 advapi32 propsys

where cl >nul 2>nul
if %errorlevel%==0 goto :msvc
where g++ >nul 2>nul
if %errorlevel%==0 goto :mingw
echo [ECHO] Neither cl.exe nor g++ found. Open Developer Command Prompt or add MinGW-w64 to PATH.
exit /b 1

:msvc
echo [ECHO] Building with MSVC...
set MSLIBS=
for %%L in (%LIBS_BASE%) do set MSLIBS=!MSLIBS! %%L.lib
rc /nologo /fo build\app.res res\app.rc || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /W3 /DUNICODE /D_UNICODE /Fobuild\ /Fe:build\ECHO.exe %SOURCES% build\app.res /link /SUBSYSTEM:WINDOWS /MANIFEST:NO %MSLIBS% || exit /b 1
goto :done

:mingw
echo [ECHO] Building with MinGW-w64 g++...
set GLIBS=
for %%L in (%LIBS_BASE%) do set GLIBS=!GLIBS! -l%%L
windres -i res\icon.rc -o build\icon_res.o -O coff || exit /b 1
g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -municode -mwindows -DUNICODE -D_UNICODE -static -s -o build\ECHO.exe %SOURCES% build\icon_res.o %GLIBS% || exit /b 1
goto :done

:done
for %%F in (build\ECHO.exe) do echo [ECHO] Success: build\ECHO.exe (%%~zF bytes)
if /i "%~1"=="test" (
    echo [ECHO] Running self-test...
    start "" /wait build\ECHO.exe --selftest build
    set RC=!errorlevel!
    type build\selftest_report.txt
    exit /b !RC!
)
exit /b 0
