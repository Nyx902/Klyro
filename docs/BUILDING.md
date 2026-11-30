# Building & Testing Klyro

## Build System Choice

Klyro uses **one unified MSBuild solution (`Klyro.sln`)** for all native `C++20` / `C++/WinRT` / WinUI 3 targets, paired with **Vite + React + TypeScript** (`npm` with lockfile) for the local embedded frontend. We deliberately avoided splitting the native build across a half-configured CMake + MSBuild setup because WinUI 3 XAML compilation, MIDLRT, C++/WinRT projection generation, PRI packaging, and Windows App SDK self-contained deployment are officially supported through MSBuild.

## Pinned Versions (Milestone 0)

- Target OS: Windows 11 x64 (`WindowsTargetPlatformVersion = 10.0.22621.0`)
- MSVC Toolset: `v145` on Visual Studio 2026 (`VisualStudioVersion=18.0`), `v143` on Visual Studio 2022 (`VisualStudioVersion=17.0`)
- `Microsoft.WindowsAppSDK`: `1.7.260224002` (unpackaged, self-contained)
- `Microsoft.Web.WebView2`: `1.0.2903.40`
- `Microsoft.Windows.CppWinRT`: `2.0.240405.15`
- `Microsoft.Windows.SDK.BuildTools`: `10.0.22621.756`

## Commands

```powershell
# Validate toolchain prerequisites without modifying system state
.\scripts\bootstrap.ps1

# Build frontend (Vite) -> copy into native staging -> MSBuild restore & compile x64 Debug
.\scripts\build.ps1 -Configuration Debug

# Run Vitest (frontend) + Klyro.Core.Tests (native C++20) + live Klyro.UI --self-test-bridge
.\scripts\test.ps1 -Configuration Debug

# Run Release build, full Release tests, ZIP packaging & clean-folder RC bridge self-test
.\scripts\package-release.ps1

# Optional live integration check against running local Ollama (127.0.0.1:11434) and real Windows 11 UIA/OCR/Notepad
.\bin\x64\Release\Klyro.Core.Tests\Klyro.Core.Tests.exe --live-e2e
```

## Runtime Dependencies Distinction

- **Windows App SDK Runtime**: Bundled locally in `bin\x64\<Configuration>\Klyro.UI\` via `WindowsAppSDKSelfContained=true` (so the folder is a multi-file deployment directory, NOT a single standalone `.exe`).
- **Windows Inbox SQLite (`winsqlite3`)**: Linked via Windows SDK `10.0.22621.0` (`winsqlite3.lib`) and loaded from the Windows 11 OS inbox `C:\Windows\System32\winsqlite3.dll` (zero external SQLite DLLs bundled).
- **WebView2 Runtime**: Provided by Windows 11's Evergreen Microsoft Edge WebView2 Runtime (validated by `bootstrap.ps1` and, in Milestone 8, by the installer bootstrapper).
- **Frontend Assets**: Built offline into `src/frontend/dist` and copied to `bin\x64\<Configuration>\Klyro.UI\frontend-dist`. Zero network calls are made during launch.
- **License Clean-Room Policy**: Klyro links zero GPL-3.0 libraries (`uia-agent` is strictly `REFERENCE ONLY`).
