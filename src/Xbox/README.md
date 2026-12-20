# Eglantine Xbox UWP shell

A real UWP app (C++/WinRT, UI built in code) for Xbox Dev Mode. It does not link the emulator core yet:
the stub backend (`nx2_uwp_bridge_stub.cpp`) only reports which ExeFS files it can see in the chosen folder.

## Build

    cmake -S src/Xbox -B build-xbox -G "Visual Studio 17 2022" -A x64 "-DCMAKE_SYSTEM_NAME=WindowsStore" "-DCMAKE_SYSTEM_VERSION=10.0.22621.0"
    cmake --build build-xbox --config Release
    pwsh src/Xbox/package.ps1 -ExePath build-xbox/Release/EglantineXbox.exe -OutDir build-xbox/appx

CI does the same in `.github/workflows/xbox-uwp-shell.yml`. Upload the `.appx` in the Xbox Device Portal
(My games & apps > Add); install the `.cer` first if asked.

## Open questions

- Does Win32 path access to a folder picked with `FolderPicker` work on Xbox? The stub logs this when you press Boot.
- `broadFileSystemAccess` is a restricted capability and may be refused on Xbox; remove it from `Package.appxmanifest` if install fails.
- The emulator core is not buildable for UWP yet (`-DEGLANTINE_XBOX_LINK_CORE=ON` stops with an error). Next step is a static core library
  built with `WindowsStore` and a UWP-safe replacement for the SDL3 frontend.

`MainPage.xaml` and `Nx2_uwp_bridge.cpp` are the earlier desktop-oriented versions and are not part of this build.
