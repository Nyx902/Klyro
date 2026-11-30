#include "pch.h"

#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include "App.xaml.h"
#include "klyro/core/AgentOrchestrator.h"
#include "klyro/core/DesktopActionRouter.h"
#include "klyro/core/OriginPolicy.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <string>

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::Web::WebView2::Core;

namespace {

constexpr UINT_PTR kNotchSubclassId = 1;

std::filesystem::path GetExecutableDirectory() {
  std::wstring buffer(MAX_PATH, L'\0');
  for (;;) {
    const DWORD len = ::GetModuleFileNameW(nullptr, buffer.data(),
                                           static_cast<DWORD>(buffer.size()));
    if (len == 0) {
      return std::filesystem::current_path();
    }
    if (len < buffer.size() - 1) {
      buffer.resize(len);
      return std::filesystem::path(buffer).parent_path();
    }
    buffer.resize(buffer.size() * 2);
  }
}

std::filesystem::path ResolveWebViewUserDataFolder(
    bool selfTestMode,
    const std::filesystem::path &explicitSelfTestProfileDir) {
  if (selfTestMode) {
    std::error_code ec;
    auto dir = explicitSelfTestProfileDir.empty()
                   ? (std::filesystem::temp_directory_path(ec) /
                      (L"klyro-wv2-selftest-" +
                       std::to_wstring(::GetCurrentProcessId())))
                   : explicitSelfTestProfileDir;
    std::filesystem::create_directories(dir, ec);
    return dir;
  }

  wchar_t *localAppData = nullptr;
  size_t required = 0;
  std::filesystem::path baseDir;
  if (_wdupenv_s(&localAppData, &required, L"LOCALAPPDATA") == 0 &&
      localAppData != nullptr) {
    baseDir = std::filesystem::path(localAppData);
    free(localAppData);
  } else {
    std::error_code ec;
    baseDir = std::filesystem::temp_directory_path(ec);
  }
  auto dir = baseDir / L"Klyro" / L"WebView2";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  return dir;
}

std::filesystem::path ResolveTaskQueuePath(bool selfTestMode) {
  if (selfTestMode) {
    return {};
  }
  wchar_t *localAppData = nullptr;
  size_t required = 0;
  if (_wdupenv_s(&localAppData, &required, L"LOCALAPPDATA") == 0 &&
      localAppData != nullptr) {
    auto path =
        std::filesystem::path(localAppData) / L"Klyro" / L"task_queue.json";
    free(localAppData);
    return path;
  }
  return {};
}

std::filesystem::path ResolveMcpConfigPath(bool selfTestMode) {
  if (selfTestMode) {
    return {};
  }
  wchar_t *localAppData = nullptr;
  size_t required = 0;
  if (_wdupenv_s(&localAppData, &required, L"LOCALAPPDATA") == 0 &&
      localAppData != nullptr) {
    auto path =
        std::filesystem::path(localAppData) / L"Klyro" / L"mcp-servers.json";
    free(localAppData);
    return path;
  }
  return {};
}

constexpr UINT kDesktopControlEscapeMsg = WM_APP + 202;
std::atomic<winrt::KlyroUI::implementation::MainWindow *> g_escapeHookOwner{nullptr};

LRESULT CALLBACK DesktopControlEscapeHookProc(int nCode, WPARAM wParam,
                                              LPARAM lParam) {
  if (nCode == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
    const auto *kbd = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
    if (kbd != nullptr && kbd->vkCode == VK_ESCAPE &&
        (kbd->flags & LLKHF_INJECTED) == 0) {
      if (auto *owner = g_escapeHookOwner.load(std::memory_order_acquire)) {
        owner->HandleGlobalEscapeKey();
      }
    }
  }
  return ::CallNextHookEx(nullptr, nCode, wParam, lParam);
}

} // namespace

namespace winrt::KlyroUI::implementation {

MainWindow::MainWindow() : MainWindow(false, {}, {}) {}

MainWindow::MainWindow(bool selfTestMode,
                       std::filesystem::path selfTestReportPath,
                       std::filesystem::path selfTestProfileDir)
    : m_selfTestMode(selfTestMode),
      m_selfTestReportPath(std::move(selfTestReportPath)),
      m_tempSelfTestProfileDir(std::move(selfTestProfileDir)),
      m_hostInfo(klyro::core::QueryRuntimeSystemInfo()),
      m_taskEngine(ResolveTaskQueuePath(selfTestMode)),
      m_mcpBroker(ResolveMcpConfigPath(selfTestMode)) {
  InitializeComponent();
  Title(L"Klyro");
  m_taskEngine.LoadFromDisk();
  m_mcpBroker.LoadConfig();
  if (!selfTestMode) {
    m_hardwareProfile = klyro::core::ProbeLocalHardware();
    m_voiceEngine.SetStatusCallback([weak = get_weak()](const klyro::core::VoiceStatus &status) {
      if (auto self = weak.get()) {
        self->PostJsonToUiThread(klyro::core::BuildVoiceStatusJson(
            "evt_voice_status", "evt_voice_status", false, status));
      }
    });
    m_voiceEngine.SetUtteranceCallback([weak = get_weak()](const klyro::core::VoiceTranscriptionResult &res) {
      if (auto self = weak.get()) {
        self->PostJsonToUiThread(klyro::core::BuildVoiceTranscriptJson(
            "evt_voice_transcript", "evt_voice_transcript", res));
      }
    });
    m_voiceEngine.SetBargeInCallback([weak = get_weak()]() {
      if (auto self = weak.get()) {
        self->CancelActiveChat(/*waitForJoin=*/false);
      }
    });
    m_voiceEngine.WarmupAsync();
    m_scheduler.Start(
        [weak = get_weak()](const klyro::core::ScheduleJob &job,
                            std::string &outMsg) -> bool {
          if (auto self = weak.get()) {
            self->m_taskEngine.SubmitFixtureTask(
                job.prompt, job.requireApprovalOnSensitive);
            self->WakeTaskWorker();
            const auto snap = self->m_taskEngine.GetSnapshot();
            self->PostJsonToUiThread(klyro::core::BuildTaskSnapshotJson(
                "evt_task_snapshot", "evt_task_snapshot", /*isResponse=*/false,
                snap));
            outMsg = "Queued scheduled routine: " + job.title;
            return true;
          }
          outMsg = "Window unavailable.";
          return false;
        },
        [weak = get_weak()]() -> bool {
          if (auto self = weak.get()) {
            return self->m_taskEngine.HasRunnableWork();
          }
          return false;
        });
  }
  StartTaskWorker();

  try {
    ConfigureNotchChrome();
    ApplyNotchState(klyro::core::NotchState::Collapsed, m_lastExpandedHeightDip,
                    /*focusOnExpand=*/false,
                    /*notifyFrontend=*/false);
  } catch (winrt::hresult_error const &ex) {
    if (m_selfTestMode) {
      FinishSelfTest(false, false, false,
                     "Window chrome init failed: " +
                         winrt::to_string(ex.message()),
                     "selftest_chrome_err", 8);
      return;
    }
  }

  if (m_selfTestMode) {
    m_selfTestWatchdog = DispatcherQueue().CreateTimer();
    m_selfTestWatchdog.Interval(std::chrono::seconds(20));
    m_selfTestWatchdog.IsRepeating(false);
    m_selfTestWatchdog.Tick([weak = get_weak()](auto const &, auto const &) {
      if (auto self = weak.get()) {
        self->FinishSelfTest(
            false, false, false,
            "Timed out waiting for WebView2 offline bridge round-trip.",
            "selftest_timeout", 3);
      }
    });
    m_selfTestWatchdog.Start();
  }

  InitializeWebViewAsync();
}

MainWindow::~MainWindow() {
  {
    std::lock_guard<std::mutex> lock(m_taskWorkerMutex);
    m_taskWorkerStop = true;
  }
  m_taskWorkerCv.notify_all();
  if (m_taskWorker.joinable()) {
    m_taskWorker.join();
  }
  CancelActiveChat(/*waitForJoin=*/true);
  CancelActivePull(/*waitForJoin=*/true);
  if (m_modelsWorker.joinable()) {
    m_modelsWorker.join();
  }
  if (m_setupProbeWorker.joinable()) {
    m_setupProbeWorker.join();
  }
  m_scheduler.Stop();
  m_trayAndHotkey.Shutdown();
  RemoveDesktopControlEscapeHook();
  if (m_hwnd && m_subclassInstalled) {
    ::RemoveWindowSubclass(m_hwnd, &MainWindow::SubclassProc, kNotchSubclassId);
    m_subclassInstalled = false;
  }
}

void MainWindow::ConfigureNotchChrome() {
  auto windowNative = this->try_as<::IWindowNative>();
  if (!windowNative || FAILED(windowNative->get_WindowHandle(&m_hwnd)) ||
      m_hwnd == nullptr) {
    return;
  }

  const auto windowId = Microsoft::UI::GetWindowIdFromWindow(m_hwnd);
  m_appWindow = Microsoft::UI::Windowing::AppWindow::GetFromWindowId(windowId);
  if (m_appWindow) {
    try {
      m_appWindow.IsShownInSwitchers(false);
    } catch (winrt::hresult_error const &) {
      // Best-effort: taskbar switcher hiding can decline before first
      // activation on some builds.
    }
    if (auto presenter =
            m_appWindow.Presenter()
                .try_as<Microsoft::UI::Windowing::OverlappedPresenter>()) {
      presenter.SetBorderAndTitleBar(true, false);
      presenter.IsResizable(false);
      presenter.IsMaximizable(false);
      presenter.IsMinimizable(false);
      presenter.IsAlwaysOnTop(true);
    }
  }

  // Windows 11 rounded corners + dark immersive frame + subtle matte border
  const DWM_WINDOW_CORNER_PREFERENCE cornerPref = DWMWCP_ROUND;
  ::DwmSetWindowAttribute(m_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref,
                          sizeof(cornerPref));
  const BOOL useDark = TRUE;
  ::DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDark,
                          sizeof(useDark));
  const COLORREF matteBorder = RGB(39, 39, 42);
  ::DwmSetWindowAttribute(m_hwnd, DWMWA_BORDER_COLOR, &matteBorder,
                          sizeof(matteBorder));

  if (::SetWindowSubclass(m_hwnd, &MainWindow::SubclassProc, kNotchSubclassId,
                          reinterpret_cast<DWORD_PTR>(this))) {
    m_subclassInstalled = true;
  }

  m_trayAndHotkey.Initialize(m_hwnd, /*registerTrayIcon=*/!m_selfTestMode);
  if (!m_selfTestMode) {
    const auto hkResult =
        m_trayAndHotkey.ApplyHotkey(klyro::core::HotkeySpec{});
    m_runtimeState.hotkeyDisplay = hkResult.shortcutDisplay;
    m_runtimeState.hotkeyRegistered = hkResult.registered;
    m_runtimeState.hotkeyCollision = hkResult.collisionDetected;
    m_runtimeState.hotkeyMessage = hkResult.message;
    m_trayAndHotkey.RegisterEmergencyStopHotkey();
  } else {
    m_runtimeState.hotkeyDisplay = "Alt+Shift+K";
    m_runtimeState.hotkeyRegistered = false;
    m_runtimeState.hotkeyCollision = false;
    m_runtimeState.hotkeyMessage =
        "Skipped global hotkey registration during automated self-test.";
  }
}

void MainWindow::RefreshMonitorMetrics() {
  if (!m_hwnd) {
    return;
  }
  const UINT dpi = ::GetDpiForWindow(m_hwnd);
  m_runtimeState.dpi = (dpi >= 96u) ? dpi : 96u;

  const auto windowId = Microsoft::UI::GetWindowIdFromWindow(m_hwnd);
  const auto displayArea =
      Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(
          windowId, Microsoft::UI::Windowing::DisplayAreaFallback::Primary);
  const auto work = displayArea.WorkArea();

  const double scale = static_cast<double>(m_runtimeState.dpi) / 96.0;
  m_runtimeState.workAreaWidthDip =
      static_cast<std::int32_t>(std::lround(work.Width / scale));
  m_runtimeState.workAreaHeightDip =
      static_cast<std::int32_t>(std::lround(work.Height / scale));
}

void MainWindow::ApplyNotchState(klyro::core::NotchState targetState,
                                 std::int32_t requestedHeightDip,
                                 bool focusOnExpand, bool notifyFrontend,
                                 std::string_view requestId,
                                 std::string_view correlationId) {
  m_runtimeState.notchState = targetState;
  if (targetState == klyro::core::NotchState::Expanded) {
    m_lastExpandedHeightDip = requestedHeightDip;
  }

  RefreshMonitorMetrics();

  if (m_appWindow && m_hwnd) {
    if (targetState == klyro::core::NotchState::Hidden) {
      m_appWindow.Hide();
    } else {
      POINT cursorPt{};
      const bool hasCursor = (::GetCursorPos(&cursorPt) != FALSE);
      const auto windowId = Microsoft::UI::GetWindowIdFromWindow(m_hwnd);
      const auto displayArea =
          hasCursor
              ? Microsoft::UI::Windowing::DisplayArea::GetFromPoint(
                    Windows::Graphics::PointInt32{cursorPt.x, cursorPt.y},
                    Microsoft::UI::Windowing::DisplayAreaFallback::Primary)
              : Microsoft::UI::Windowing::DisplayArea::GetFromWindowId(
                    windowId,
                    Microsoft::UI::Windowing::DisplayAreaFallback::Primary);
      const auto work = displayArea.WorkArea();
      const klyro::core::RectPx workRect{work.X, work.Y, work.Width,
                                         work.Height};

      const klyro::core::RectPx rect =
          (m_runtimeState.anchorMode == klyro::core::AnchorMode::Cursor &&
           hasCursor)
              ? klyro::core::ComputeCursorAnchoredRectPx(
                    workRect, m_runtimeState.dpi, targetState,
                    klyro::core::PointPx{cursorPt.x, cursorPt.y},
                    m_lastExpandedHeightDip)
              : klyro::core::ComputeNotchRectPx(workRect, m_runtimeState.dpi,
                                                targetState,
                                                m_lastExpandedHeightDip);

      m_appWindow.MoveAndResize(Windows::Graphics::RectInt32{
          rect.x, rect.y, rect.width, rect.height});
      if (!m_appWindow.IsVisible()) {
        m_appWindow.Show(targetState == klyro::core::NotchState::Expanded &&
                         focusOnExpand);
      }
      if (targetState == klyro::core::NotchState::Expanded && focusOnExpand) {
        ::SetForegroundWindow(m_hwnd);
      }
    }
  }

  if (notifyFrontend && m_coreWebView) {
    const bool isResponse = !requestId.empty();
    const std::string json = klyro::core::BuildNotchStateChangedJson(
        isResponse ? requestId : "evt_notch_state",
        isResponse ? correlationId : "evt_notch_state", isResponse,
        m_runtimeState);
    m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(json));
  }
}

void MainWindow::PostJsonToUiThread(std::string json) {
  auto dispatcher = DispatcherQueue();
  if (!dispatcher) {
    return;
  }
  dispatcher.TryEnqueue([weak = get_weak(), payload = std::move(json)]() {
    if (auto self = weak.get()) {
      if (self->m_coreWebView) {
        self->m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(payload));
      }
    }
  });
}

void MainWindow::StartModelsRefresh(std::string requestId,
                                    std::string correlationId,
                                    bool isResponse) {
  if (m_modelsWorker.joinable()) {
    m_modelsWorker.join();
  }
  if (m_setupProbeWorker.joinable()) {
    m_setupProbeWorker.join();
  }
  m_modelsWorker =
      std::thread([weak = get_weak(), reqId = std::move(requestId),
                   corrId = std::move(correlationId), isResponse]() {
        klyro::core::OllamaClient probeClient;
        const auto health = probeClient.CheckHealth();
        if (auto self = weak.get()) {
          auto dispatcher = self->DispatcherQueue();
          if (!dispatcher)
            return;
          dispatcher.TryEnqueue([weak, health, reqId, corrId, isResponse]() {
            if (auto ui = weak.get()) {
              ui->m_runtimeState.modelRuntimeStatus =
                  klyro::core::ModelRuntimeStatusToString(health.status);
              ui->m_runtimeState.modelEndpoint = health.endpoint;
              ui->m_runtimeState.engineVersion = health.engineVersion;
              ui->m_runtimeState.installedModels = health.models;
              if (ui->m_coreWebView) {
                const std::string json = klyro::core::BuildModelsListJson(
                    reqId, corrId, isResponse, health);
                ui->m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(json));
              }
            }
          });
        }
      });
}

void MainWindow::CancelActiveChat(bool waitForJoin) {
  m_chatCancelFlag.store(true, std::memory_order_release);
  m_ollamaClient.CancelActiveRequest();
  if (waitForJoin && m_chatWorker.joinable()) {
    m_chatWorker.join();
  }
}

void MainWindow::StartChatStream(klyro::core::ChatSendCommand cmd) {
  CancelActiveChat(/*waitForJoin=*/true);
  m_chatCancelFlag.store(false, std::memory_order_release);
  m_activeChatId = cmd.request.chatId;

  if (m_coreWebView) {
    const std::string startedJson = klyro::core::BuildChatStartedJson(
        cmd.requestId, cmd.correlationId, cmd.request.chatId,
        cmd.request.model);
    m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(startedJson));
  }

  m_chatWorker = std::thread([weak = get_weak(),
                              req = std::move(cmd.request)]() {
    auto self = weak.get();
    if (!self) {
      return;
    }

    // Resolve capabilities for the selected Ollama model (probing /api/show if
    // unknown).
    klyro::core::InstalledModelInfo modelInfo{};
    modelInfo.name = req.model;
    for (const auto &m : self->m_runtimeState.installedModels) {
      if (m.name == req.model) {
        modelInfo = m;
        break;
      }
    }
    if (modelInfo.capabilities.empty()) {
      self->m_ollamaClient.ProbeModelCapabilities(modelInfo);
    }

    const std::string lastUserText =
        (!req.messages.empty() && req.messages.back().role == "user")
            ? req.messages.back().content
            : std::string{};
    const bool routeViaAgent =
        !lastUserText.empty() &&
        klyro::core::PromptRequestsWorkspaceOrDesktopTask(lastUserText);

    if (routeViaAgent) {
      auto visualActive = std::make_shared<std::atomic<bool>>(false);
      const bool autoSpeak = self->m_voiceEngine.Config().autoSpeakResponses;
      if (autoSpeak) {
        self->m_voiceEngine.BeginLlmSpeechStream();
      }
      klyro::core::AgentRunConfig agentCfg{};
      agentCfg.selfProcessId = self->m_hostInfo.processId;
      agentCfg.enableScreenObservation = self->m_runtimeState.autoScreenContext;
      agentCfg.desktopControlEnabled = self->m_runtimeState.desktopControlEnabled;
      agentCfg.desktopControlSession = &self->m_desktopControlSession;
      agentCfg.memoryStore = &self->m_memoryStore;

      klyro::core::AgentOrchestrator orchestrator(self->m_ollamaClient,
                                                  self->m_taskEngine,
                                                  &self->m_mcpBroker, agentCfg);

      klyro::core::AgentCallbacks cb{};
      cb.onTextDelta = [weak, chatId = req.chatId,
                        model = req.model, autoSpeak](std::string_view delta) {
        if (auto s = weak.get()) {
          if (autoSpeak) {
            s->m_voiceEngine.PushLlmDelta(delta);
          }
          s->PostJsonToUiThread(
              klyro::core::BuildChatDeltaEventJson(chatId, model, delta));
        }
      };
      cb.onDesktopControlStatus = [weak](const klyro::core::DesktopControlStatusSnapshot &dcStatus) {
        if (auto s = weak.get()) {
          s->DispatcherQueue().TryEnqueue([weak, dcStatus]() {
            if (auto ui = weak.get()) {
              ui->m_runtimeState.desktopControl = dcStatus;
              if (dcStatus.active) {
                ui->InstallDesktopControlEscapeHook();
              } else {
                ui->RemoveDesktopControlEscapeHook();
              }
              if (ui->m_coreWebView) {
                ui->m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(
                    klyro::core::BuildDesktopControlStatusJson(
                        "evt_dc_status", "evt_dc_status", /*isResponse=*/false, dcStatus)));
              }
            }
          });
        }
      };
      cb.onTaskSnapshot = [weak](const klyro::core::TaskQueueSnapshot &snap) {
        if (auto s = weak.get()) {
          s->PostJsonToUiThread(klyro::core::BuildTaskSnapshotJson(
              "evt_task_snapshot", "evt_task_snapshot", /*isResponse=*/false,
              snap));
        }
      };
      cb.onVisualTarget = [weak, visualActive](
                              std::uint64_t hwnd,
                              std::optional<klyro::core::RectPx> rect,
                              std::string label) {
        if (auto s = weak.get()) {
          s->DispatcherQueue().TryEnqueue(
              [weak, hwnd, rect, label = std::move(label), visualActive]() {
                if (auto ui = weak.get()) {
                  if (!visualActive->exchange(true)) {
                    ui->ApplyNotchState(klyro::core::NotchState::Collapsed,
                                        ui->m_lastExpandedHeightDip,
                                        /*focusOnExpand=*/false,
                                        /*notifyFrontend=*/true);
                  }
                  if (rect.has_value() && rect->width > 0 && rect->height > 0) {
                    const std::wstring wLabel =
                        std::wstring(winrt::to_hstring(label));
                    ui->m_overlayWindow.ShowGuidanceCue(*rect, wLabel, hwnd);
                  } else if (hwnd != 0) {
                    ui->m_overlayWindow.ShowControlBorderGlow(hwnd);
                  }
                }
              });
        }
      };
      cb.onVisualControlEnded = [weak, visualActive]() {
        if (auto s = weak.get()) {
          s->DispatcherQueue().TryEnqueue([weak, visualActive]() {
            if (auto ui = weak.get()) {
              ui->m_overlayWindow.Hide();
              if (visualActive->exchange(false)) {
                ui->ApplyNotchState(klyro::core::NotchState::Expanded,
                                    ui->m_lastExpandedHeightDip,
                                    /*focusOnExpand=*/false,
                                    /*notifyFrontend=*/true);
              }
            }
          });
        }
      };

      const klyro::core::AgentRunResult agentRes = orchestrator.RunTask(
          req, modelInfo, self->m_hardwareProfile, self->m_chatCancelFlag, cb);

      if (agentRes.cancelled) {
        if (autoSpeak) {
          self->m_voiceEngine.StopSpeaking();
        }
        self->PostJsonToUiThread(klyro::core::BuildChatCancelledJson(
            "evt_chat_cancelled", req.chatId, /*isResponse=*/false, req.chatId,
            "Cancelled by user."));
      } else if (agentRes.completed || agentRes.deniedByPolicyOrUser) {
        if (autoSpeak) {
          self->m_voiceEngine.EndLlmSpeechStream();
        }
        self->PostJsonToUiThread(klyro::core::BuildChatCompletedEventJson(
            req.chatId, req.model, agentRes.evalCount,
            agentRes.durationMs > 0 ? agentRes.durationMs : 1));
      } else {
        if (autoSpeak) {
          self->m_voiceEngine.StopSpeaking();
        }
        self->PostJsonToUiThread(klyro::core::BuildChatErrorEventJson(
            req.chatId,
            agentRes.errorCode.empty() ? "OLLAMA_ERROR" : agentRes.errorCode,
            agentRes.errorMessage.empty() ? "Agent execution failed."
                                          : agentRes.errorMessage));
      }
      return;
    }

    // Standard conversational Q&A path with hardware-scaled num_ctx.
    const bool autoSpeak = self->m_voiceEngine.Config().autoSpeakResponses;
    if (autoSpeak) {
      self->m_voiceEngine.BeginLlmSpeechStream();
    }
    klyro::core::ChatStreamRequest chatReq = req;
    chatReq.numCtx = klyro::core::RecommendOllamaNumCtx(
        self->m_hardwareProfile, modelInfo.contextLength);
    const klyro::core::ChatStreamResult streamRes =
        self->m_ollamaClient.StreamChat(
            chatReq, self->m_chatCancelFlag,
            [weak, chatId = req.chatId,
             model = req.model, autoSpeak](std::string_view delta) {
              if (auto s = weak.get()) {
                if (autoSpeak) {
                  s->m_voiceEngine.PushLlmDelta(delta);
                }
                s->PostJsonToUiThread(
                    klyro::core::BuildChatDeltaEventJson(chatId, model, delta));
              }
            });

    if (streamRes.cancelled) {
      if (autoSpeak) {
        self->m_voiceEngine.StopSpeaking();
      }
      self->PostJsonToUiThread(klyro::core::BuildChatCancelledJson(
          "evt_chat_cancelled", req.chatId, /*isResponse=*/false, req.chatId,
          "Cancelled by user."));
    } else if (streamRes.completed) {
      if (autoSpeak) {
        self->m_voiceEngine.EndLlmSpeechStream();
      }
      self->PostJsonToUiThread(klyro::core::BuildChatCompletedEventJson(
          req.chatId, req.model, streamRes.evalCount, streamRes.durationMs));
    } else {
      if (autoSpeak) {
        self->m_voiceEngine.StopSpeaking();
      }
      self->PostJsonToUiThread(klyro::core::BuildChatErrorEventJson(
          req.chatId,
          streamRes.errorCode.empty() ? "OLLAMA_ERROR" : streamRes.errorCode,
          streamRes.errorMessage.empty() ? "Local model inference failed."
                                         : streamRes.errorMessage));
    }
  });
}

void MainWindow::StartTaskWorker() {
  m_taskWorker = std::thread([this]() {
    for (;;) {
      {
        std::unique_lock<std::mutex> lock(m_taskWorkerMutex);
        if (m_taskWorkerStop) {
          break;
        }
        if (!m_taskEngine.HasRunnableWork()) {
          m_taskWorkerCv.wait(lock, [this]() {
            return m_taskWorkerStop || m_taskEngine.HasRunnableWork();
          });
        } else {
          m_taskWorkerCv.wait_for(lock, std::chrono::milliseconds(350),
                                  [this]() { return m_taskWorkerStop; });
        }
        if (m_taskWorkerStop) {
          break;
        }
      }

      if (m_taskEngine.StepOnce()) {
        const auto snap = m_taskEngine.GetSnapshot();
        PostJsonToUiThread(klyro::core::BuildTaskSnapshotJson(
            "evt_task_snapshot", "evt_task_snapshot", /*isResponse=*/false,
            snap));
      }
    }
  });
}

void MainWindow::WakeTaskWorker() { m_taskWorkerCv.notify_all(); }

void MainWindow::HandleGlobalEscapeKey() {
  if (m_desktopControlSession.GetStatus().active) {
    m_desktopControlSession.EmergencyStopAndRevoke(
        "Escape pressed by user. Fresh approval required to resume.");
    m_chatCancelFlag.store(true, std::memory_order_release);
    if (m_hwnd != nullptr) {
      ::PostMessageW(m_hwnd, kDesktopControlEscapeMsg, 0, 0);
    }
  }
}

void MainWindow::InstallDesktopControlEscapeHook() {
  if (m_escapeHook != nullptr) {
    return;
  }
  g_escapeHookOwner.store(this, std::memory_order_release);
  m_escapeHook = ::SetWindowsHookExW(
      WH_KEYBOARD_LL, DesktopControlEscapeHookProc,
      ::GetModuleHandleW(nullptr), 0);
}

void MainWindow::RemoveDesktopControlEscapeHook() {
  if (m_escapeHook != nullptr) {
    ::UnhookWindowsHookEx(m_escapeHook);
    m_escapeHook = nullptr;
  }
  MainWindow *expected = this;
  g_escapeHookOwner.compare_exchange_strong(expected, nullptr,
                                            std::memory_order_acq_rel);
}

void MainWindow::TriggerEmergencyStop(std::string_view reason, bool isResponse,
                                      std::string_view requestId,
                                      std::string_view correlationId) {
  // Independent deterministic stop: kills both active Ollama stream and
  // active/queued task leases, and revokes desktop control approval.
  m_overlayWindow.Hide();
  m_desktopControlSession.EmergencyStopAndRevoke(reason);
  RemoveDesktopControlEscapeHook();
  m_runtimeState.desktopControl = m_desktopControlSession.GetStatus();
  m_voiceEngine.StopSpeaking();
  CancelActiveChat(/*waitForJoin=*/false);
  m_taskEngine.EmergencyStopAll(reason);
  WakeTaskWorker();
  const auto snap = m_taskEngine.GetSnapshot();
  const std::string json = klyro::core::BuildTaskSnapshotJson(
      requestId, correlationId, isResponse, snap);
  PostJsonToUiThread(json);
  PostJsonToUiThread(klyro::core::BuildDesktopControlStatusJson(
      "evt_dc_status", "evt_dc_status", /*isResponse=*/false,
      m_runtimeState.desktopControl));
}

void MainWindow::RequestQuit() {
  m_allowQuit = true;
  CancelActiveChat(/*waitForJoin=*/false);
  m_trayAndHotkey.Shutdown();
  this->Close();
}

LRESULT CALLBACK MainWindow::SubclassProc(HWND hwnd, UINT msg, WPARAM wParam,
                                          LPARAM lParam, UINT_PTR,
                                          DWORD_PTR refData) {
  auto *self = reinterpret_cast<MainWindow *>(refData);
  if (self != nullptr) {
    return self->HandleWindowMessage(hwnd, msg, wParam, lParam);
  }
  return ::DefSubclassProc(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wParam,
                                        LPARAM lParam) {
  switch (msg) {
  case kDesktopControlEscapeMsg:
    TriggerEmergencyStop(
        "Escape pressed by user. Session stopped and queued input cleared.");
    return 0;

  case WM_HOTKEY:
    if (static_cast<int>(wParam) == klyro::shell::kGlobalHotkeyId) {
      const bool shouldExpand =
          (m_runtimeState.notchState != klyro::core::NotchState::Expanded);
      ApplyNotchState(shouldExpand ? klyro::core::NotchState::Expanded
                                   : klyro::core::NotchState::Collapsed,
                      m_lastExpandedHeightDip,
                      /*focusOnExpand=*/shouldExpand,
                      /*notifyFrontend=*/true);
      return 0;
    }
    if (static_cast<int>(wParam) == klyro::shell::kEmergencyStopHotkeyId) {
      TriggerEmergencyStop(
          "Global Emergency Stop shortcut (Alt+Shift+X) pressed.");
      return 0;
    }
    break;

  case klyro::shell::kTrayCallbackMessage:
    if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
      const bool shouldExpand =
          (m_runtimeState.notchState != klyro::core::NotchState::Expanded);
      ApplyNotchState(shouldExpand ? klyro::core::NotchState::Expanded
                                   : klyro::core::NotchState::Collapsed,
                      m_lastExpandedHeightDip,
                      /*focusOnExpand=*/shouldExpand,
                      /*notifyFrontend=*/true);
      return 0;
    }
    if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
      m_trayAndHotkey.ShowContextMenu(m_runtimeState.notchState);
      return 0;
    }
    break;

  case WM_COMMAND:
    switch (LOWORD(wParam)) {
    case klyro::shell::kMenuCmdToggleExpand: {
      const bool shouldExpand =
          (m_runtimeState.notchState != klyro::core::NotchState::Expanded);
      ApplyNotchState(shouldExpand ? klyro::core::NotchState::Expanded
                                   : klyro::core::NotchState::Collapsed,
                      m_lastExpandedHeightDip,
                      /*focusOnExpand=*/shouldExpand,
                      /*notifyFrontend=*/true);
      return 0;
    }
    case klyro::shell::kMenuCmdToggleHide: {
      const bool isHidden =
          (m_runtimeState.notchState == klyro::core::NotchState::Hidden);
      ApplyNotchState(isHidden ? klyro::core::NotchState::Collapsed
                               : klyro::core::NotchState::Hidden,
                      m_lastExpandedHeightDip,
                      /*focusOnExpand=*/false,
                      /*notifyFrontend=*/true);
      return 0;
    }
    case klyro::shell::kMenuCmdEmergencyStop:
      TriggerEmergencyStop("Emergency Stop triggered from system tray.");
      return 0;
    case klyro::shell::kMenuCmdQuit:
      RequestQuit();
      return 0;
    default:
      break;
    }
    break;

  case WM_DISPLAYCHANGE:
  case WM_DPICHANGED:
    if (m_runtimeState.notchState != klyro::core::NotchState::Hidden) {
      ApplyNotchState(m_runtimeState.notchState, m_lastExpandedHeightDip,
                      /*focusOnExpand=*/false,
                      /*notifyFrontend=*/true);
    }
    break;

  case WM_CLOSE:
    if (!m_allowQuit && !m_selfTestMode) {
      ApplyNotchState(klyro::core::NotchState::Hidden, m_lastExpandedHeightDip,
                      /*focusOnExpand=*/false,
                      /*notifyFrontend=*/true);
      return 0;
    }
    break;

  default:
    break;
  }

  return ::DefSubclassProc(hwnd, msg, wParam, lParam);
}

void MainWindow::ShowFallbackError(std::wstring const &message) {
  FallbackMessage().Text(message);
  FallbackBanner().Visibility(Visibility::Visible);
  KlyroWebView().Visibility(Visibility::Collapsed);
}

winrt::fire_and_forget MainWindow::InitializeWebViewAsync() {
  auto lifetime = get_strong();

  const auto frontendDist = GetExecutableDirectory() / L"frontend-dist";
  const auto indexPath = frontendDist / L"index.html";
  std::error_code ec;
  if (!std::filesystem::exists(indexPath, ec)) {
    const std::wstring msg =
        L"Packaged local frontend assets were not found at: " +
        indexPath.wstring() +
        L"\nRun .\\scripts\\build.ps1 to build and stage local frontend "
        L"assets.";
    ShowFallbackError(msg);
    if (m_selfTestMode) {
      FinishSelfTest(false, false, false,
                     "Missing local frontend-dist/index.html.",
                     "selftest_no_assets", 4);
    }
    co_return;
  }

  try {
    const auto userDataFolder =
        ResolveWebViewUserDataFolder(m_selfTestMode, m_tempSelfTestProfileDir);
    if (m_selfTestMode) {
      m_tempSelfTestProfileDir = userDataFolder;
    }

    CoreWebView2EnvironmentOptions options;
    auto env = co_await CoreWebView2Environment::CreateWithOptionsAsync(
        L"", userDataFolder.wstring(), options);
    co_await KlyroWebView().EnsureCoreWebView2Async(env);

    m_coreWebView = KlyroWebView().CoreWebView2();
    if (!m_coreWebView) {
      ShowFallbackError(
          L"CoreWebView2 initialization returned a null controller.");
      if (m_selfTestMode) {
        FinishSelfTest(false, false, false, "Null CoreWebView2 instance.",
                       "selftest_null_wv2", 5);
      }
      co_return;
    }

    auto settings = m_coreWebView.Settings();
    settings.IsWebMessageEnabled(true);
    settings.IsScriptEnabled(true);
    settings.IsStatusBarEnabled(false);
    settings.AreDefaultContextMenusEnabled(false);
    settings.AreBrowserAcceleratorKeysEnabled(false);
#if defined(_DEBUG)
    settings.AreDevToolsEnabled(true);
#else
    settings.AreDevToolsEnabled(false);
#endif

    m_coreWebView.SetVirtualHostNameToFolderMapping(
        klyro::core::kVirtualHostName, frontendDist.wstring(),
        CoreWebView2HostResourceAccessKind::Deny);

    m_coreWebView.NavigationStarting(
        [](CoreWebView2 const &,
           CoreWebView2NavigationStartingEventArgs const &args) {
          const std::wstring uri{args.Uri()};
          if (!klyro::core::IsAllowedNavigationUri(uri)) {
            args.Cancel(true);
          }
        });

    m_coreWebView.NewWindowRequested(
        [](CoreWebView2 const &,
           CoreWebView2NewWindowRequestedEventArgs const &args) {
          args.Handled(true);
        });

    m_coreWebView.WebMessageReceived(
        [weak =
             get_weak()](CoreWebView2 const &,
                         CoreWebView2WebMessageReceivedEventArgs const &args) {
          if (auto self = weak.get()) {
            self->OnWebMessageReceived(args);
          }
        });

    m_coreWebView.NavigationCompleted(
        [weak =
             get_weak()](CoreWebView2 const &,
                         CoreWebView2NavigationCompletedEventArgs const &args) {
          auto self = weak.get();
          if (!self) {
            return;
          }
          if (!args.IsSuccess()) {
            if (self->m_selfTestMode) {
              self->FinishSelfTest(false, false, false,
                                   "Local WebView2 navigation failed.",
                                   "selftest_nav_fail", 6);
            }
            return;
          }
          self->RefreshMonitorMetrics();
          const std::string readyJson = klyro::core::BuildHostReadyEventJson(
              self->m_hostInfo, self->m_selfTestMode);
          self->m_coreWebView.PostWebMessageAsJson(
              winrt::to_hstring(readyJson));
          if (!self->m_selfTestMode) {
            self->StartModelsRefresh("evt_models_init", "evt_models_init",
                                     /*isResponse=*/false);
          }
        });

    const std::wstring targetUri{m_selfTestMode
                                     ? klyro::core::kSelfTestEntryUri
                                     : klyro::core::kDefaultEntryUri};
    m_coreWebView.Navigate(targetUri);
  } catch (winrt::hresult_error const &ex) {
    const std::wstring msg =
        L"Failed to initialize WebView2: " + std::wstring(ex.message());
    ShowFallbackError(msg);
    if (m_selfTestMode) {
      FinishSelfTest(false, false, false, winrt::to_string(ex.message()),
                     "selftest_exception", 7);
    }
  }
}

void MainWindow::OnWebMessageReceived(
    CoreWebView2WebMessageReceivedEventArgs const &args) {
  if (!m_coreWebView) {
    return;
  }

  const std::wstring source{args.Source()};
  std::string rawJson;
  try {
    rawJson = winrt::to_string(args.WebMessageAsJson());
  } catch (winrt::hresult_error const &) {
    return;
  }

  RefreshMonitorMetrics();
  const auto dispatch = klyro::core::DispatchWebMessage(
      source, rawJson, m_hostInfo, m_runtimeState);

  if (dispatch.responseJson.has_value()) {
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(*dispatch.responseJson));
  }

  if (dispatch.notchRequest.has_value()) {
    const auto &req = *dispatch.notchRequest;
    ApplyNotchState(req.targetState, req.expandedHeightDip,
                    /*focusOnExpand=*/!m_selfTestMode &&
                        (req.targetState == klyro::core::NotchState::Expanded),
                    /*notifyFrontend=*/true, req.requestId, req.correlationId);
  }

  if (dispatch.hotkeyRequest.has_value()) {
    const auto &req = *dispatch.hotkeyRequest;
    if (m_selfTestMode) {
      m_runtimeState.hotkeyDisplay = klyro::core::FormatHotkeyDisplay(req.spec);
      m_runtimeState.hotkeyRegistered = false;
      m_runtimeState.hotkeyCollision = false;
      m_runtimeState.hotkeyMessage = "Hotkey change skipped in self-test mode.";
    } else {
      const auto applied = m_trayAndHotkey.ApplyHotkey(req.spec);
      m_runtimeState.hotkeyDisplay = applied.shortcutDisplay;
      m_runtimeState.hotkeyRegistered = applied.registered;
      m_runtimeState.hotkeyCollision = applied.collisionDetected;
      m_runtimeState.hotkeyMessage = applied.message;
    }
    const std::string statusJson = klyro::core::BuildHotkeyStatusJson(
        req.requestId, req.correlationId, /*isResponse=*/true, m_runtimeState);
    m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(statusJson));
  }

  if (dispatch.modelsRefreshRequest.has_value()) {
    const auto &req = *dispatch.modelsRefreshRequest;
    StartModelsRefresh(req.requestId, req.correlationId, /*isResponse=*/true);
  }

  if (dispatch.chatSendCommand.has_value()) {
    StartChatStream(*dispatch.chatSendCommand);
  }

  if (dispatch.chatCancelCommand.has_value()) {
    const auto &cmd = *dispatch.chatCancelCommand;
    CancelActiveChat(/*waitForJoin=*/false);
    const std::string cancelJson = klyro::core::BuildChatCancelledJson(
        cmd.requestId, cmd.correlationId, /*isResponse=*/true, cmd.chatId,
        "Cancellation requested.");
    m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(cancelJson));
  }

  if (dispatch.taskSubmitCommand.has_value()) {
    const auto &cmd = *dispatch.taskSubmitCommand;
    m_taskEngine.SubmitFixtureTask(cmd.prompt, cmd.includeSensitiveStep);
    WakeTaskWorker();
    const auto snap = m_taskEngine.GetSnapshot();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildTaskSnapshotJson(
            cmd.requestId, cmd.correlationId, /*isResponse=*/true, snap)));
  }

  if (dispatch.taskApproveCommand.has_value()) {
    const auto &cmd = *dispatch.taskApproveCommand;
    const auto approvalRes = m_taskEngine.SubmitApprovalDecision(
        cmd.taskId, cmd.actionId, cmd.previewDigest, cmd.decision);
    if (!approvalRes.accepted) {
      m_coreWebView.PostWebMessageAsJson(
          winrt::to_hstring(klyro::core::BuildBridgeErrorResponseJson(
              cmd.requestId, cmd.correlationId, "INVALID_PAYLOAD",
              approvalRes.message)));
    } else {
      WakeTaskWorker();
      const auto snap = m_taskEngine.GetSnapshot();
      m_coreWebView.PostWebMessageAsJson(
          winrt::to_hstring(klyro::core::BuildTaskSnapshotJson(
              cmd.requestId, cmd.correlationId, /*isResponse=*/true, snap)));
    }
  }

  if (dispatch.taskCancelCommand.has_value()) {
    const auto &cmd = *dispatch.taskCancelCommand;
    m_taskEngine.CancelTask(cmd.taskId, cmd.reason);
    WakeTaskWorker();
    const auto snap = m_taskEngine.GetSnapshot();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildTaskSnapshotJson(
            cmd.requestId, cmd.correlationId, /*isResponse=*/true, snap)));
  }

  if (dispatch.taskEmergencyStopCommand.has_value()) {
    const auto &cmd = *dispatch.taskEmergencyStopCommand;
    TriggerEmergencyStop(cmd.reason, /*isResponse=*/true, cmd.requestId,
                         cmd.correlationId);
  }

  if (dispatch.taskListCommand.has_value()) {
    const auto &cmd = *dispatch.taskListCommand;
    const auto snap = m_taskEngine.GetSnapshot();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildTaskSnapshotJson(
            cmd.requestId, cmd.correlationId, /*isResponse=*/true, snap)));
  }

  if (dispatch.obsListWindowsCommand.has_value()) {
    const auto &cmd = *dispatch.obsListWindowsCommand;
    const auto windows =
        klyro::core::EnumerateEligibleWindows(m_hostInfo.processId, 40);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildObsWindowsJson(
            cmd.requestId, cmd.correlationId, windows)));
  }

  if (dispatch.obsInspectWindowCommand.has_value()) {
    const auto cmd = *dispatch.obsInspectWindowCommand;
    std::thread([weak = get_weak(), cmd]() {
      const auto tree = klyro::core::InspectWindowUia(cmd.hwnd, 4, 120, 2000);
      if (auto self = weak.get()) {
        self->PostJsonToUiThread(klyro::core::BuildObsTreeJson(
            cmd.requestId, cmd.correlationId, tree));
      }
    }).detach();
  }

  if (dispatch.obsHighlightRectCommand.has_value()) {
    const auto &cmd = *dispatch.obsHighlightRectCommand;
    const bool shown =
        cmd.label.empty()
            ? m_overlayWindow.ShowHighlight(cmd.rectPx, 2500)
            : m_overlayWindow.ShowGuidanceCue(
                  cmd.rectPx, winrt::to_hstring(cmd.label), 0, 5000);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildObsHighlightedJson(
            cmd.requestId, cmd.correlationId, shown)));
  }

  if (dispatch.obsCaptureWindowCommand.has_value()) {
    const auto cmd = *dispatch.obsCaptureWindowCommand;
    // Hide overlay before capture so it does not contaminate the screenshot.
    m_overlayWindow.Hide();
    std::thread([weak = get_weak(), cmd]() {
      const auto cap = klyro::core::CaptureWindowPngBase64(cmd.hwnd, 800);
      if (auto self = weak.get()) {
        self->PostJsonToUiThread(klyro::core::BuildObsCapturedJson(
            cmd.requestId, cmd.correlationId, cap));
      }
    }).detach();
  }

  if (dispatch.obsOcrWindowCommand.has_value()) {
    const auto cmd = *dispatch.obsOcrWindowCommand;
    m_overlayWindow.Hide();
    std::thread([weak = get_weak(), cmd]() {
      const auto ocr = klyro::core::RecognizeWindowTextOcr(cmd.hwnd);
      if (auto self = weak.get()) {
        self->PostJsonToUiThread(klyro::core::BuildObsOcrResultJson(
            cmd.requestId, cmd.correlationId, cmd.hwnd, ocr));
      }
    }).detach();
  }

  if (dispatch.scheduleListCommand.has_value()) {
    const auto &cmd = *dispatch.scheduleListCommand;
    const auto jobs = m_scheduler.ListJobs();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildScheduleSnapshotJson(
            cmd.requestId, cmd.correlationId, jobs)));
  }

  if (dispatch.scheduleUpsertCommand.has_value()) {
    const auto &cmd = *dispatch.scheduleUpsertCommand;
    const auto jobs = m_scheduler.UpsertJob(
        cmd.id, cmd.title, cmd.prompt, cmd.intervalMinutes, cmd.enabled,
        cmd.requireApprovalOnSensitive);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildScheduleSnapshotJson(
            cmd.requestId, cmd.correlationId, jobs)));
  }

  if (dispatch.scheduleToggleCommand.has_value()) {
    const auto &cmd = *dispatch.scheduleToggleCommand;
    const auto jobs = m_scheduler.ToggleJob(cmd.id, cmd.enabled);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildScheduleSnapshotJson(
            cmd.requestId, cmd.correlationId, jobs)));
  }

  if (dispatch.scheduleDeleteCommand.has_value()) {
    const auto &cmd = *dispatch.scheduleDeleteCommand;
    const auto jobs = m_scheduler.DeleteJob(cmd.id);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildScheduleSnapshotJson(
            cmd.requestId, cmd.correlationId, jobs)));
  }

  if (dispatch.setupGetStatusCommand.has_value()) {
    const auto &cmd = *dispatch.setupGetStatusCommand;
    StartSetupStatusProbe(cmd.requestId, cmd.correlationId,
                          /*isResponse=*/true);
  }

  if (dispatch.setupCompleteCommand.has_value()) {
    const auto &cmd = *dispatch.setupCompleteCommand;
    klyro::core::SaveFirstRunCompleted(klyro::core::DefaultSetupStatePath(),
                                       true);
    StartSetupStatusProbe(cmd.requestId, cmd.correlationId,
                          /*isResponse=*/true);
  }

  if (dispatch.modelsPullCommand.has_value()) {
    StartModelPull(*dispatch.modelsPullCommand);
  }

  if (dispatch.modelsPullCancelCommand.has_value()) {
    const auto &cmd = *dispatch.modelsPullCancelCommand;
    CancelActivePull(/*waitForJoin=*/false);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildModelsActionResultJson(
            cmd.requestId, cmd.correlationId, "pullCancel", true,
            "Model download cancellation requested.")));
  }

  if (dispatch.modelsDeleteCommand.has_value()) {
    const auto cmd = *dispatch.modelsDeleteCommand;
    std::thread([weak = get_weak(), cmd]() {
      auto self = weak.get();
      if (!self)
        return;
      const auto del = self->m_ollamaClient.DeleteModel(cmd.model);
      self->PostJsonToUiThread(klyro::core::BuildModelsActionResultJson(
          cmd.requestId, cmd.correlationId, "delete", del.ok,
          del.ok ? ("Deleted local model " + cmd.model + ".")
                 : del.errorMessage));
      const auto health = self->m_ollamaClient.CheckHealth();
      self->PostJsonToUiThread(klyro::core::BuildModelsListJson(
          "evt_models_after_delete", "evt_models_after_delete",
          /*isResponse=*/false, health));
    }).detach();
  }

  if (dispatch.modelsStartServiceCommand.has_value()) {
    const auto cmd = *dispatch.modelsStartServiceCommand;
    std::thread([weak = get_weak(), cmd]() {
      auto self = weak.get();
      if (!self)
        return;
      const auto hw = klyro::core::ProbeLocalHardware();
      std::string msg;
      const bool started = klyro::core::StartInstalledOllamaService(
          hw.ollamaExecutablePath, msg);
      klyro::core::ModelHealthResult health{};
      if (started) {
        // Poll up to 5 seconds while local Ollama binds 127.0.0.1:11434.
        for (int attempt = 0; attempt < 10; ++attempt) {
          ::Sleep(500);
          health = self->m_ollamaClient.CheckHealth();
          if (health.status !=
              klyro::core::ModelRuntimeStatus::ServiceStopped) {
            break;
          }
        }
      } else {
        health = self->m_ollamaClient.CheckHealth();
      }
      self->PostJsonToUiThread(klyro::core::BuildModelsActionResultJson(
          cmd.requestId, cmd.correlationId, "startService", started, msg));
      self->PostJsonToUiThread(klyro::core::BuildModelsListJson(
          "evt_models_after_start", "evt_models_after_start",
          /*isResponse=*/false, health));
    }).detach();
  }

  if (dispatch.memoryListCommand.has_value()) {
    const auto &cmd = *dispatch.memoryListCommand;
    const auto snap = m_memoryStore.List(cmd.query);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildMemorySnapshotJson(
            cmd.requestId, cmd.correlationId, snap)));
  }

  if (dispatch.memoryUpsertCommand.has_value()) {
    const auto &cmd = *dispatch.memoryUpsertCommand;
    const auto snap =
        m_memoryStore.Upsert(cmd.id, cmd.category, cmd.title, cmd.content);
    m_memoryStore.RecordDiagnostic(
        "info", "memory", "Upserted memory item in category " + cmd.category);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildMemorySnapshotJson(
            cmd.requestId, cmd.correlationId, snap)));
  }

  if (dispatch.memoryDeleteCommand.has_value()) {
    const auto &cmd = *dispatch.memoryDeleteCommand;
    const auto snap = m_memoryStore.Delete(cmd.id);
    m_memoryStore.RecordDiagnostic("info", "memory", "Deleted memory item.");
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildMemorySnapshotJson(
            cmd.requestId, cmd.correlationId, snap)));
  }

  if (dispatch.memoryWipeCommand.has_value()) {
    const auto &cmd = *dispatch.memoryWipeCommand;
    const auto snap = m_memoryStore.WipeAll();
    m_memoryStore.RecordDiagnostic("warn", "memory",
                                   "User wiped all local memories.");
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildMemorySnapshotJson(
            cmd.requestId, cmd.correlationId, snap)));
  }

  if (dispatch.memoryExportCommand.has_value()) {
    const auto &cmd = *dispatch.memoryExportCommand;
    const auto snap = m_memoryStore.List();
    const std::string json = m_memoryStore.ExportJson();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildMemoryExportedJson(
            cmd.requestId, cmd.correlationId, json, snap.totalCount)));
  }

  if (dispatch.diagnosticsExportCommand.has_value()) {
    const auto &cmd = *dispatch.diagnosticsExportCommand;
    const std::string json =
        m_memoryStore.ExportScrubbedDiagnosticsJson(m_hostInfo);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildDiagnosticsExportedJson(
            cmd.requestId, cmd.correlationId, json)));
  }

  if (dispatch.notchAnchorModeCommand.has_value()) {
    const auto &cmd = *dispatch.notchAnchorModeCommand;
    m_runtimeState.anchorMode = cmd.anchorMode;
    ApplyNotchState(m_runtimeState.notchState, m_lastExpandedHeightDip,
                    /*focusOnExpand=*/false, /*notifyFrontend=*/true,
                    cmd.requestId, cmd.correlationId);
  }

  if (dispatch.chatScreenContextCommand.has_value()) {
    const auto &cmd = *dispatch.chatScreenContextCommand;
    m_runtimeState.autoScreenContext = cmd.enabled;
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildAppStateResponseJson(
            cmd.requestId, cmd.correlationId, m_hostInfo, m_runtimeState)));
  }

  if (dispatch.chatDesktopControlCommand.has_value()) {
    const auto &cmd = *dispatch.chatDesktopControlCommand;
    m_runtimeState.desktopControlEnabled = cmd.enabled;
    m_desktopControlSession.SetEnabled(cmd.enabled);
    m_runtimeState.desktopControl = m_desktopControlSession.GetStatus();
    if (!cmd.enabled) {
      RemoveDesktopControlEscapeHook();
    }
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildDesktopControlStatusJson(
            cmd.requestId, cmd.correlationId, /*isResponse=*/true,
            m_runtimeState.desktopControl)));
  }

  if (dispatch.desktopControlStopCommand.has_value()) {
    const auto &cmd = *dispatch.desktopControlStopCommand;
    TriggerEmergencyStop(cmd.reason, /*isResponse=*/true, cmd.requestId,
                         cmd.correlationId);
  }

  if (dispatch.voiceStartCaptureCommand.has_value()) {
    const auto &cmd = *dispatch.voiceStartCaptureCommand;
    m_voiceEngine.StartCapture([weak = get_weak()](float level) {
      if (auto self = weak.get()) {
        bool expected = false;
        if (self->m_voiceLevelEmitPending.compare_exchange_strong(expected,
                                                                  true)) {
          auto dispatcher = self->DispatcherQueue();
          if (dispatcher) {
            dispatcher.TryEnqueue([weak, level]() {
              if (auto ui = weak.get()) {
                ui->m_voiceLevelEmitPending.store(false);
                auto status = ui->m_voiceEngine.Status();
                status.inputLevel = level;
                if (ui->m_coreWebView) {
                  ui->m_coreWebView.PostWebMessageAsJson(winrt::to_hstring(
                      klyro::core::BuildVoiceStatusJson("evt_voice_level",
                                                        "evt_voice_level",
                                                        false, status)));
                }
              }
            });
          } else {
            self->m_voiceLevelEmitPending.store(false);
          }
        }
      }
    });
    const auto status = m_voiceEngine.Status();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceStatusJson(
            cmd.requestId, cmd.correlationId, true, status)));
  }

  if (dispatch.voiceStopCaptureCommand.has_value()) {
    const auto cmd = *dispatch.voiceStopCaptureCommand;
    std::thread([weak = get_weak(), cmd]() {
      if (auto self = weak.get()) {
        const auto res = self->m_voiceEngine.StopCaptureAndTranscribe();
        self->PostJsonToUiThread(klyro::core::BuildVoiceTranscriptJson(
            cmd.requestId, cmd.correlationId, res));
        const auto status = self->m_voiceEngine.Status();
        self->PostJsonToUiThread(klyro::core::BuildVoiceStatusJson(
            "evt_voice_stopped", "evt_voice_stopped", false, status));
      }
    }).detach();
  }

  if (dispatch.voiceSpeakCommand.has_value()) {
    const auto &cmd = *dispatch.voiceSpeakCommand;
    m_voiceEngine.SpeakTextAsync(cmd.text);
    const auto status = m_voiceEngine.Status();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceStatusJson(
            cmd.requestId, cmd.correlationId, true, status)));
  }

  if (dispatch.voiceStopSpeakCommand.has_value()) {
    const auto &cmd = *dispatch.voiceStopSpeakCommand;
    m_voiceEngine.StopSpeaking();
    const auto status = m_voiceEngine.Status();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceStatusJson(
            cmd.requestId, cmd.correlationId, true, status)));
  }

  if (dispatch.voiceGetConfigCommand.has_value()) {
    const auto &cmd = *dispatch.voiceGetConfigCommand;
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceConfigJson(
            cmd.requestId, cmd.correlationId, m_voiceEngine.Config())));
  }

  if (dispatch.voiceConfigureCommand.has_value()) {
    const auto &cmd = *dispatch.voiceConfigureCommand;
    m_voiceEngine.ApplyConfig(cmd.config);
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceConfigJson(
            cmd.requestId, cmd.correlationId, m_voiceEngine.Config())));
  }

  if (dispatch.voiceListDevicesCommand.has_value()) {
    const auto &cmd = *dispatch.voiceListDevicesCommand;
    std::thread([weak = get_weak(), cmd]() {
      if (auto self = weak.get()) {
        const auto inputs = self->m_voiceEngine.ListDevices(true);
        const auto outputs = self->m_voiceEngine.ListDevices(false);
        self->PostJsonToUiThread(klyro::core::BuildVoiceDevicesJson(
            cmd.requestId, cmd.correlationId, inputs, outputs));
      }
    }).detach();
  }

  if (dispatch.voiceListModelsCommand.has_value()) {
    const auto &cmd = *dispatch.voiceListModelsCommand;
    std::thread([weak = get_weak(), cmd]() {
      if (auto self = weak.get()) {
        std::vector<klyro::core::VoiceModelInfo> models;
        klyro::core::VoiceHardwareCapabilities hw;
        self->m_voiceEngine.ListModels(models, hw);
        self->PostJsonToUiThread(klyro::core::BuildVoiceModelsJson(
            cmd.requestId, cmd.correlationId, models, hw));
      }
    }).detach();
  }

  if (dispatch.voiceDownloadModelCommand.has_value()) {
    const auto &cmd = *dispatch.voiceDownloadModelCommand;
    std::thread([weak = get_weak(), cmd]() {
      if (auto self = weak.get()) {
        std::string err;
        self->m_voiceEngine.DownloadModel(
            cmd.modelId,
            [weak](const klyro::core::VoiceModelProgress &prog) {
              if (auto s = weak.get()) {
                s->PostJsonToUiThread(
                    klyro::core::BuildVoiceModelProgressJson(prog));
              }
            },
            err);
        std::vector<klyro::core::VoiceModelInfo> models;
        klyro::core::VoiceHardwareCapabilities hw;
        self->m_voiceEngine.ListModels(models, hw);
        self->PostJsonToUiThread(klyro::core::BuildVoiceModelsJson(
            cmd.requestId, cmd.correlationId, models, hw));
      }
    }).detach();
  }

  if (dispatch.voiceDeleteModelCommand.has_value()) {
    const auto &cmd = *dispatch.voiceDeleteModelCommand;
    std::thread([weak = get_weak(), cmd]() {
      if (auto self = weak.get()) {
        self->m_voiceEngine.DeleteModel(cmd.modelId);
        std::vector<klyro::core::VoiceModelInfo> models;
        klyro::core::VoiceHardwareCapabilities hw;
        self->m_voiceEngine.ListModels(models, hw);
        self->PostJsonToUiThread(klyro::core::BuildVoiceModelsJson(
            cmd.requestId, cmd.correlationId, models, hw));
      }
    }).detach();
  }

  if (dispatch.voicePreviewCommand.has_value()) {
    const auto &cmd = *dispatch.voicePreviewCommand;
    m_voiceEngine.PreviewVoice(cmd.sampleText);
    const auto status = m_voiceEngine.Status();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceStatusJson(
            cmd.requestId, cmd.correlationId, true, status)));
  }

  if (dispatch.voiceSetMutedCommand.has_value()) {
    const auto &cmd = *dispatch.voiceSetMutedCommand;
    m_voiceEngine.SetMuted(cmd.muted);
    const auto status = m_voiceEngine.Status();
    m_coreWebView.PostWebMessageAsJson(
        winrt::to_hstring(klyro::core::BuildVoiceStatusJson(
            cmd.requestId, cmd.correlationId, true, status)));
  }

  if (m_selfTestMode && dispatch.selfTestReport.has_value()) {
    const bool originOk = klyro::core::IsAllowedBridgeOrigin(source);
    const auto &report = *dispatch.selfTestReport;
    const bool overallOk = report.passed && report.nonceMatched && originOk;
    FinishSelfTest(overallOk, report.nonceMatched, originOk, report.detail,
                   report.correlationId, overallOk ? 0 : 2);
  }
}

void MainWindow::StartSetupStatusProbe(std::string requestId,
                                       std::string correlationId,
                                       bool isResponse) {
  if (m_setupProbeWorker.joinable()) {
    m_setupProbeWorker.join();
  }
  m_setupProbeWorker = std::thread([weak = get_weak(), requestId = std::move(requestId),
               correlationId = std::move(correlationId), isResponse]() {
    auto self = weak.get();
    if (!self)
      return;
    const auto hw = klyro::core::ProbeLocalHardware();
    const auto recs = klyro::core::RecommendModelsForHardware(hw);
    const auto health = self->m_ollamaClient.CheckHealth();
    const bool completed = klyro::core::LoadFirstRunCompleted(
        klyro::core::DefaultSetupStatePath());
    const std::string json = klyro::core::BuildSetupStatusJson(
        requestId, correlationId, isResponse, hw, recs, health, completed);
    self->PostJsonToUiThread(json);
  });
}

void MainWindow::CancelActivePull(bool waitForJoin) {
  m_pullCancelFlag.store(true, std::memory_order_release);
  m_ollamaClient.CancelActivePull();
  if (waitForJoin && m_pullWorker.joinable()) {
    m_pullWorker.join();
  }
}

void MainWindow::StartModelPull(klyro::core::ModelsPullCommand cmd) {
  CancelActivePull(/*waitForJoin=*/true);
  m_pullCancelFlag.store(false, std::memory_order_release);

  m_coreWebView.PostWebMessageAsJson(
      winrt::to_hstring(klyro::core::BuildModelsActionResultJson(
          cmd.requestId, cmd.correlationId, "pull", true,
          "Started pulling " + cmd.model + " from local Ollama.")));

  m_pullWorker = std::thread([weak = get_weak(), model = cmd.model]() {
    auto self = weak.get();
    if (!self)
      return;
    const auto res = self->m_ollamaClient.PullModel(
        model, self->m_pullCancelFlag,
        [weak, model](const klyro::core::ModelPullProgress &prog) {
          if (auto s = weak.get()) {
            s->PostJsonToUiThread(klyro::core::BuildModelsPullProgressJson(
                model, prog.status, prog.completedBytes, prog.totalBytes,
                prog.done, prog.errorMessage));
          }
        });
    if (auto s = weak.get()) {
      if (res.cancelled) {
        s->PostJsonToUiThread(klyro::core::BuildModelsPullProgressJson(
            model, "cancelled", 0, 0, true, "Download cancelled by user."));
      } else if (!res.ok) {
        s->PostJsonToUiThread(klyro::core::BuildModelsPullProgressJson(
            model, "error", 0, 0, true,
            res.errorMessage.empty() ? "Model pull failed."
                                     : res.errorMessage));
      } else {
        const auto health = s->m_ollamaClient.CheckHealth();
        s->PostJsonToUiThread(klyro::core::BuildModelsListJson(
            "evt_models_after_pull", "evt_models_after_pull",
            /*isResponse=*/false, health));
      }
    }
  });
}

void MainWindow::FinishSelfTest(bool passed, bool nonceMatched,
                                bool offlineOriginVerified,
                                std::string const &detail,
                                std::string const &correlationId,
                                int exitCode) {
  if (m_selfTestCompleted) {
    return;
  }
  m_selfTestCompleted = true;
  m_allowQuit = true;

  if (m_selfTestWatchdog) {
    m_selfTestWatchdog.Stop();
  }

  if (!m_selfTestReportPath.empty()) {
    klyro::core::SelfTestReport report{};
    report.passed = passed;
    report.nonceMatched = nonceMatched;
    report.detail = detail;
    report.correlationId = correlationId;

    const std::string json = klyro::core::BuildSelfTestSummaryJson(
        report, m_hostInfo, offlineOriginVerified);
    std::ofstream out(m_selfTestReportPath, std::ios::binary | std::ios::trunc);
    if (out.is_open()) {
      out.write(json.data(), static_cast<std::streamsize>(json.size()));
      out.flush();
    }
  }

  App::SetExitCode(exitCode);
  this->Close();
}

} // namespace winrt::KlyroUI::implementation
