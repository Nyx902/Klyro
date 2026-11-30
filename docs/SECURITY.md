# Klyro Security & Privacy Architecture

## 1. Local-First & Private-by-Default Guarantees
- **Closed-source personal product:** Zero accounts, subscriptions, paywalls, billing, activation checks, or telemetry endpoints.
- **Loopback-only inference (`127.0.0.1:11434`):** `OllamaClient` connects strictly to local loopback. Remote `:cloud` / `-cloud` proxy model tags exposed by Ollama are flagged and excluded from automatic model selection.
- **Offline UI origin isolation:** `OriginPolicy.cpp` allows navigation exclusively to `https://app.klyro.local/` virtual host mapping local `frontend-dist` with `HostResourceAccessKind::Deny` and a strict CSP (`connect-src 'none'`). External redirects are blocked.

## 2. Typed WebView2 Bridge Security
- **Contract-first dispatch:** All WebView2-to-native messages must pass `BridgeProtocol::ParseClientRequest` against the versioned contract schema ([protocol.schema.json](../src/contracts/protocol.schema.json)).
- **Size & origin limits:** `kMaxBridgeMessageBytes` (`64 KiB` for JSON control messages; bounded upload channel for validated user image attachments) protects against malformed or oversized payloads.
- **No arbitrary native/shell eval:** WebView2 never exposes `eval`, arbitrary Win32 execution, or raw command strings; every high-risk capability maps to an explicit typed command ID (`task.submit`, `task.approve`, `task.cancel`, `task.emergencyStop`, `obs.*`, etc.).

## 3. Fail-Closed Risk Policy (`R0`–`R4`) & SHA-256 Approval Binding
`TaskEngine::ClassifyOperationPolicy` implements a fail-closed classification model:
- `R0_Observe`: Window enumeration, UIA inspection, screenshot capture, OCR, `file.stat`, `file.read` within scoped workspaces -> `Allow`.
- `R1_Reversible`: Window focus/minimize/restore, typing/clicking non-destructive UI controls, drafting local buffers -> `Allow`.
- `R2_Mutating`: Creating new scoped workspace files -> `Allow` (bounded by rate limits & app allowlists).
- `R3_Sensitive`: Shell/command execution (`shell.execute`), file overwrite/delete (`file.overwrite`, `file.delete`), closing applications (`window.close`), external sends, purchases, irreversible system settings -> `RequireApproval`.
- `R4_Critical` & Unknown Operations: Unrecognized operation IDs or restricted OS paths (`C:\Windows`, `Program Files`, etc.) -> `Deny` by default.

Approval challenges include an exact action summary, target, normalized parameters, and a **CNG SHA-256 approval digest** (`ComputeSha256Hex`). Approvals are bound to that exact digest; parameter mutation invalidates the approval.

## 4. File, Process & Automation Boundaries
- **`FileBroker`:** Canonicalizes paths via Windows APIs, enforces strict workspace containment (`IsPathWithinScope`), and rejects system directories (`IsRestrictedSystemPath`).
- **`ProcessBroker`:** Executes allowlisted or explicitly approved executables with explicit argument vectors (no blind shell interpolation unless user approved `R3`), bounded wall-clock timeouts, and active cancellation hooks.
- **Prompt Injection Defense:** OCR text, window titles, and UI Automation element names from observed third-party windows are serialized inside explicitly untrusted observation blocks. Model outputs cannot bypass `TaskEngine` risk tiers (`R3` always stops for user confirmation), nor can hidden screen text invoke `R4` or `Deny`-listed actions.
- **User Input Anti-Interference & Emergency Stop:** `InputDriver` tracks hardware mouse/keyboard movement during automated execution and aborts immediately when the user moves the mouse, presses keys, or invokes the Emergency Stop hotkey / UI control.

## 5. Brokered MCP Tool Isolation
External MCP tool servers (when configured) run exclusively over supervised local **stdio** child processes owned by `McpBroker`. Klyro never opens an unauthenticated HTTP/WebSocket control server on localhost or LAN interfaces. Every external MCP tool invocation passes through the same `TaskEngine` risk gate, app allowlist, and rolling rate-limit guard (`MutationGate`) as native tools.

## 6. Legal & Dependency Boundary
- Zero GPL-3.0 source files or libraries (`uia-agent`) are copied or linked into `Klyro.Core` or `Klyro.UI`.
- Diagnostic exports (`MemoryStore::ExportScrubbedDiagnosticsJson`) scrub local secret patterns and sensitive filesystem paths before saving locally.
