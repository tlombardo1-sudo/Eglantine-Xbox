// SPDX-License-Identifier: GPL-3.0-or-later
// Link-only experiment: references enough of the core that the linker must resolve its Win32
// imports against the UWP-allowed set (WindowsApp.lib). It is never run.

#include <memory>
#include <string>

#include "core/core.h"
#include "core/file_sys/registered_cache.h"
#include "core/file_sys/vfs/vfs_real.h"
#include "core/frontend/emu_window.h"
#include "core/frontend/graphics_context.h"
#include "core/hle/service/am/am_types.h"
#include "core/hle/service/am/applet_manager.h"
#include "core/hle/service/filesystem/filesystem.h"
#include "video_core/gpu.h"

namespace {

class StubWindow final : public Core::Frontend::EmuWindow {
public:
    std::unique_ptr<Core::Frontend::GraphicsContext> CreateSharedContext() const override {
        return nullptr;
    }
    bool IsShown() const override {
        return false;
    }
};

} // namespace

int __stdcall wWinMain(void*, void*, wchar_t*, int) {
    Core::System system{};
    system.Initialize();
    system.ApplySettings();
    system.SetContentProvider(std::make_unique<FileSys::ContentProviderUnion>());
    system.SetFilesystem(std::make_shared<FileSys::RealVfsFilesystem>());
    system.GetFileSystemController().CreateFactories(*system.GetFilesystem());

    StubWindow window;
    Service::AM::FrontendAppletParameters params{.applet_id = Service::AM::AppletId::Application};
    const auto result = system.Load(window, std::string{"main"}, params);
    system.GPU().Start();
    system.Run();
    system.ShutdownMainProcess();
    return static_cast<int>(result);
}

#define VMA_IMPLEMENTATION
#include "video_core/vulkan_common/vma.h"
