#pragma once

#include "MainWindow.g.h"
#include "MainWindow.xaml.g.h"

#include "OverlayWindow.h"
#include "TrayAndHotkeyController.h"
#include "klyro/core/BridgeProtocol.h"
#include "klyro/core/DesktopControlSession.h"
#include "klyro/core/HardwareProbe.h"
#include "klyro/core/McpBroker.h"
#include "klyro/core/MemoryStore.h"
#include "klyro/core/NotchGeometry.h"
#include "klyro/core/OllamaClient.h"
#include "klyro/core/Scheduler.h"
#include "klyro/core/SystemInfo.h"
#include "klyro/core/TaskEngine.h"
#include "klyro/core/VoiceEngine.h"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>

namespace winrt::KlyroUI::implementation {

struct MainWindow : MainWindowT<MainWindow> {
    MainWindow();
    MainWindow(
        bool selfTestMode,
        std::filesystem::path selfTestReportPath,
        std::filesystem::path selfTestProfileDir = {});
    ~MainWindow();

    void HandleGlobalEscapeKey();

private:
    void ConfigureNotchChrome();
    void ApplyNotchState(
        klyro::core::NotchState targetState,
        std::int32_t requestedHeightDip,
        bool focusOnExpand,
        bool notifyFrontend,
        std::string_view requestId = "",
        std::string_view correlationId = "");
    void RefreshMonitorMetrics();
    winrt::fire_and_forget InitializeWebViewAsync();
    void OnWebMessageReceived(
        winrt::Microsoft::Web::WebView2::Core::CoreWebView2WebMessageReceivedEventArgs const& args);
    void ShowFallbackError(std::wstring const& message);
    void PostJsonToUiThread(std::string json);
    void StartModelsRefresh(std::string requestId, std::string correlationId, bool isResponse);
    void StartSetupStatusProbe(std::string requestId, std::string correlationId, bool isResponse);
    void StartModelPull(klyro::core::ModelsPullCommand cmd);
    void CancelActivePull(bool waitForJoin);
    void StartChatStream(klyro::core::ChatSendCommand cmd);
    void CancelActiveChat(bool waitForJoin);
    void StartTaskWorker();
    void WakeTaskWorker();
    void TriggerEmergencyStop(
        std::string_view reason,
        bool isResponse = false,
        std::string_view requestId = "evt_emergency_stop",
        std::string_view correlationId = "evt_emergency_stop");
    void InstallDesktopControlEscapeHook();
    void RemoveDesktopControlEscapeHook();
    void RequestQuit();
    void FinishSelfTest(
        bool passed,
        bool nonceMatched,
        bool offlineOriginVerified,
        std::string const& detail,
        std::string const& correlationId,
        int exitCode);

    static LRESULT CALLBACK SubclassProc(
        HWND hwnd,
        UINT msg,
        WPARAM wParam,
        LPARAM lParam,
        UINT_PTR subclassId,
        DWORD_PTR refData);
    LRESULT HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND m_hwnd{nullptr};
    bool m_subclassInstalled{false};
    bool m_allowQuit{false};
    bool m_selfTestMode{false};
    bool m_selfTestCompleted{false};
    std::int32_t m_lastExpandedHeightDip{klyro::core::kNotchExpandedDefaultHeightDip};
    std::filesystem::path m_selfTestReportPath;
    std::filesystem::path m_tempSelfTestProfileDir;
    klyro::core::RuntimeSystemInfo m_hostInfo;
    klyro::core::HostRuntimeState m_runtimeState;
    klyro::core::OllamaClient m_ollamaClient;
    klyro::core::TaskEngine m_taskEngine;
    klyro::core::McpBroker m_mcpBroker;
    klyro::core::HardwareProfile m_hardwareProfile;
    klyro::core::MemoryStore m_memoryStore;
    klyro::core::VoiceEngine m_voiceEngine;
    klyro::core::LocalScheduler m_scheduler;
    klyro::core::DesktopControlSession m_desktopControlSession;
    klyro::shell::OverlayWindow m_overlayWindow;
    klyro::shell::TrayAndHotkeyController m_trayAndHotkey;
    HHOOK m_escapeHook{nullptr};
    std::atomic<bool> m_voiceLevelEmitPending{false};
    std::atomic<bool> m_chatCancelFlag{false};
    std::string m_activeChatId;
    std::atomic<bool> m_pullCancelFlag{false};
    std::thread m_modelsWorker;
    std::thread m_setupProbeWorker;
    std::thread m_pullWorker;
    std::thread m_chatWorker;
    std::mutex m_taskWorkerMutex;
    std::condition_variable m_taskWorkerCv;
    bool m_taskWorkerStop{false};
    std::thread m_taskWorker;
    winrt::Microsoft::UI::Windowing::AppWindow m_appWindow{nullptr};
    winrt::Microsoft::Web::WebView2::Core::CoreWebView2 m_coreWebView{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer m_selfTestWatchdog{nullptr};
};

}  // namespace winrt::KlyroUI::implementation

namespace winrt::KlyroUI::factory_implementation {

struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};

}  // namespace winrt::KlyroUI::factory_implementation
