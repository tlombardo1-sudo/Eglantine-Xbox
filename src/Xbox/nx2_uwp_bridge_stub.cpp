// SPDX-License-Identifier: GPL-3.0-or-later
// Stub backend for the UWP shell: same interface as the core bridge, no emulator linked.
// It reports what it can see in the chosen folder, which tests file access from the sandbox.

#include "nx2_uwp_bridge.h"

#include <atomic>
#include <deque>
#include <filesystem>
#include <mutex>
#include <sstream>
#include <windows.h>

namespace Nx2Xbox {

namespace {
constexpr size_t kMaxLogLines = 5000;
std::mutex g_log_mutex;
std::deque<std::string> g_log_lines;
std::atomic<bool> g_is_running{false};
std::function<void(const std::string&)> g_log_callback;
} // namespace

void AppendLog(const std::string& category, const std::string& message) {
    const std::string line = "[" + category + "] " + message;
    OutputDebugStringA((line + "\n").c_str());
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

void InitializeHost(const std::filesystem::path& local_folder) {
    AppendLog("Shell", "Data root: " + local_folder.string());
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
    namespace fs = std::filesystem;
    if (g_is_running.exchange(true)) {
        AppendLog("NX2-Boot", "A session is already active.");
        return -1;
    }
    g_log_callback = std::move(log_callback);
    AppendLog("NX2-Boot", "Stub backend: emulator core is not linked in this build.");
    AppendLog("NX2-Boot", "Path: " + exefs_dir_path);

    std::error_code ec;
    const fs::path dir(exefs_dir_path);
    if (!fs::is_directory(dir, ec)) {
        AppendLog("NX2-Boot", "Cannot open as a directory via Win32 paths: " + ec.message());
        g_is_running.store(false);
        return 1;
    }
    for (const char* name : {"main", "main.npdm", "rtld", "sdk", "subsdk0"}) {
        const bool found = fs::exists(dir / name, ec);
        AppendLog("NX2-Boot", std::string(name) + (found ? ": found" : ": missing"));
    }
    AppendLog("NX2-Boot", "Done.");
    g_is_running.store(false);
    return 0;
}

void StopSession() {
    g_is_running.store(false);
}

} // namespace Nx2Xbox
