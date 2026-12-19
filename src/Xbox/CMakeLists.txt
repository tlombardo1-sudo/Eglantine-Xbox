# SPDX-License-Identifier: GPL-3.0-or-later
# Standalone UWP shell for Xbox Dev Mode. Not part of the main build: configure it on its own.
#
#   cmake -S src/Xbox -B build-xbox -G "Visual Studio 17 2022" -A x64 ^
#         -DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0.19041.0
#   cmake --build build-xbox --config Release
#   pwsh src/Xbox/package.ps1 -ExePath build-xbox/Release/EglantineXbox.exe -OutDir build-xbox/appx

cmake_minimum_required(VERSION 3.20)
project(EglantineXbox LANGUAGES CXX)

if (NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
    message(FATAL_ERROR "Configure with -DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0.19041.0")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: avoids a dependency on the Microsoft.VCLibs framework package when sideloading.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(EGLANTINE_XBOX_LINK_CORE "Link the emulator core (not yet buildable for UWP)" OFF)

if (EGLANTINE_XBOX_LINK_CORE)
    message(FATAL_ERROR "The emulator core does not build for UWP yet. See src/Xbox/README.md.")
endif()

add_executable(EglantineXbox WIN32
    App.cpp
    nx2_uwp_bridge.h
    nx2_uwp_bridge_stub.cpp
)

# C++/WinRT headers ship with the Windows SDK.
if (DEFINED CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION)
    set(_sdk_cppwinrt
        "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/Include/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/cppwinrt")
    if (EXISTS "${_sdk_cppwinrt}")
        target_include_directories(EglantineXbox SYSTEM PRIVATE "${_sdk_cppwinrt}")
    endif()
endif()

target_compile_definitions(EglantineXbox PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(EglantineXbox PRIVATE /EHsc /permissive- /utf-8 /W4)
target_link_libraries(EglantineXbox PRIVATE WindowsApp)
