# Klyro Implementation Roadmap

## Completed Milestones
- **Milestone 0 — Repository and Build** *(Verified Complete — 2026-11-23)*
  - Private closed-source repository initialized locally with strict `.gitignore`, pinned MSBuild/NuGet/npm versions, and documented build scripts (`scripts/bootstrap.ps1`, `scripts/build.ps1`, `scripts/test.ps1`).
  - Unpackaged self-contained WinUI 3 (`C++20` / `C++/WinRT`) window hosting offline local React + TypeScript + Vite bundle over WebView2 virtual host `https://app.klyro.local/` with CSP `connect-src 'none'` and native origin/navigation guards.
  - Typed protocol v1 (`src/contracts/protocol.schema.json`) validated in `Klyro.Core` (C++20 unit tests), `src/frontend` (Vitest contract tests), and live `Klyro.UI --self-test-bridge` round-trip in both `Debug|x64` and `Release|x64`.
- **Milestone 1 — Notch Experience** *(Verified Complete — 2026-11-23)*
  - Borderless, rounded, always-on-top primary-monitor work-area notch with collapsed/expanded/hidden native transitions, DPI/display change re-clamping (`NotchGeometry.h/.cpp`), system tray menu, customizable global hotkey (`Alt+Shift+K`) with collision rollback, and safe hide-on-close preserving drafts.
  - Dark-theme React notch UI with spring transitions, `prefers-reduced-motion` support, morphing multiline prompt, honest empty Model Picker backed by `app.state`, Effort selector, local image attachment tray + Escape-dismissible preview modal, Thinking/Plan shimmer row, deterministic Milestone 1 fixture timeline, and complete English (`en-US`) + Hebrew (`he-IL`, RTL) localization.
- **Milestone 2 — Local AI Connection** *(Verified Complete — 2026-11-23)*
  - Native C++20 WinHTTP loopback `OllamaClient` behind `ILocalModelEngine` (`/api/version`, `/api/tags`, streamed NDJSON `/api/chat`, effort → `options` mapping, finite timeouts, and immediate `WinHttpCloseHandle` cancellation).
  - Protocol v1 extended with `models.refresh`, `models.list`, `chat.send`, `chat.started`, `chat.delta`, `chat.completed`, `chat.cancel`, `chat.cancelled`, and `chat.error`.
  - Real Model Picker (listing only actual installed Ollama models with size/parameter metadata), streamed `ChatThread` view with live Stop button, and honest `Ollama Stopped` / `No Models Installed` states in English & Hebrew. Verified via loopback mock-server WinHTTP integration tests + `Debug|x64` and `Release|x64` full test gates.
- **Milestone 3 — Task Core and Approvals** *(Verified Complete — 2026-11-23)*
  - Native C++20 `TaskEngine` with atomic durable queue (`task_queue.json`, restart reconciliation without replay), single active execution lease, fail-closed `R0`–`R4` policy classifier, CNG SHA-256 `previewDigest` approval challenges with TTL, and independent native Emergency Stop (`Alt+Shift+X` global hotkey + tray + UI button).
  - Protocol v1 extended with `task.submit`, `task.approve`, `task.cancel`, `task.emergencyStop`, `task.list`, and authoritative `task.snapshot`.
  - Accessible `ApprovalCard` and `TaskQueuePanel` in English & Hebrew (RTL) verified against native fixture tool tasks + `Debug|x64` and `Release|x64` full test gates.
- **Milestone 4 — Real Windows Observation** *(Verified Complete — 2026-11-23)*
  - Real Windows 11 window enumeration (`EnumWindows` excluding cloaked/self windows), COM UI Automation tree inspection with depth/node/time caps and password-field redaction/write-blocking, `InvokePattern` / `TogglePattern` / `ValuePattern` with read-back postcondition verification (`UiaAdapter.h/.cpp`).
  - Task-scoped in-memory PNG window capture via `PrintWindow` + WIC (`ScreenCapture.h/.cpp`) with zero disk persistence and automatic overlay hide before capture.
  - Transparent click-through layered highlight `OverlayWindow` + React `ObservePanel` tab (English & Hebrew RTL), verified end-to-end against a real Win32 `KlyroAutomationFixture` window in `Klyro.Core.Tests`.
- **Milestone 5 — Real Computer Use** *(Verified Complete — 2026-11-23)*
  - Canonical root-scoped `FileBroker` (`FileBroker.h/.cpp`) with traversal & restricted system/browser/credential path blocking, overwrite gating, atomic temp-file writes with CNG SHA-256 read-back verification, move/rename, and bounded text search.
  - Non-shell `ProcessBroker` (`ProcessBroker.h/.cpp`) using `CreateProcessW` quoted argument arrays, 64 KiB capped pipe capture, finite timeouts, and immediate cancellation via `TerminateProcess`.
  - Safe `InputDriver` (`InputDriver.h/.cpp`) with `SendInput` click/Unicode-type/scroll/focus, PID verification, geometry-drift refusal, and user-interference detection (`GetLastInputInfo` + cursor delta).
  - Verified via 3 end-to-end computer-use workflows + geometry-drift and real Win32 UIA/capture tests in `Klyro.Core.Tests`, plus full `Debug|x64` and `Release|x64` build and live WebView2 bridge self-tests.
- **Milestone 6 — First Run and Model Manager** *(Verified Complete — 2026-11-23)*
  - Native Windows 11 hardware probe (`HardwareProbe.h/.cpp`: CPU, RAM, DXGI discrete GPU/VRAM, `%LOCALAPPDATA%` free disk, local `ollama.exe` detection) + deterministic 4-tier Hebrew/English & vision model recommendation engine + local `setup_state.json` persistence.
  - Loopback-only `OllamaClient::PullModel` (streamed NDJSON progress + immediate cancellation) and `OllamaClient::DeleteModel`, plus consent-gated `models.startService`.
  - Protocol v1 extended with `setup.getStatus`, `setup.complete`, `models.pull`, `models.pullCancel`, `models.delete`, `models.startService`, `setup.status`, `models.pullProgress`, and `models.actionResult` (fail-closed if `consentConfirmed !== true`).
  - Bilingual English & Hebrew (RTL) `ModelManagerPanel` tab with hardware summary, recommendations, manual model tag pull, inline consent confirmation, live download progress/cancel, and installed model removal.
- **Milestone 7 — Local Memory and Polish** *(Verified Complete — 2026-11-23)*
  - Atomic crash-recovering local `MemoryStore` (`MemoryStore.h/.cpp`, `%LOCALAPPDATA%\Klyro\memory_store.json`) with UTF-8 Hebrew/English CRUD, case-insensitive search, JSON export, confirmed full wipe, and corrupt-file quarantine recovery (`.corrupt.bak`).
  - Local diagnostic event buffer with `ScrubSensitiveText` redacting Bearer tokens, `sk-...` keys, `password=`/`token=` values, and Windows user profile paths (`\Users\<redacted>`).
  - Protocol v1 extended with `memory.list`, `memory.upsert`, `memory.delete`, `memory.wipe` (fail-closed without `confirmWipe: true`), `memory.export`, and `diagnostics.export`.
  - Bilingual English & Hebrew (RTL) `MemoryPanel` tab with search, inline add/edit/delete, JSON export preview, two-step wipe confirmation, and scrubbed diagnostics export.
- **Milestone 8 — Private Release Candidate (`1.0.0-rc.1`)** *(Verified Complete — 2026-11-23)*
  - Native `UpdateChecker` (`UpdateChecker.h/.cpp`) with SemVer comparison, HTTPS-only + 64-char SHA-256 manifest validation, and Windows CNG file SHA-256 verification (zero auto-install).
  - Self-contained private release bundler (`scripts/package-release.ps1`) + SHA-256-verified per-user installer (`scripts/install-local.ps1`, launch-on-login disabled by default) + `docs/RELEASE-CHECKLIST.md`.
  - End-to-end verified in `Debug|x64`, `Release|x64`, and clean-directory extracted RC bundle execution (`Klyro.UI.exe --self-test-bridge` outside `bin\`).
- **Milestone 9 — Cursor Companion, Screen-Aware Guidance, Local Voice & Matte Grid Theme** *(Implemented — 2026-11-23)*
  - Cursor-anchored floating companion geometry (`ComputeCursorAnchoredRectPx`) + multi-monitor cursor tracking in `MainWindow.xaml.cpp`.
  - Instant `autoScreenContext` screen + UIA capture on chat prompts + `OverlayWindow::ShowGuidanceCue` spotlight ring, arrow, and window-tracking tooltip.
  - Native `VoiceEngine` (`waveIn` 16kHz PCM capture, optional local `whisper-cli.exe` ASR, Windows SAPI `ISpVoice` TTS) exposed via Protocol v1 (`notch.setAnchorMode`, `chat.setScreenContext`, `voice.*`).
  - Matte black-to-gray vertical gradient with subtle CSS grid background, proactive suggestion cards (`Do it` / `Nah`), and next-step follow-up pills.

## Post-V1 Backlog (Out of V1 Scope)
- **Post-V1**: Wake phrase (`Hey Klyro`), recurring schedules, `llama.cpp` adapter.

## Open-Source Integration & Production Hardening Roadmap (Completed)
- **Milestone 10 (ActionParser & Ollama Capabilities):** *(Verified Complete — 2026-11-24)* — Multi-format visual parser (`UI-TARS` Apache-2.0 port), `/api/show` probing, `:cloud` tag exclusion, dynamic `num_ctx`, native `tools`/`tool_calls`.
- **Milestone 11 (Native OCR, SoM & UIA/Input Hardening):** *(Verified Complete — 2026-11-24)* — Built-in `Windows.Media.Ocr`, Set-of-Mark image overlays, black-frame fallback (`ControlPhotographer`), noise/UWP filtering, `SessionIds`, `drag` + combo hotkeys.
- **Milestone 12 (Unified Agent Orchestrator & Brokered MCP):** *(Verified Complete — 2026-11-24)* — `Host`/`App` hierarchical orchestration, `StuckType` loop detection, `RetryPolicy`, rolling rate limit & app allowlist, `R3` approval gating for real computer actions, stdio `McpBroker`.
- **Milestone 13 (`winsqlite3` Memory, Experience & Local Scheduler):** *(Verified Complete — 2026-11-24)* — Windows inbox SQLite storage, `ExperienceStore` traces/vocab, safe local recurring schedules.
- **Milestone 14 (Notch State Choreography, Attachments & Guidance Overlays):** *(Verified Complete — 2026-11-24)* — `KLYRO_DESIGN_SYSTEM.md`, spring transitions, real vision attachment forwarding, model capability badges, visual arrow/box/badge overlays.
- **Milestone 15 (Windows 11 Real E2E Verification & Release Candidate):** *(Verified Complete — 2026-11-24)* — Live Ollama + Notepad + approval/cancellation E2E validation, Release packaging (`package-release.ps1`).

- **Milestone 16 (Advanced Human-Like Voice System):** *(Verified Complete — 2026-11-24)* — Native WASAPI audio engine with SPSC ring buffers, NLMS AEC, device hotplug, real 16-band waveform; `SpeechProcessor` Markdown/number/currency/URL normalizer & streaming phrase segmenter; managed Python worker (`Silero VAD`, `Faster-Whisper`, `Kokoro 82M` default TTS, optional `Chatterbox Multilingual`); continuous & push-to-talk turn management with barge-in; `VoicePanel` & `VoiceWaveform` UI; `VOICE_ARCHITECTURE.md`.

- **Milestone 17 (User-Approved Desktop Control Mode):** *(Implemented — 2026-11-24)* — Separate local tool layer (`DesktopControlSession.h/.cpp`) off by default, explicit `R3_Sensitive` goal/target approval gate, UIA-first with `SendInput` fallback, per-monitor DPI & foreground-window recheck before every action (stopping on focus change or ambiguous targets), password/payment/secure-desktop/elevated-window/final-action blocking, global `Escape` hook + visible control indicator with Stop button in Notch UI, voice narration integration, and v1 scoping to Notepad / test window.
  - *(Polish — 2026-11-25)*: Wired `obs.ocrWindow` and `schedule.*` bridge handlers in `MainWindow.xaml.cpp`; fixed startup `app.state` vs `models.list` race condition; enabled prompt action-orb microphone toggle; added inline `ApprovalCard` and quick `Start Ollama` button in `ChatThread`; and added persisted `en-US` / `he-IL` language switcher in `SettingsPopover`.
