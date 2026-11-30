#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"

#include <atomic>
#include <string_view>

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace {
std::atomic<int> g_exitCode{0};
}  // namespace

namespace winrt::KlyroUI::implementation {

App::App() {
    InitializeComponent();

#if defined(_DEBUG)
    UnhandledException([](IInspectable const&, UnhandledExceptionEventArgs const& e) {
        if (::IsDebuggerPresent()) {
            auto errorMessage = e.Message();
            ::OutputDebugStringW(errorMessage.c_str());
            ::__debugbreak();
        }
    });
#endif
}

LaunchOptions App::ParseCommandLine() {
    LaunchOptions options{};
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr) {
        return options;
    }

    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg{argv[i]};
        if (arg == L"--self-test-bridge") {
            options.selfTestBridge = true;
        } else if (arg == L"--self-test-report" && (i + 1) < argc) {
            options.selfTestReportPath = std::filesystem::path(argv[++i]);
        } else if (arg == L"--self-test-profile" && (i + 1) < argc) {
            options.selfTestProfileDir = std::filesystem::path(argv[++i]);
        }
    }

    ::LocalFree(argv);
    return options;
}

void App::SetExitCode(int code) noexcept {
    g_exitCode.store(code, std::memory_order_release);
}

int App::GetExitCode() noexcept {
    return g_exitCode.load(std::memory_order_acquire);
}

void App::OnLaunched(LaunchActivatedEventArgs const&) {
    const LaunchOptions options = ParseCommandLine();
    auto mainWindow = winrt::make_self<MainWindow>(
        options.selfTestBridge, options.selfTestReportPath, options.selfTestProfileDir);
    m_window = mainWindow.as<Window>();
    m_window.Activate();
}

}  // namespace winrt::KlyroUI::implementation

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);

    Application::Start([](auto&&) {
        winrt::make<winrt::KlyroUI::implementation::App>();
    });

    return winrt::KlyroUI::implementation::App::GetExitCode();
}
