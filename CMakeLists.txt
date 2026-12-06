cmake_minimum_required(VERSION 3.16)
project(ECHO VERSION 1.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(ECHO_SOURCES
    src/main.cpp
    src/core/json.cpp
    src/core/ducker.cpp
    src/core/audio_engine.cpp
    src/core/selftest.cpp
    src/ui/d2d_renderer.cpp
    src/ui/themed_dialogs.cpp
    src/ui/mic_pill.cpp
    src/ui/main_window.cpp
)

if(MSVC)
    list(APPEND ECHO_SOURCES res/app.rc)
else()
    list(APPEND ECHO_SOURCES res/icon.rc)
endif()

add_executable(ECHO WIN32 ${ECHO_SOURCES})
target_compile_definitions(ECHO PRIVATE UNICODE _UNICODE)

if(MSVC)
    target_compile_options(ECHO PRIVATE /W3 /O2 /utf-8 /EHsc)
    set_property(TARGET ECHO PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_link_options(ECHO PRIVATE /MANIFEST:NO)
else()
    target_compile_options(ECHO PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -municode)
    target_link_options(ECHO PRIVATE -municode -mwindows -static -s)
endif()

target_link_libraries(ECHO PRIVATE
    d2d1 dwrite dwmapi windowscodecs ole32 oleaut32 shell32 shlwapi uuid user32 gdi32 advapi32 propsys
)
