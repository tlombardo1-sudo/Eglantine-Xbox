// SPDX-License-Identifier: GPL-3.0-or-later
// Core-backed implementation of the Nx2Xbox bridge: boots a loose ExeFS headless (null renderer),
// following the startup sequence of yuzu_cmd.

#include "nx2_uwp_bridge.h"

#include <atomic>
#include <cstdio>
#include <chrono>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>
#include <windows.h>

#include "common/fs/path_util.h"
#include "common/logging.h"
#include "common/settings.h"
#include "core/core.h"
#include "core/cpu_manager.h"
#include "core/file_sys/registered_cache.h"
#include "core/file_sys/vfs/vfs_real.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/graphics_context.h"
#include "core/hle/service/am/am_types.h"
#include "core/hle/service/am/applet_manager.h"
#include "core/hle/service/filesystem/filesystem.h"
#include "video_core/gpu.h"

namespace Nx2Xbox {

namespace {

constexpr size_t kMaxLogLines = 5000;
std::mutex g_log_mutex;
std::deque<std::string> g_log_lines;
std::atomic<bool> g_is_running{false};
std::function<void(const std::string&)> g_log_callback;

class HeadlessWindow final : public Core::Frontend::EmuWindow {
public:
    HeadlessWindow() {
        UpdateCurrentFramebufferLayout(1280, 720);
    }

    std::unique_ptr<Core::Frontend::GraphicsContext> CreateSharedContext() const override {
        return std::make_unique<Core::Frontend::GraphicsContext>();
    }

    bool IsShown() const override {
        return true;
    }
};

std::filesystem::path g_shell_log_path;

} // namespace

void AppendLog(const std::string& category, const std::string& message) {
    const std::string line = "[" + category + "] " + message;
    OutputDebugStringA((line + "\n").c_str());
    if (!g_shell_log_path.empty()) {
        // Synchronous copy, so the text survives a hard crash.
        if (FILE* f = _wfopen(g_shell_log_path.c_str(), L"a")) {
            fprintf(f, "%s\n", line.c_str());
            fclose(f);
        }
    }
    {
        std::lock_guard lock(g_log_mutex);
        if (g_log_lines.size() >= kMaxLogLines) {
            g_log_lines.pop_front();
        }
        g_log_lines.push_back(line);
    }
    if (g_log_callback) {
        g_log_callback(line + "\n");
    }
}

std::string GetLogBuffer() {
    std::lock_guard lock(g_log_mutex);
    std::ostringstream oss;
    for (const auto& line : g_log_lines) {
        oss << line << '\n';
    }
    return oss.str();
}

void ClearLogBuffer() {
    std::lock_guard lock(g_log_mutex);
    g_log_lines.clear();
}

bool IsRunning() {
    return g_is_running.load();
}

std::filesystem::path g_crash_path;

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
    // Synchronous, minimal: the async core log may never flush on a hard crash.
    if (FILE* f = _wfopen(g_crash_path.c_str(), L"a")) {
        const auto* rec = info->ExceptionRecord;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        fprintf(f, "Unhandled exception code=0x%08lX address=%p base=%p offset=0x%llX\n",
                rec->ExceptionCode, rec->ExceptionAddress, reinterpret_cast<void*>(base),
                static_cast<unsigned long long>(
                    reinterpret_cast<uintptr_t>(rec->ExceptionAddress) - base));
        if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2) {
            fprintf(f, "  %s address 0x%llX\n", rec->ExceptionInformation[0] ? "write" : "read",
                    static_cast<unsigned long long>(rec->ExceptionInformation[1]));
        }
        fclose(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

void ProbeMemory() {
    MEMORYSTATUSEX ms{sizeof(ms)};
    if (GlobalMemoryStatusEx(&ms)) {
        AppendLog("Mem", "Physical " + std::to_string(ms.ullTotalPhys >> 20) + " MiB total, " +
                             std::to_string(ms.ullAvailPhys >> 20) + " MiB free; commit limit " +
                             std::to_string(ms.ullTotalPageFile >> 20) + " MiB, " +
                             std::to_string(ms.ullAvailPageFile >> 20) + " MiB free");
    }
    for (const size_t mib : {256, 512, 1024, 2048, 3072, 4096, 8192, 12288}) {
        void* p = VirtualAlloc(nullptr, mib << 20, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        const DWORD err = p ? 0 : GetLastError();
        AppendLog("Mem", "Commit " + std::to_string(mib) + " MiB: " +
                             (p ? std::string{"ok"} : "failed, error " + std::to_string(err)));
        if (!p) {
            break;
        }
        VirtualFree(p, 0, MEM_RELEASE);
    }
    for (const size_t gib : {16, 64, 256}) {
        void* p = VirtualAlloc(nullptr, gib << 30, MEM_RESERVE, PAGE_NOACCESS);
        AppendLog("Mem", "Reserve " + std::to_string(gib) + " GiB: " +
                             (p ? std::string{"ok"} : "failed, error " + std::to_string(GetLastError())));
        if (p) {
            VirtualFree(p, 0, MEM_RELEASE);
        }
    }
    void* m = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 1u << 28, nullptr);
    AppendLog("Mem", std::string{"CreateFileMapping 256 MiB: "} +
                         (m ? "ok" : "failed, error " + std::to_string(GetLastError())));
    if (m) {
        CloseHandle(m);
    }
}

// Flushes the core log (this ends core logging) and copies its last lines to the on-screen log.
void DumpCoreLogTail() {
    try {
        Common::Log::Stop();
        const auto path = Common::FS::GetEdenPath(Common::FS::EdenPath::LogDir) / "eden_log.txt";
        AppendLog("Core-Log", "File: " + path.string());
        std::error_code size_ec;
        const auto size = std::filesystem::file_size(path, size_ec);
        AppendLog("Core-Log", size_ec ? "Size unknown: " + size_ec.message()
                                      : "Size " + std::to_string(size) + " bytes");
        std::ifstream in(path);
        std::deque<std::string> tail;
        for (std::string l; std::getline(in, l);) {
            tail.push_back(l);
            if (tail.size() > 40) {
                tail.pop_front();
            }
        }
        for (const auto& l : tail) {
            AppendLog("Core-Log", l);
        }
    } catch (const std::exception& ex) {
        AppendLog("Core-Log", std::string{"Could not read core log: "} + ex.what());
    }
}

void InitializeHost(const std::filesystem::path& local_folder) {
    // Must run before anything asks for a data path.
    Common::FS::SetUwpDataRoot(local_folder);
    g_crash_path = local_folder / L"crash.txt";
    g_shell_log_path = local_folder / L"shell_log.txt";
    SetUnhandledExceptionFilter(CrashFilter);
    ProbeMemory();
    {
        // The core creates this one level at a time, which fails when the parent is missing.
        std::error_code ec;
        const auto log_dir = Common::FS::GetEdenPath(Common::FS::EdenPath::LogDir);
        std::filesystem::create_directories(log_dir, ec);
        AppendLog("Shell", "Log dir " + log_dir.string() + (ec ? " failed: " + ec.message() : " ready"));
    }
    try {
        Common::Log::Initialize();
        Common::Log::Start();
    } catch (const std::exception& ex) {
        AppendLog("Shell", std::string{"Core logging unavailable: "} + ex.what());
    }
    AppendLog("Shell", "Data root: " + local_folder.string());
}

std::string ResolveLooseExeFs(const std::string& folder_or_file_path) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path input(folder_or_file_path);
    if (fs::is_directory(input, ec) && fs::exists(input / "main", ec)) {
        return (input / "main").string();
    }
    return folder_or_file_path;
}

int RunLooseExeFsHeadless(const std::string& exefs_dir_path,
                          std::function<void(const std::string&)> log_callback) {
    if (g_is_running.exchange(true)) {
        AppendLog("NX2-Boot", "A session is already active.");
        return -1;
    }
    g_log_callback = std::move(log_callback);
    AppendLog("NX2-Boot", "Eglantine NX2 boot (core backend, null renderer, no audio/input)");

    const std::string boot_binary = ResolveLooseExeFs(exefs_dir_path);
    AppendLog("NX2-Boot", "Target: " + boot_binary);

    int status = 0;
    try {
        Settings::values.renderer_backend.SetValue(Settings::RendererBackend::Null);

        auto system = std::make_unique<Core::System>();
        system->Initialize();
        system->ApplySettings();
        system->SetContentProvider(std::make_unique<FileSys::ContentProviderUnion>());
        system->SetFilesystem(std::make_shared<FileSys::RealVfsFilesystem>());
        system->GetFileSystemController().CreateFactories(*system->GetFilesystem());
        system->GetUserChannel().clear();

        HeadlessWindow window;
        Service::AM::FrontendAppletParameters params{
            .applet_id = Service::AM::AppletId::Application,
        };
        {
            // Report what a Win32 lookup sees, to tell loader problems from a missing folder.
            namespace fs = std::filesystem;
            std::error_code ec;
            const fs::path parent = fs::path(boot_binary).parent_path().parent_path();
            for (const char* name : {"romfs", "exefs"}) {
                const bool is_dir = fs::is_directory(parent / name, ec);
                AppendLog("NX2-Boot", std::string{name} + " next to the ExeFS: " +
                                          (is_dir ? "found" : "not found") + " (" +
                                          (parent / name).string() + ")");
            }
        }
        AppendLog("NX2-Boot", "Calling Core::System::Load");
        const auto result = system->Load(window, boot_binary, params);
        if (result != Core::SystemResultStatus::Success) {
            status = static_cast<int>(result);
            AppendLog("NX2-Boot", "Load failed, status " + std::to_string(status));
        } else {
            AppendLog("NX2-Boot", "Load succeeded, starting guest");
            system->GPU().Start();
            system->GetCpuManager().OnGpuReady();
            system->RegisterExitCallback([] {
                AppendLog("NX2-Boot", "Guest requested exit");
                g_is_running.store(false);
            });
            system->Run();
            while (g_is_running.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            AppendLog("NX2-Boot", "Stopping");
            DumpCoreLogTail();
            system->Pause();
        }
        system->ShutdownMainProcess();
    } catch (const std::exception& ex) {
        AppendLog("NX2-Exception", ex.what());
        status = -2;
    }

    g_is_running.store(false);
    AppendLog("NX2-Boot", "Session ended");
    return status;
}

void StopSession() {
    g_is_running.store(false);
}

} // namespace Nx2Xbox

#define VMA_IMPLEMENTATION
#include "video_core/vulkan_common/vma.h"
