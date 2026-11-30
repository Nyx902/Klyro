# Klyro

Private, local-first Windows 11 AI desktop agent.

> **Status**: Milestone 0 (Repository, Native WinUI 3 + WebView2 Shell, and Typed Bridge Foundation).  
> Klyro is closed-source personal software. See [LICENSE-NOTICE.md](LICENSE-NOTICE.md) and [PRIVATE-DEVELOPMENT.md](PRIVATE-DEVELOPMENT.md).

## Architecture Overview

- **Native Shell (`src/native/shell`, `Klyro.UI`)**: Unpackaged self-contained Windows App SDK 1.7 + WinUI 3 (`C++20` / `C++/WinRT`) desktop application hosting Microsoft Edge WebView2.
- **Native Core (`src/native/core`, `Klyro.Core`)**: UI-independent `C++20` library enforcing bridge origin rules, payload size limits, and typed protocol parsing/dispatch.
- **Embedded Frontend (`src/frontend`)**: Strict TypeScript + React 19 + Vite bundle packaged locally alongside `Klyro.UI.exe` and served offline via WebView2 virtual host mapping (`https://app.klyro.local/`).
- **Contracts (`src/contracts`)**: Versioned JSON Schema definitions shared between native and frontend boundaries.

## Prerequisites (Windows 11 x64)

- Windows 11 (64-bit, build 22621+)
- Visual Studio 2022 or Visual Studio 2026 with **Desktop development with C++**, MSVC `v143` toolset, and Windows 11 SDK (`10.0.22621.0`+)
- Microsoft Edge WebView2 Runtime (built into Windows 11)
- Node.js LTS + `npm`

## Quick Start

```powershell
# 1. Validate workstation prerequisites (non-destructive check)
.\scripts\bootstrap.ps1

# 2. Build frontend assets and native x64 Debug solution
.\scripts\build.ps1 -Configuration Debug

# 3. Run frontend unit tests, native C++ unit tests, and live WebView2 <-> Native bridge self-test
.\scripts\test.ps1 -Configuration Debug
```

## Platform Documentation References

- WinUI 3 WebView2 control: https://learn.microsoft.com/windows/apps/develop/ui/controls/webview2
- WebView2 getting started with WinUI: https://learn.microsoft.com/microsoft-edge/webview2/get-started/winui
- Unpackaged WinUI 3 apps: https://learn.microsoft.com/windows/apps/package-and-deploy/unpackage-winui-app
- Windows App SDK unpackaged self-contained deployment: https://learn.microsoft.com/windows/apps/windows-app-sdk/deploy-unpackaged-apps

## Further Reading

- [Architecture](docs/ARCHITECTURE.md)
- [Building](docs/BUILDING.md)
- [Engineering Decisions](docs/DECISIONS.md)
- [Roadmap & Unimplemented Areas](docs/ROADMAP.md)
