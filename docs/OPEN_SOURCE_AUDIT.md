# Klyro Open-Source Audit & Technical Evaluation

> **Master Specification Note:** `Klyro_Master_Development_Prompt.txt` was searched across the workspace and local user directories and was not accessible. Per project instructions, this audit and integration plan follows the baseline requirements in the prompt together with [AGENTS.md](../AGENTS.md), [PRIVATE-DEVELOPMENT.md](../PRIVATE-DEVELOPMENT.md), [DECISIONS.md](DECISIONS.md), and [ROADMAP.md](ROADMAP.md).

All six reference repositories were cloned outside Klyro's production tree at `../klyro-reference-repos/` and audited against their licenses, dependencies, Windows 11 compatibility, security posture, and fit with Klyro's native C++20 / WinUI 3 / WebView2 / React architecture.

---

## Classification Legend

| Classification | Meaning in Klyro |
|---|---|
| `DIRECT REUSE` | Eligible verbatim reuse (or direct package consumption) preserving license notices |
| `ADAPT` | Port or adapt algorithms, schemas, parsers, or UI patterns cleanly into Klyro's C++20 / TypeScript modules with attribution |
| `WRAP` | Invoke as an isolated external/child-process tool or protocol endpoint behind Klyro's security broker |
| `INDEPENDENT REIMPLEMENTATION` | Build fresh from official Microsoft SDK / standards docs without copying external code |
| `REFERENCE ONLY` | Study public behavior/APIs only; zero source copying or linking (mandatory for GPL-3.0) |
| `REJECT` | Incompatible shell, runtime, license, or architectural bloat for Klyro |

---

## 1. Repository A — UI-TARS Desktop

- **URL:** `https://github.com/bytedance/UI-TARS-desktop.git`
- **Audited Commit SHA:** `3ac2cb8d946d78d5ff92ad17b318eaafa18c178c`
- **License & Copyright:** Apache License 2.0 (`LICENSE`, `multimodal/tarko/llm-client/LICENSE`), ByteDance
- **Source Language & Architecture:** TypeScript monorepo (`pnpm@9.10.0`, Turbo, Electron shell, React/Vite renderer, `@gui-agent/*` and `@tarko/*` packages)
- **Build & Runtime Dependencies:** Node.js, `pnpm`, Electron, `@nut-tree-fork/nut-js`, `@agent-infra/logger`, `fast-xml-parser`, `lodash.isnumber`, `framer-motion` / Vite frontend tooling
- **Supported Windows:** Windows 10/11 (via Electron + nut.js)
- **Key Inspected Files:**
  - `multimodal/gui-agent/action-parser/src/actionParser.ts`
  - `multimodal/gui-agent/action-parser/src/DefaultActionParser.ts`
  - `multimodal/gui-agent/action-parser/src/FomatParsers.ts`
  - `multimodal/gui-agent/action-parser/src/ActionParserHelper.ts`
  - `multimodal/gui-agent/agent-sdk/src/GUIAgent.ts`
  - `multimodal/gui-agent/agent-sdk/src/ToolCallEngine.ts`
  - `multimodal/gui-agent/agent-sdk/src/defaultImpls.ts`
  - `multimodal/gui-agent/operator-nutjs/src/NutJSOperator.ts`
  - `multimodal/gui-agent/shared/src/types/actions.ts`
  - `multimodal/gui-agent/shared/src/utils/actions.ts`
  - `multimodal/gui-agent/shared/src/utils/coordinateNormalizer.ts`
  - `apps/ui-tars/src/renderer/src/pages/widget/index.tsx`
- **Security & Limitations:** Heavy monorepo workspace coupling (`workspace:*` deps, Electron main/preload architecture, native Node binary add-ons for nut.js). Pulling Electron or nut.js into Klyro would violate Klyro's WinUI 3 + C++20 native architecture and add >150 MB redundant runtime overhead.

### Component Decisions (UI-TARS Desktop)

| Component | Classification | Technical Rationale |
|---|---|---|
| `@gui-agent/shared` coordinate normalization (`[0,1000]`, `smartResizeForV15`) & action taxonomy | `ADAPT` | Clean, Apache-2.0 math and canonical action schema (`click`, `double_click`, `right_click`, `drag`, `type`, `hotkey`, `scroll`, `wait`, `finished`); porting directly to C++20 avoids Electron/Node runtime dependency in `Klyro.Core`. |
| `@gui-agent/action-parser` (`<think>`, `Thought:/Action:`, XML `<seed:tool_call>`, OpenAI function calls, `<point>`/`<bbox>`/`start_box`) | `ADAPT` | Handles real multimodal VLM output variants emitted by `qwen2.5vl` and UI-TARS-style models without requiring `fast-xml-parser` or `lodash`. |
| `GUIAgent.ts` abort/loop/screenshot context window pattern | `ADAPT` | Clean bounded image-history windowing and abort-signal semantics align directly with Klyro's `TaskEngine` cancellation model. |
| Renderer notch widget spring/motion styling (`widget/index.tsx`) | `ADAPT` | Inspires responsive notch transition choreography inside Klyro's React WebView2 UI. |
| Electron shell, `@tarko/*`, `@nut-tree-fork/nut-js` | `REJECT` | Replaced natively by WinUI 3 + `Klyro.Core` (`ScreenCapture`, `InputDriver`, `UiaAdapter`). |

---

## 2. Repository B — Microsoft UFO (UFO²)

- **URL:** `https://github.com/microsoft/UFO.git`
- **Audited Commit SHA:** `eae3c0a8d168c47cb10df0652e293e092eda1078`
- **License & Copyright:** MIT License (`LICENSE`, `documents/docs/about/LICENSE.md`), `Copyright (c) Microsoft Corporation`
- **Source Language & Architecture:** Python 3.10+ multi-agent desktop automation (`HostAgent`, `AppAgent`, `Blackboard`, `AppAgentState`, `automator`, `experience`, MCP client/server registry, plus multi-device Galaxy fabric)
- **Build & Runtime Dependencies:** Python (`langchain`, `openai`, `pywin32`, `pywinauto`, `uiautomation`, `pyautogui`, `fastapi`, `fastmcp`, `faiss-cpu`, `sentence-transformers`, `numpy`, `pandas`)
- **Supported Windows:** Windows 10/11
- **Key Inspected Files:**
  - `ufo/agents/agent/host_agent.py`
  - `ufo/agents/agent/app_agent.py`
  - `ufo/agents/states/app_agent_state.py`
  - `ufo/automator/ui_control/control_filter.py`
  - `ufo/automator/ui_control/screenshot.py`
  - `ufo/automator/ui_control/ui_tree.py`
  - `ufo/llm/ollama.py`
  - `ufo/client/mcp/mcp_registry.py`
  - `ufo/experience/experience_parser.py`
- **Security & Limitations:** Heavyweight Python ML stack (`langchain`, `faiss-cpu`, `sentence-transformers`, telemetry/cloud LLM SDKs) unsuitable for offline single-binary WinUI 3 distribution; Galaxy cross-device fabric is out of scope for Klyro's local single-PC V1.

### Component Decisions (Microsoft UFO)

| Component | Classification | Technical Rationale |
|---|---|---|
| `HostAgent` / `AppAgent` / `Blackboard` hierarchical task decomposition | `ADAPT` | Splitting global cross-app routing from focused per-application execution dramatically improves small-VLM reliability in native C++20 orchestration. |
| `AppAgentStatus` state machine (`CONTINUE`, `FINISH`, `CONFIRM`, `PENDING`, `SCREENSHOT`, `ERROR`, `FAIL`) | `ADAPT` | Maps 1:1 onto Klyro's `TaskEngine` lease and `ApprovalChallenge` flow (`CONFIRM` -> `WaitingForApproval`). |
| `ControlPhotographer` 3-tier fallback (`UIA capture -> PrintWindow(PW_RENDERFULLCONTENT) -> PW_CLIENTONLY -> desktop`) | `ADAPT` | Directly resolves blank Electron / Chromium / DirectX window captures on Windows 11. |
| `UITree::ui_tree_diff` & `TextControlFilter` | `ADAPT` | Reduces VLM prompt token size and verifies real state transitions after UI actions. |
| `MCPRegistry` typed tool registration & execution metadata | `ADAPT` | Clean abstraction for Klyro's local security-brokered MCP adapter. |
| Python framework, `langchain`, `faiss-cpu`, `galaxy/` multi-device fabric | `REJECT` | Heavy Python dependency tree and out-of-scope remote device orchestration. |

---

## 3. Repository C — OpenTARS

- **URL:** `https://github.com/MastLLM/OpenTARS.git`
- **Audited Commit SHA:** `a283ee27580a55d59d66feb9de24225b7783fde5`
- **License & Copyright:** MIT License (`LICENSE`, `app/LICENSE`), `Copyright (c) 2026 Project TARS`
- **Source Language & Architecture:** Python desktop assistant packaged primarily for Debian/Linux (`opentars_all.deb`) with hardware probing, Ollama lifecycle management, scheduled routines/reminders, and local memory
- **Build & Runtime Dependencies:** Python 3, Linux/Wayland desktop utilities in `.deb`, local Ollama HTTP API
- **Supported Windows:** Partial pattern applicability; primary packaging targets Linux (`.deb`)
- **Key Inspected Files:**
  - `app/nucleo/hardware.py`
  - `app/nucleo/ollama.py`
  - `app/nucleo/memoria.py`
  - `app/tars_rotinas.py`
  - `app/tars_lembretes.py`
  - `app/tars_primeiro_uso.py`
- **Security & Limitations:** Linux-specific Wayland/shell helpers cannot run natively on Windows 11; model pull scripts and cloud inference fallbacks must respect Klyro's strict local-only defaults.

### Component Decisions (OpenTARS)

| Component | Classification | Technical Rationale |
|---|---|---|
| Dynamic Ollama `num_ctx` scaling (`8192`–`16384` by VRAM/RAM instead of Ollama's `4096` default) | `ADAPT` | Prevents silent truncation of Klyro system prompts, typed tool schemas, and SoM element tables in Ollama. |
| `/api/show` model capability probing (`vision`, `tools`, `thinking`, `embedding`, quantization) + `:cloud`/`-cloud` exclusion (`eh_modelo_de_nuvem`) | `ADAPT` | Guarantees accurate UI capability badges and blocks remote `:cloud` Ollama proxy tags from automatic local selection. |
| Scheduled routines/reminders governance (`INTERVALO_MINIMO = 5m`, risky-action pre-check, locked-session skip/notify) | `ADAPT` | Direct blueprint for Klyro's local Windows `Scheduler` backed by `TaskEngine` permissions. |
| `.deb` packaging, Linux/Wayland scripts, Python runtime | `REJECT` | Wrong OS target; Klyro already uses native `HardwareProbe`, WinHTTP `OllamaClient`, and WinUI 3 packaging. |

---

## 4. Repository D — Windows Computer Use MCP

- **URL:** `https://github.com/sandraschi/windows-computer-use-mcp.git`
- **Audited Commit SHA:** `a53f7a73a11b064250fa0cea78ef9d668401a086c`
- **License & Copyright:** MIT License (`LICENSE`), `Copyright (c) 2025 Sandra Schilling`
- **Source Language & Architecture:** Python >=3.11 + optional Rust native crate (`native/`), FastMCP stdio/HTTP server exposing Windows desktop automation tools
- **Build & Runtime Dependencies:** `fastmcp`, `uiautomation`, `pywin32`, `winrt-*` / `windows-media-ocr`, `pillow`
- **Supported Windows:** Windows 10/11
- **Key Inspected Files:**
  - `docs/SAFETY.md`
  - `src/windows_computer_use_mcp/server.py`
  - `src/windows_computer_use_mcp/safety.py`
  - `src/windows_computer_use_mcp/retry_policy.py`
  - `src/windows_computer_use_mcp/windows_media_ocr.py`
  - `src/windows_computer_use_mcp/tools/desktop_state.py`
  - `src/windows_computer_use_mcp/desktop_state/walker.py`
  - `src/windows_computer_use_mcp/desktop_state/annotator.py`
- **Security & Limitations:** Unauthenticated FastMCP HTTP mode (`0.0.0.0`/loopback without auth broker) is dangerous if exposed directly; must never run unbrokered.

### Component Decisions (Windows Computer Use MCP)

| Component | Classification | Technical Rationale |
|---|---|---|
| WinRT `Windows.Media.Ocr.OcrEngine` architecture (`windows_media_ocr.py`) | `ADAPT` | Built into Windows 11 OS with zero bundled model weights or Tesseract binaries; cleanly implementable natively via C++/WinRT inside `Klyro.Core`. |
| `safety.py` (`MutationGate` 60s rolling rate limit, kill switch check, `check_app_allowed` per-app allowlist) | `ADAPT` | Strengthens `TaskEngine` against runaway loops and blocked/system process targets. |
| `retry_policy.py` (`refocus -> wait_stable -> fallback_selector -> escalate`) | `ADAPT` | Reduces flaky UIA timing failures during real multi-step Windows workflows. |
| MCP tool schema & external MCP server invocation | `WRAP` (Brokered) | Supported via Klyro's supervised stdio `McpBroker` gated by `TaskEngine` (`R0`-`R4`) allowlists; unauthenticated HTTP MCP listeners are strictly `REJECT`ed. |

---

## 5. Repository E — screen-use

- **URL:** `https://github.com/tongriyaotxt/screen-use.git`
- **Audited Commit SHA:** `23d348a28977068b1a9a7d993cafd7028520a9f9`
- **License & Copyright:** MIT License (`LICENSE`), `Copyright (c) 2026 screen-use contributors`
- **Source Language & Architecture:** Python >=3.10 visual + UIA Windows automation agent and FastMCP server
- **Build & Runtime Dependencies:** `pyautogui`, `uiautomation`, `mss`, `mcp[cli]`, `pydantic`, `openai`, `pillow`, `pyperclip`
- **Supported Windows:** Windows 10/11
- **Key Inspected Files:**
  - `screen_use/agent.py`
  - `screen_use/observation.py`
  - `screen_use/reflect.py`
  - `screen_use/memory.py`
  - `screen_use/mcp_server.py`
  - `screen_use/actions/executor.py`
  - `screen_use/perception/som.py`
  - `screen_use/perception/uia_tree.py`
- **Security & Limitations:** Direct `pyautogui` / `pyperclip` lacks `R0`-`R4` risk approval challenges or path jails; clipboard mutation needs safe scope/restore handling.

### Component Decisions (screen-use)

| Component | Classification | Technical Rationale |
|---|---|---|
| Set-of-Mark (`som.py`) numbered bounding boxes & `SessionIds` stable IDs (`observation.py`) | `ADAPT` | Gives vision models crisp `[1]..[N]` element grounding keyed by UIA `RuntimeId` / spatial hash rather than brittle raw coordinate guessing. |
| `StuckType` loop detection (`NO_EFFECT`, `REPEAT_LOOP`, `CONSECUTIVE_FAILURES`, `NO_ELEMENTS`, `POPUP` via `elements_fingerprint`) | `ADAPT` | Prevents infinite VLM retry loops and detects modal dialogs/popups automatically. |
| `ExperienceStore` trace recall & `vocab.json` control alias memory (`memory.py`) | `ADAPT` | Feeds SQLite-persisted local task memory (`Klyro.Memory`) so repeated workflows gain accuracy without cloud sync. |
| 120ms right-click hold & unicode/clipboard input hardening (`actions/executor.py`) | `ADAPT` | Fixes right-click context menu flakiness on custom Electron/Chromium surfaces inside `InputDriver`. |
| Python wrapper package (`pyautogui`/`mss`/`openai` runner) | `REJECT` | Replaced natively by Klyro's C++20 `ScreenCapture`, `UiaAdapter`, `InputDriver`, and `OllamaClient`. |

---

## 6. Repository F — uia-agent (GPL-3.0)

- **URL:** `https://github.com/cnyc6n/uia-agent.git`
- **Audited Commit SHA:** `5a4fe1a5273ac37aa6cfb9c23f9c8f1b0b9669ff`
- **License & Copyright:** GNU General Public License v3.0 (`LICENSE`)
- **Source Language & Architecture:** Standalone C++17 static-CRT CLI (`CMakeLists.txt`, `main.cpp`, `uia.cpp`, `win32.cpp`, `capture.cpp`, bundled `third_party/json.hpp`) linking `Uiautomationcore`, `Ole32`, `User32`, `OleAut32`, `Windowscodecs`
- **Build & Runtime Dependencies:** MSVC C++17, Windows SDK, CMake >=3.20
- **Supported Windows:** Windows 10/11
- **Key Inspected Files:**
  - `LICENSE`
  - `README.md`
  - `SECURITY.md`
  - `CMakeLists.txt`
  - `capture.cpp`
- **Security & Legal Constraints:** **GPL-3.0 copyleft is strictly incompatible with Klyro's private, closed-source distribution constraint.**

### Component Decisions (uia-agent)

| Component | Classification | Technical Rationale |
|---|---|---|
| All GPL-3.0 C++ source files (`main.cpp`, `uia.cpp`, `win32.cpp`, `capture.cpp`, binary artifacts) | `REJECT` (Source & Linkage) | Zero GPL-3.0 source or object code may enter Klyro. |
| Public Win32/UIA behavior specs (`HasVisiblePixels` DIB pixel check, noise HWND class filter `#32768`/`Tooltip`/`SysShadow`/`MSCTFIME UI`/`IME`, UWP `BoundingRectangle` anomaly handling, `minimize`/`maximize`/`restore`/`topmost`/`close`, `drag`) | `REFERENCE ONLY` -> `INDEPENDENT REIMPLEMENTATION` | Klyro independently reimplements these Win32/COM/WIC behaviors using official Microsoft Windows SDK headers and documentation inside `UiaAdapter`, `ScreenCapture`, and `InputDriver`. |

---

## 7. Cross-Repository Capability Comparison

| Capability | UI-TARS-desktop | Microsoft UFO | OpenTARS | windows-computer-use-mcp | screen-use | uia-agent (GPL-3.0) |
|---|---|---|---|---|---|---|
| **Visual Action Grammar** | Strongest (`[0,1000]`, XML, OpenAI, `<point>`) | Prompt JSON actions | Basic shell/tool | Basic tool args | Pixel + SoM JSON | CLI JSON actions |
| **UIA / Control Inspection** | Minimal (pixel-first) | Strong (`ControlFilter`, tree diff) | Linux/none | Strong (`walker.py` depth & flags) | Strong (`RuntimeId` + `SessionIds`) | Native C++ COM UIA |
| **Built-in Windows OCR** | None | None (optional) | None | Strong (WinRT `Windows.Media.Ocr`) | None | None |
| **Ollama Lifecycle & Hardware Sizing** | Cloud/OpenAI bias | Minimal `ollama.py` | Strongest (`/api/show`, `num_ctx`, `:cloud` filter) | None | OpenAI client | None |
| **Loop Verification & Stuck Recovery** | Screenshot buffer | `AppAgentStatus` + tree diff | Retry wrappers | `RetryPolicy` (`refocus -> fallback`) | Strongest (`StuckType` fingerprint) | Stateless CLI |
| **Safety & Risk Gating** | Stop button | `CONFIRM` prompt state | Risky-routine gate | Strongest (`MutationGate` rate limit + allowlist) | Guardrails basic | Basic docs (`SECURITY.md`) |
| **License Compatibility w/ Closed Klyro** | Apache-2.0 (Notices required) | MIT | MIT | MIT | MIT | **GPL-3.0 (FORBIDDEN to copy/link)** |
