# Klyro Verification & Test Report

All checks listed below were executed after the final source edit on **Windows 11 x64 (`OS Build 10.0.26300`)**.

## 1. Debug|x64 Build & Test Suite

Command:
```powershell
.\scripts\build.ps1 -Configuration Debug
.\scripts\test.ps1 -Configuration Debug
```

Observed Results:
- **Frontend (`tsc --noEmit` + `vite build` + `vitest run`)**: `3` test files passed, `11/11` tests passed (`i18n.test.ts`: 2, `fixtureTimeline.test.ts`: 2, `bridge.test.ts`: 7).
- **Native C++20 Unit & Contract Suite (`Klyro.Core.Tests.exe`)**: `[PASS] All Klyro.Core C++20 unit & protocol contract tests passed.`
- **Live WinUI 3 + WebView2 Offline Round-Trip (`Klyro.UI.exe --self-test-bridge`)**: `PASSED` (`PID 24116`, `passed=true`, `nonceMatched=true`, `offlineOriginVerified=true`, `deploymentMode=unpackaged-self-contained`).

## 2. Release|x64 Build, Test Suite & Packaging Status

- **`Klyro.Core.lib` & `Klyro.Core.Tests.exe` (`Release|x64`)**: Compiled cleanly after the latest edits; `Klyro.Core.Tests.exe` (`Release|x64`) passed `[PASS] All Klyro.Core C++20 unit & protocol contract tests passed.`
- **`Klyro.UI.exe` (`Release|x64` link / `package-release.ps1`)**: Latest link stopped with `LNK1104` because an interactive instance of `bin\x64\Release\Klyro.UI\Klyro.UI.exe` (`PID 5980`) is currently running and holding an exclusive file lock. Close `Klyro.UI.exe` and re-run `.\scripts\package-release.ps1` to refresh `dist\Klyro-1.0.0-rc.1-win-x64.zip`. (Previously built RC archive `25162447 bytes` was verified prior to the final Notepad/default-model patch.)

## 3. Live Windows 11 & Local Ollama End-to-End Verification

Command:
```powershell
.\bin\x64\Release\Klyro.Core.Tests\Klyro.Core.Tests.exe --live-e2e
```

Observed Results:
- **Local Ollama (`/api/show` capability probe on `127.0.0.1:11434`)**:
  - `qwen2.5vl:7b`: `vision=1`, `tools=0`, `thinking=0`, `ctx=128000`
  - `gpt-oss:20b`: `vision=0`, `tools=1`, `thinking=1`, `ctx=131072`
- **Live Hebrew Notepad Tool Call (`gpt-oss:20b`)**: Prompt `"תיפתח NOTEPAD ותכתוב שם סתם דברים"` returned `completed=1`, `toolCalls=1`, `first=launch_application({"target":"notepad"})`.
- **Live Loopback Streaming (`qwen2.5vl:7b`)**: Returned `[KLYRO_READY]` in `8929ms`.
- **Live Mid-Stream Cancellation**: `cancelled=1`, `completed=0`.
- **Real Windows 11 `notepad.exe` Automation Pipeline**:
  - Enumerated desktop window (`1` visible target), UIA inspected `76` nodes, built `34` Set-of-Mark (`SoM`) tags, captured `960x502` annotated PNG, executed `Windows.Media.Ocr` (`ocrOk=1`, `ocrChars=212`), verified `minimize`/`restore` via `SetWindowStateUia`, and closed temporary window & temp file cleanly.
- **Isolated `winsqlite3` & `TaskEngine` Security Broker**:
  - Persisted memory and `ExperienceTrace` across DB reopen.
  - Confirmed `R3` action remained blocked pending matching SHA-256 approval digest (wrong digest rejected), `R4`/unknown operation denied fail-closed.
- Overall: `[PASS] All Klyro Live Windows 11 & Ollama E2E checks passed.`
