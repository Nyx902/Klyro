# Klyro Coding Agent Rules

1. Inspect existing repository state before modifying files; report verified build/test results only.
2. Preserve strict layer separation:
   - `src/frontend` communicates only through versioned typed bridge contracts (`src/contracts/protocol.schema.json`).
   - `src/native/core` must not depend on WinUI XAML or WebView2 UI controls.
   - WebView2 must never expose an untyped or arbitrary native command invocation bridge.
3. Never commit secrets, local databases, logs, screenshots, model weights, or installers.
4. Keep Klyro private/closed-source with zero billing, account, subscription, or telemetry machinery.
5. Update `docs/DECISIONS.md` and `docs/ROADMAP.md` whenever architecture decisions or milestone statuses change.
6. Run `.\scripts\build.ps1` and `.\scripts\test.ps1` after every vertical slice and record real command outputs.
