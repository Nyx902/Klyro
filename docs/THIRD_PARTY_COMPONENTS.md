# Third-Party & Open-Source Components Inventory

This document records every third-party library, SDK, and adapted open-source component integrated into or referenced by Klyro, along with exact source commit provenance, copyright notices, license terms, local modifications, and verification status.

## Policy Rules
1. **No GPL-3.0 source or binary linkage:** `uia-agent` (`5a4fe1a5273ac37aa6cfb9c23f9c8f1b0b9669ff`) is strictly excluded from copied source and linked dependencies (`REFERENCE ONLY`).
2. **Preserve permissive notices:** Any file or module adapted from Apache-2.0 (`UI-TARS-desktop`) or MIT (`UFO`, `OpenTARS`, `windows-computer-use-mcp`, `screen-use`) carries attribution in source headers and in [LICENSE-NOTICE.md](../LICENSE-NOTICE.md).

---

## Platform SDKs & Bundled Build/UI Dependencies

| Component | Source / Package | Version / Pin | License | Purpose in Klyro | Status |
|---|---|---|---|---|---|
| Microsoft Windows App SDK | NuGet `Microsoft.WindowsAppSDK` | `1.7.260224002` | MIT | Unpackaged self-contained WinUI 3 shell | Integrated & Tested |
| Microsoft WebView2 SDK | NuGet `Microsoft.Web.WebView2` | `1.0.2903.40` | BSD-style Microsoft License | Offline HTML/React host (`https://app.klyro.local/`) | Integrated & Tested |
| C++/WinRT Projection | NuGet `Microsoft.Windows.CppWinRT` | `2.0.240405.15` | MIT | C++20 WinRT projections (`Windows.Data.Json`, `Windows.Media.Ocr`, `Windows.Media.SpeechRecognition`) | Integrated & Tested |
| Windows Inbox SQLite (`winsqlite3`) | Windows 11 OS & SDK (`winsqlite3.h` / `winsqlite3.lib`) | Windows SDK `10.0.22621.0` | Public Domain (SQLite) / Windows OS inbox DLL | Local persistent storage without bundling extra DB DLLs | Integrated & Tested |
| Frontend React / Lucide / Vite / Vitest | `src/frontend/package.json` | React `^19.0.0`, Vite `^6.2.0`, `lucide-react` `^0.475.0`, Vitest `^3.0.7` | MIT | WebView2 local React UI + unit tests | Integrated & Tested |

---

## Audited Reference-Repo Adaptations

| Adapted Component | Source Repository & Commit SHA | Original Path(s) | Klyro Destination Path | Copyright & License | Modifications for Klyro | Verification Status |
|---|---|---|---|---|---|---|
| Visual coordinate normalizer (`[0,1000]`, smart resize) & multimodal action parser (`<think>`, `Thought:/Action:`, XML/OpenAI/`<point>`/`<bbox>`) | `https://github.com/bytedance/UI-TARS-desktop` (`3ac2cb8d946d78d5ff92ad17b318eaafa18c178c`) | `multimodal/gui-agent/action-parser/src/{actionParser,ActionParserHelper,FomatParsers}.ts`, `multimodal/gui-agent/shared/src/utils/coordinateNormalizer.ts` | `src/native/core/include/klyro/core/ActionParser.h`, `src/native/core/src/ActionParser.cpp` | ByteDance, Apache-2.0 | Re-written natively in dependency-free C++20 (removing `fast-xml-parser`/`lodash`/`@agent-infra/logger`) with strict pixel clamping against target HWND/monitor rects | Integrated & Tested (Slice A) |
| Ollama `/api/show` probe, `:cloud` tag exclusion, VRAM/RAM dynamic `num_ctx` sizing | `https://github.com/MastLLM/OpenTARS` (`a283ee27580a55d59d66feb9de24225b7783fde5`) | `app/nucleo/hardware.py`, `app/nucleo/ollama.py` | `src/native/core/src/OllamaClient.cpp`, `src/native/core/src/HardwareProbe.cpp` | Copyright (c) 2026 Project TARS, MIT | Adapted from Python to WinHTTP + DXGI C++20; strictly loopback `127.0.0.1:11434` | Integrated & Tested (Slice A) |
| Windows Built-in OCR (`Windows.Media.Ocr.OcrEngine`) | `https://github.com/sandraschi/windows-computer-use-mcp` (`a53f7a73a11b064250fa0cea78ef9d668401a086c`) | `src/windows_computer_use_mcp/windows_media_ocr.py` | `src/native/core/include/klyro/core/OcrEngine.h`, `src/native/core/src/OcrEngine.cpp` | Copyright (c) 2025 Sandra Schilling, MIT | Native C++/WinRT `SoftwareBitmap` + `OcrEngine` pipeline with WIC pixel scaling and structured word/line bounds | Integrated & Tested (Slice B) |
| Set-of-Mark (SoM) annotator & `SessionIds` stable element mapping | `https://github.com/tongriyaotxt/screen-use` (`23d348a28977068b1a9a7d993cafd7028520a9f9`) | `screen_use/perception/som.py`, `screen_use/observation.py`, `screen_use/actions/executor.py` | `src/native/core/src/ScreenCapture.cpp`, `UiaAdapter.cpp`, `InputDriver.cpp` | Copyright (c) 2026 screen-use contributors, MIT | Native GDI/WIC indexed SoM box rendering on captured frames + `RuntimeId`/spatial fallback IDs + 120ms right-click hold | Integrated & Tested (Slice B) |
| `HostAgent`/`AppAgent` decomposition, `ControlPhotographer` capture fallback, `UITree` diff | `https://github.com/microsoft/UFO` (`eae3c0a8d168c47cb10df0652e293e092eda1078`) | `ufo/agents/agent/{host,app}_agent.py`, `ufo/agents/states/app_agent_state.py`, `ufo/automator/ui_control/{screenshot,ui_tree,control_filter}.py`, `ufo/client/mcp/mcp_registry.py` | `src/native/core/src/AgentOrchestrator.cpp`, `ScreenCapture.cpp`, `UiaAdapter.cpp`, `McpBroker.cpp` | Copyright (c) Microsoft Corporation, MIT | Ported orchestration state machine and capture fallback to pure C++20 wired directly to Klyro `TaskEngine` | Integrated & Tested (Slice B/C) |
| Mutation rate limiting, app allowlist, `RetryPolicy`, `StuckType` loop reflection | `windows-computer-use-mcp` + `screen-use` | `safety.py`, `retry_policy.py`, `screen_use/reflect.py` | `src/native/core/src/TaskEngine.cpp`, `src/native/core/src/AgentOrchestrator.cpp` | MIT (Sandra Schilling / screen-use contributors) | Integrated into fail-closed `TaskEngine` broker with SHA-256 `ApprovalChallenge` binding | Integrated & Tested (Slice C) |
| `ExperienceStore` traces/vocab & local scheduled routines rules | `screen-use` (`memory.py`) + `OpenTARS` (`tars_rotinas.py`, `tars_lembretes.py`) | `screen_use/memory.py`, `app/tars_rotinas.py` | `src/native/core/src/MemoryStore.cpp`, `src/native/core/src/Scheduler.cpp` | MIT | Backed by Windows `winsqlite3` DB and enforced through `TaskEngine` approval policies | Integrated & Tested (Slice D) |
