# Proprietary & Closed-Source Notice

Copyright (c) 2026 Klyro Founder. All rights reserved.

Klyro is **private, closed-source software** built for personal use on Windows 11.

- No open-source license (MIT, Apache, GPL, BSD, or otherwise) is granted by this repository.
- Source code, branding, design tokens, and compiled binaries may not be copied, redistributed, published, or sublicensed without explicit written authorization from the founder.
- Third-party libraries and runtime components (such as Microsoft Windows App SDK, Microsoft Edge WebView2, C++/WinRT, Windows inbox `winsqlite3`, React, TypeScript, Vite, and Vitest) remain subject to their respective upstream licenses and are attributed below.

---

## Third-Party & Open-Source Attribution Notices

### 1. Platform SDKs & Bundled Frontend Dependencies
- **Microsoft Windows App SDK (`1.7.260224002`)** & **C++/WinRT (`2.0.240405.15`)**: Copyright (c) Microsoft Corporation — MIT License.
- **Microsoft Edge WebView2 SDK (`1.0.2903.40`)**: Copyright (c) Microsoft Corporation — Microsoft Software License Terms (WebView2 SDK).
- **Windows Inbox SQLite (`winsqlite3`)**: SQLite Public Domain (`https://sqlite.org/copyright.html`) provided via Windows 11 OS inbox `winsqlite3.dll`.
- **Frontend Packages (`React`, `lucide-react`, `Vite`, `Vitest`)**: MIT License (respective authors; see `src/frontend/package-lock.json`).

### 2. Clean-Room Adapted Permissive Open-Source Reference Components

Klyro reimplemented/adapted algorithms and design patterns natively in C++20 from the following permissive open-source repositories (details and file mappings recorded in [THIRD_PARTY_COMPONENTS.md](docs/THIRD_PARTY_COMPONENTS.md)):

1. **UI-TARS Desktop (`bytedance/UI-TARS-desktop`)**
   - Source Commit: `3ac2cb8d946d78d5ff92ad17b318eaafa18c178c`
   - License: Apache License, Version 2.0 (`ByteDance`)
   - Scope Adapted: `[0,1000]` smart-resize coordinate normalization and multimodal action parsing (`ActionParser.h/.cpp`).
   - Modifications: Rewritten natively in C++20 without Node/npm/fast-xml-parser dependencies; clamped to Klyro target HWND/monitor coordinates.

2. **Microsoft UFO (`microsoft/UFO`)**
   - Source Commit: `eae3c0a8d168c47cb10df0652e293e092eda1078`
   - Copyright & License: Copyright (c) Microsoft Corporation — MIT License.
   - Scope Adapted: `HostAgent`/`AppAgent` decomposition, `ControlPhotographer` 3-tier capture fallback (`PrintWindow` -> `BitBlt`), `UITree` diffing, and MCP client registry abstraction (`AgentOrchestrator`, `ScreenCapture`, `UiaAdapter`, `McpBroker`).

3. **OpenTARS (`MastLLM/OpenTARS`)**
   - Source Commit: `a283ee27580a55d59d66feb9de24225b7783fde5`
   - Copyright & License: Copyright (c) 2026 Project TARS — MIT License.
   - Scope Adapted: Ollama `/api/show` capability probing, `:cloud` / `-cloud` remote tag exclusion, VRAM/RAM dynamic `num_ctx` selection, and local recurring schedule rules (`OllamaClient`, `HardwareProbe`, `Scheduler`).

4. **Windows Computer Use MCP (`sandraschi/windows-computer-use-mcp`)**
   - Source Commit: `a53f7a73a11b064250fa0cea78ef9d668401a086c`
   - Copyright & License: Copyright (c) 2025 Sandra Schilling — MIT License.
   - Scope Adapted: `Windows.Media.Ocr` recognition pipeline, rolling mutation rate limiting, application allowlist rules, and `RetryPolicy` patterns (`OcrEngine`, `TaskEngine`, `AgentOrchestrator`).

5. **screen-use (`tongriyaotxt/screen-use`)**
   - Source Commit: `23d348a28977068b1a9a7d993cafd7028520a9f9`
   - Copyright & License: Copyright (c) 2026 screen-use contributors — MIT License.
   - Scope Adapted: Set-of-Mark (`SoM`) element tagging, `SessionIds`/element identity stability, `StuckType` loop reflection, 120ms right-click hold timing, and `ExperienceStore` traces/control aliases (`ScreenCapture`, `UiaAdapter`, `InputDriver`, `MemoryStore`).

> **MIT Permission Notice (applies to adapted MIT portions above):** Permission is hereby granted, free of charge, to any person obtaining a copy of the above MIT-licensed software and associated documentation files, subject to inclusion of the above copyright notices and permission notice in copies or substantial portions thereof.
>
> **Apache-2.0 Notice:** Licensed under the Apache License, Version 2.0 (the "License"); you may obtain a copy of the adapted UI-TARS components except in compliance with the License (<http://www.apache.org/licenses/LICENSE-2.0>). Distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND.

### 3. Explicit Exclusion of Copyleft (GPL-3.0) Code
- **`uia-agent` (`https://github.com/cnyc6n/uia-agent`, commit `5a4fe1a5273ac37aa6cfb9c23f9c8f1b0b9669ff`, GPL-3.0):** Treated strictly as **REFERENCE ONLY** for documented Win32/UIA behavior understanding. Zero GPL-covered source files, headers, or compiled binaries are copied into or linked with Klyro. Klyro's native UIA layer (`UiaAdapter`) was independently implemented from Microsoft Windows SDK documentation.
