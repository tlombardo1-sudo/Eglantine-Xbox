// SPDX-License-Identifier: GPL-3.0-or-later
// Satisfies desktop-only Win32 imports referenced by prebuilt libraries (OpenSSL, FFmpeg).
// They sit on paths a UWP app never takes: service detection, fatal-error message boxes and the
// DXVA2 desktop window. The stubs report "nothing available".

namespace {

void* StubGetProcessWindowStation() {
    return nullptr;
}

int StubGetUserObjectInformationW(void*, int, void*, unsigned long, unsigned long*) {
    return 0;
}

int StubMessageBoxW(void*, const wchar_t*, const wchar_t*, unsigned int) {
    return 0;
}

void* StubGetDesktopWindow() {
    return nullptr;
}

} // namespace

extern "C" {
void* (*__imp_GetProcessWindowStation)() = &StubGetProcessWindowStation;
int (*__imp_GetUserObjectInformationW)(void*, int, void*, unsigned long,
                                       unsigned long*) = &StubGetUserObjectInformationW;
int (*__imp_MessageBoxW)(void*, const wchar_t*, const wchar_t*, unsigned int) = &StubMessageBoxW;
void* (*__imp_GetDesktopWindow)() = &StubGetDesktopWindow;
}
