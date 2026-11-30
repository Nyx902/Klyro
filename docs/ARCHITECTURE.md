# Klyro Architecture

## Process & Boundary Model (Target V1 + Current Milestone 0)

| Component | Target V1 Responsibility | Milestone 0 Status |
|---|---|---|
| `Klyro.UI` (`src/native/shell`) | WinUI 3 HWND host, notch/tray/hotkey management, strict WebView2 host | Implemented: unpackaged WinUI 3 window, local virtual-host WebView2, strict origin/navigation guards, typed bridge |
| `Klyro.Core` (`src/native/core`) | Pure C++20 protocol validation, origin policy, system info, shared contracts | Implemented: protocol v1 validation/dispatch, strict origin checker, Windows build probe |
| `src/frontend` | Local React + TypeScript + Vite UI bundle | Implemented: Milestone 0 dark-theme shell, typed WebView2 bridge client, live round-trip verification UI |
| `Klyro.Agent` | Long-lived C++20 task queue, planner, local Ollama adapter, SQLite store | Planned (Milestones 2, 3, 7) |
| `Klyro.Tools` | Restricted capability broker (UIA, capture, input, files, processes) | Planned (Milestones 3, 4, 5) |
| `Klyro.Overlay` | Transparent click-through annotation/highlight host | Planned (Milestone 4) |

## Dependency Direction

1. `src/frontend` knows only typed JSON messages defined in `src/contracts/protocol.schema.json`. It cannot invoke arbitrary native or Win32 functions.
2. `Klyro.Core` has zero dependency on WinUI XAML or WebView2 controls and is tested directly by `Klyro.Core.Tests`.
3. `Klyro.UI` hosts WebView2 using `SetVirtualHostNameToFolderMapping` to map `https://app.klyro.local/` directly to the local `frontend-dist` directory next to `Klyro.UI.exe` with `CoreWebView2HostResourceAccessKind::Deny`.
4. Navigation outside `https://app.klyro.local/`, popup windows (`NewWindowRequested`), and web messages from any other origin are blocked natively.

## Platform API Notes

- **WinUI 3 Unpackaged Self-Contained Deployment**: Configured via `<WindowsPackageType>None</WindowsPackageType>` and `<WindowsAppSDKSelfContained>true</WindowsAppSDKSelfContained>` (Windows App SDK 1.7). This bundles the Windows App Runtime payload alongside `Klyro.UI.exe` so the binary runs cleanly on Windows 11 x64 without requiring a pre-installed matching DDLM MSIX framework package. Reference: https://learn.microsoft.com/windows/apps/windows-app-sdk/deploy-unpackaged-apps
- **WebView2 Runtime**: Uses the Evergreen Microsoft Edge WebView2 Runtime present on Windows 11 (`CoreWebView2`), isolated with a dedicated local user-data folder under `%LOCALAPPDATA%\Klyro\WebView2`. Reference: https://learn.microsoft.com/microsoft-edge/webview2/get-started/winui
