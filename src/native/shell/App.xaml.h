#pragma once

#include "App.xaml.g.h"

#include <filesystem>

namespace winrt::KlyroUI::implementation {

struct LaunchOptions {
    bool selfTestBridge{false};
    std::filesystem::path selfTestReportPath;
    std::filesystem::path selfTestProfileDir;
};

struct App : AppT<App> {
    App();

    void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const& args);

    static LaunchOptions ParseCommandLine();
    static void SetExitCode(int code) noexcept;
    static int GetExitCode() noexcept;

private:
    Microsoft::UI::Xaml::Window m_window{nullptr};
};

}  // namespace winrt::KlyroUI::implementation
