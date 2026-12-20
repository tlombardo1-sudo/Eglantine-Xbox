// SPDX-License-Identifier: GPL-3.0-or-later
// UWP shell for Xbox Dev Mode. The UI is built in code, so no XAML compiler or IDL is needed.

#include <chrono>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <thread>

#include <unknwn.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.AccessCache.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.h>

#include "nx2_uwp_bridge.h"

using namespace winrt;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace {

SolidColorBrush Brush(uint8_t r, uint8_t g, uint8_t b) {
    return SolidColorBrush(Windows::UI::ColorHelper::FromArgb(255, r, g, b));
}

Button MakeButton(hstring const& text, bool enabled, uint8_t r, uint8_t g, uint8_t b) {
    Button button;
    button.Content(box_value(text));
    button.IsEnabled(enabled);
    button.Background(Brush(r, g, b));
    button.Foreground(Brush(255, 255, 255));
    button.FontSize(16);
    button.Padding({24, 12, 24, 12});
    button.Margin({0, 0, 16, 0});
    button.UseSystemFocusVisuals(true);
    return button;
}

struct App : ApplicationT<App> {
    App() {
        // Let the gamepad drive XAML focus instead of a virtual mouse cursor.
        RequiresPointerMode(ApplicationRequiresPointerMode::Auto);
    }

    void OnLaunched(LaunchActivatedEventArgs const&) {
        Grid root;
        root.Background(Brush(10, 13, 16));
        root.Padding({48, 48, 48, 48});
        for (int i = 0; i < 3; ++i) {
            RowDefinition row;
            row.Height(GridLengthHelper::Auto());
            root.RowDefinitions().Append(row);
        }
        RowDefinition fill;
        fill.Height(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
        root.RowDefinitions().Append(fill);

        TextBlock title;
        title.Text(L"Eglantine NX2 - Xbox Dev Mode Runner");
        title.FontSize(28);
        title.FontWeight(Windows::UI::Text::FontWeights::Bold());
        title.Foreground(Brush(248, 250, 252));
        title.Margin({0, 0, 0, 16});
        Grid::SetRow(title, 0);

        status_.Text(L"Pick the folder holding your loose ExeFS (main + main.npdm).");
        status_.FontSize(15);
        status_.Foreground(Brush(56, 189, 248));
        status_.Margin({0, 0, 0, 24});
        Grid::SetRow(status_, 1);

        pick_ = MakeButton(L"1. Pick ExeFS folder", true, 30, 41, 59);
        boot_ = MakeButton(L"2. Boot", false, 37, 99, 235);
        stop_ = MakeButton(L"Stop", false, 220, 38, 38);
        clear_ = MakeButton(L"Clear log", true, 51, 65, 85);
        StackPanel bar;
        bar.Orientation(Orientation::Horizontal);
        bar.Margin({0, 0, 0, 24});
        for (auto const& b : {pick_, boot_, stop_, clear_}) {
            bar.Children().Append(b);
        }
        Grid::SetRow(bar, 2);

        log_.FontFamily(FontFamily(L"Consolas"));
        log_.FontSize(13);
        log_.Foreground(Brush(74, 222, 128));
        log_.IsTextSelectionEnabled(true);
        ScrollViewer scroller;
        scroller.Content(log_);
        scroller.Background(Brush(5, 7, 9));
        Grid::SetRow(scroller, 3);
        scroller_ = scroller;

        for (auto const& e : std::initializer_list<UIElement>{title, status_, bar, scroller}) {
            root.Children().Append(e);
        }

        pick_.Click([this](auto&&, auto&&) { PickFolder(); });
        boot_.Click([this](auto&&, auto&&) { Boot(); });
        stop_.Click([this](auto&&, auto&&) { Nx2Xbox::StopSession(); });
        clear_.Click([this](auto&&, auto&&) { Nx2Xbox::ClearLogBuffer(); });

        // Refresh the log view a few times a second.
        timer_.Interval(std::chrono::milliseconds(250));
        timer_.Tick([this](auto&&, auto&&) {
            auto text = to_hstring(Nx2Xbox::GetLogBuffer());
            if (text != last_log_) {
                log_.Text(text);
                last_log_ = text;
                scroller_.ChangeView(nullptr, scroller_.ScrollableHeight(), nullptr);
            }
            stop_.IsEnabled(Nx2Xbox::IsRunning());
            boot_.IsEnabled(!folder_path_.empty() && !Nx2Xbox::IsRunning());
        });
        timer_.Start();

        Window window = Window::Current();
        window.Content(root);
        window.Activate();
        Nx2Xbox::InitializeHost(std::filesystem::path{
            std::wstring{Windows::Storage::ApplicationData::Current().LocalFolder().Path()}});
        Nx2Xbox::AppendLog("Shell", "Eglantine Xbox shell started.");
        RestoreFolder();
    }

private:
    // The picked folder is remembered through the future access list under this token.
    static constexpr wchar_t kFolderToken[] = L"exefs_folder";

    // Used when nothing has been picked yet, or the saved folder is gone.
    static constexpr wchar_t kDefaultFolder[] =
        L"E:\\Games\\Nintendo - Switch\\Pokemon Pokopia [0400A3A01EE4C000]\\base\\exefs";

    void UseDefaultFolder() {
        std::error_code ec;
        if (std::filesystem::is_directory(kDefaultFolder, ec)) {
            folder_path_ = to_string(hstring{kDefaultFolder});
            status_.Text(L"Selected: " + hstring{kDefaultFolder});
            Nx2Xbox::AppendLog("Shell", "Using default folder: " + folder_path_);
        } else {
            Nx2Xbox::AppendLog("Shell", "Default folder not reachable; pick the folder.");
        }
    }

    fire_and_forget RestoreFolder() {
        using namespace Windows::Storage::AccessCache;
        try {
            auto list = StorageApplicationPermissions::FutureAccessList();
            if (list.ContainsItem(kFolderToken)) {
                auto folder = co_await list.GetFolderAsync(kFolderToken);
                folder_path_ = to_string(folder.Path());
                status_.Text(L"Selected: " + folder.Path());
                Nx2Xbox::AppendLog("Shell", "Restored folder: " + folder_path_);
                co_return;
            }
        } catch (hresult_error const&) {
            Nx2Xbox::AppendLog("Shell", "Saved folder is no longer available.");
        }
        UseDefaultFolder();
    }

    fire_and_forget PickFolder() {
        Windows::Storage::Pickers::FolderPicker picker;
        picker.FileTypeFilter().Append(L"*");
        auto folder = co_await picker.PickSingleFolderAsync();
        if (!folder) {
            co_return;
        }
        Windows::Storage::AccessCache::StorageApplicationPermissions::FutureAccessList()
            .AddOrReplace(kFolderToken, folder);
        folder_path_ = to_string(folder.Path());
        status_.Text(L"Selected: " + folder.Path());
        Nx2Xbox::AppendLog("Shell", "Selected folder: " + folder_path_);
    }

    void Boot() {
        if (worker_.joinable()) {
            worker_.join();
        }
        const std::string path = folder_path_;
        worker_ = std::thread([path] { Nx2Xbox::RunLooseExeFsHeadless(path); });
    }

    TextBlock status_;
    TextBlock log_;
    ScrollViewer scroller_{nullptr};
    Button pick_{nullptr}, boot_{nullptr}, stop_{nullptr}, clear_{nullptr};
    DispatcherTimer timer_;
    hstring last_log_;
    std::string folder_path_;
    std::thread worker_;
};

} // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    Application::Start([](auto&&) { make<App>(); });
    return 0;
}
