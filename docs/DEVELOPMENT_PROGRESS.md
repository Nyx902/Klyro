# Klyro Development Progress & Integration Roadmap Tracker

## Master Baseline Status
- `Klyro_Master_Development_Prompt.txt`: Not found in workspace or user folders; operating from authoritative prompt requirements + repository ADRs (`ADR-0001`–`ADR-0020`).
- **Pre-Integration Baseline (M0–M9):** Verified passing prior to integration edits (`scripts\test.ps1 -Configuration Debug`: 11/11 frontend Vitest tests, all `Klyro.Core.Tests`, live `Klyro.UI.exe --self-test-bridge` on Windows 11 Build `26300`).

---

## Vertical Integration Plan & Status

| Phase / Slice | Scope | Key Deliverables | Status |
|---|---|---|---|
| **Phase 1: Repo Audit & Architecture Contracts** | Clone/audit 6 repos, license checks, sync `protocol.schema.json`, add ADRs & security/audit docs | `OPEN_SOURCE_AUDIT.md`, `INTEGRATION_MATRIX.md`, `THIRD_PARTY_COMPONENTS.md`, `SECURITY.md`, `protocol.schema.json`, `DECISIONS.md` | **Done** |
| **Slice A: ActionParser & Ollama Capability Upgrade** | C++20 `ActionParser` (UI-TARS `[0,1000]` + multi-format VLM parser), `/api/show` probing, `:cloud` exclusion, dynamic `num_ctx`, native `tools`/`tool_calls` support | `ActionParser.h/.cpp`, `OllamaClient.h/.cpp`, unit tests | **Done** |
| **Slice B: WinRT OCR, SoM, UIA Hardening & Input Extensions** | Built-in `Windows.Media.Ocr`, Set-of-Mark bitmap overlays, `HasVisiblePixels` black-frame detection, UIA noise/UWP/RuntimeId/`SessionIds`/window-state ops, `DragPointScoped` & `press_hotkey` | `OcrEngine.h/.cpp`, `ScreenCapture.cpp`, `UiaAdapter.cpp`, `InputDriver.cpp`, unit + Win32 tests | **Done** |
| **Slice C: Unified Agent Orchestrator, `TaskEngine` Wiring & Brokered MCP** | Real tool-calling `AgentOrchestrator` (`Host`/`App` pattern, `StuckType`, `RetryPolicy`, `MutationGate`), `TaskEngine` `R0`-`R4` approval gating for ALL real computer actions, stdio `McpBroker` | `AgentOrchestrator.h/.cpp`, `McpBroker.h/.cpp`, `TaskEngine.cpp`, `MainWindow.xaml.cpp` | **Done** |
| **Slice D: `winsqlite3` Memory, `ExperienceStore` & Local `Scheduler`** | Native Windows `winsqlite3` persistence for conversations, task history, memory, control vocab, experience traces, and safe scheduled routines | `MemoryStore.cpp`, `Scheduler.h/.cpp`, unit/persistence tests | **Done** |
| **Slice E: Premium Dark Notch UI, Attachments, Design System & Visual Overlays** | `KLYRO_DESIGN_SYSTEM.md`, explicit notch state machine + spring/motion transitions, real vision attachment forwarding, `/api/show` model capability pills, schedule & MCP panels, `OverlayWindow` arrows/badges | `src/frontend/src/**`, `OverlayWindow.cpp`, `BridgeProtocol.cpp`, `protocol.schema.json` | **Done** |
| **Slice F: Full E2E Windows 11 Verification & Release Candidate** | Live Ollama `qwen2.5vl:7b` / `gpt-oss:20b` E2E runs, Notepad automation/OCR/SoM, `R3` SHA-256 approval gating, Debug/Release builds + `package-release.ps1` RC verification | `docs/TESTING.md`, `docs/BUILDING.md`, `LICENSE-NOTICE.md` | **Done** |
