# Klyro V1 Private Release Candidate Checklist (`1.0.0-rc.1`)

## Governance & Privacy Invariants
- Private, closed-source personal Windows 11 build (`PRIVATE-DEVELOPMENT.md`, `LICENSE-NOTICE.md`).
- Zero billing, accounts, subscriptions, paywalls, activation keys, or cloud telemetry.
- Offline local WebView2 bundle served exclusively from `https://app.klyro.local/` with CSP `connect-src 'none'`.
- Launch on Windows login is **disabled by default**.
- Updates are **never** auto-installed; manifests require HTTPS URLs and 64-char SHA-256 verification before any user-approved installation.

## Documented Windows 11 Dependencies
1. **Windows 11 x64** (tested on Build `26300`).
2. **Evergreen WebView2 Runtime** (pre-installed on Windows 11).
3. **Windows App SDK 1.7 Runtime**: bundled self-contained inside the release package (no separate DDLM installation required).
4. **Local Ollama** *(optional for offline UI; required for local LLM chat & model pulls)*: user-consented local service at `http://127.0.0.1:11434`.

## Packaging & Verification Steps
1. Run `.\scripts\build.ps1 -Configuration Debug` and `.\scripts\test.ps1 -Configuration Debug`.
2. Run `.\scripts\package-release.ps1` which executes:
   - `Release|x64` full build (Vite + MSBuild C++20/WinUI 3)
   - `Release|x64` full test suite (Vitest, `Klyro.Core.Tests.exe`, live `Klyro.UI.exe --self-test-bridge`)
   - Self-contained archive creation (`dist\Klyro-1.0.0-rc.1-win-x64.zip`) + SHA-256 manifest (`dist\Klyro-1.0.0-rc.1-manifest.json`)
   - Clean-folder extraction to `%TEMP%` and live `Klyro.UI.exe --self-test-bridge` execution outside `bin\`.
3. To install locally for personal use:
   ```powershell
   .\scripts\install-local.ps1 -ArchivePath .\dist\Klyro-1.0.0-rc.1-win-x64.zip -ManifestPath .\dist\Klyro-1.0.0-rc.1-manifest.json
   ```
