# Klyro Voice System Architecture (`VOICE_ARCHITECTURE.md`)

## 1. Overview & Design Goals

Klyro's voice system is a **local-first, zero-cloud, real-time conversational pipeline** integrated directly into Klyro's C++20 core (`Klyro.Core`), WinUI 3 shell (`Klyro.UI`), and React/TypeScript notch UI (`src/frontend`).

Core principles:
- **Human-like prosody over robotic TTS:** Uses Kokoro 82M (Apache-2.0) by default for natural intonation and sub-150 ms CUDA first-audio latency, with optional Chatterbox Multilingual (MIT) for expressive speech and Hebrew (`he`).
- **Real-time streaming:** LLM token deltas (`chat.delta`) are segmented incrementally at natural phrase boundaries (`StreamingSpeechSegmenter`) and synthesized asynchronously while the LLM continues generating.
- **Full conversational turn management:** Supports both **Push-to-Talk** and **Continuous (Hands-Free)** modes with Silero VAD, end-of-speech detection, NLMS acoustic echo cancellation (AEC), noise suppression, and <50 ms barge-in playback flushing.
- **Privacy & security:** All microphone audio stays local in memory, is never uploaded or written to disk by default, and supports instant muting.

---

## 2. End-to-End Streaming Pipeline

```text
Microphone (WASAPI 48kHz)
  │
  ▼  [WasapiAudioEngine: Resample -> 16kHz, 80Hz HPF, NLMS AEC, Noise Gate]
  │
  ├──► AudioWaveformFrame (16-band RMS bars) ──► WebView2 UI (VoiceWaveform)
  │
  ▼  [Silero VAD + Energy/Barge-In Gate]
  │    ├── While Speaking: Barge-in > threshold -> FlushPlayback() + Cancel TTS + Cancel Ollama
  │    └── While Listening: End-of-speech (~680ms silence) -> Faster-Whisper ASR
  │
  ▼  [Faster-Whisper (CUDA float16 / CPU int8)] ──► Transcribed Text (EN / HE / Mixed)
  │
  ▼  [Ollama Local LLM Stream (chat.delta)]
  │
  ▼  [SpeechProcessor / StreamingSpeechSegmenter]
  │    • Strips Markdown, code blocks, raw URLs
  │    • Expands numbers, currencies, percentages, abbreviations
  │    • Detects language (en / he / mixed) & computes natural pauseMs
  │
  ▼  [VoiceWorkerClient -> klyro_voice_worker.py (Kokoro 82M / Chatterbox)]
  │
  ▼  [AudioRingBuffer (SPSC Lock-Free) -> WASAPI Render (48kHz) + AEC Reference]
```

---

## 3. Model Selection & Measured Benchmarks

Benchmarked directly on the target Windows 11 workstation (**NVIDIA GeForce RTX 4070 Ti SUPER, 16 GB VRAM**, Python 3.12, PyTorch `2.11.0+cu128`) using `src/voice_worker/voice_benchmark.py`:

| Component | Model | License | Device / Precision | Load Time | Latency / Speed | Real-Time Factor |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **VAD** | Silero VAD v5 (ONNX) | MIT | CPU (ONNX Runtime) | 83.7 ms | **0.108 ms** / 32 ms chunk | ~296x faster than real-time |
| **TTS (Default)** | Kokoro 82M (`hexgrad/Kokoro-82M`) | Apache-2.0 | **CUDA** | 32.1 s (cold) | **142.8 ms** first audio (4.53 s clip) | **0.032x** (~31x faster than RT) |
| **TTS (CPU Fallback)** | Kokoro 82M (`hexgrad/Kokoro-82M`) | Apache-2.0 | CPU | 1.35 s | 3097.4 ms (4.53 s clip) | **0.685x** (faster than RT) |
| **ASR** | Faster-Whisper `small` | MIT | **CUDA (`float16`)** | 23.1 s (cold) | **368.2 ms** for 3.0 s audio | ~8.1x faster than real-time |
| **TTS (Multilingual/HE)** | Chatterbox Multilingual | MIT | CUDA / CPU | Optional | Expressive + Hebrew (`he`) | On-demand |
| **TTS (Zero-Dep Fallback)** | Windows SAPI (`ISpVoice`) | Windows Inbox | CPU | Instant | Built-in OS fallback | Real-time |

**Why Kokoro 82M is the default:** On CUDA, Kokoro 82M achieves **142.8 ms** first-audio latency (well below the 500 ms target) and **0.032x RTF**, while still running faster than real-time (`0.685x RTF`) on CPU fallback.

---

## 4. Open-Source Components & Licenses

| Component | Repository | License | Usage in Klyro |
| :--- | :--- | :--- | :--- |
| **Kokoro TTS** | `hexgrad/kokoro` | Apache-2.0 | Default natural English neural TTS (`kokoro` Python package in managed worker) |
| **Chatterbox** | `resemble-ai/chatterbox` | MIT | Optional expressive & Hebrew (`he`) multilingual TTS |
| **Faster-Whisper** | `SYSTRAN/faster-whisper` | MIT | Primary local multilingual ASR (CUDA `float16` / CPU `int8`) |
| **Silero VAD** | `snakers4/silero-vad` | MIT | ONNX voice activity detection |
| **ONNX Runtime** | `microsoft/onnxruntime` | MIT | Runs Silero VAD ONNX & optional `kokoro-onnx` |
| **Whisper.cpp** | `ggml-org/whisper.cpp` | MIT | Optional native `whisper-cli.exe` fallback in `%LOCALAPPDATA%\Klyro\whisper\` |

---

## 5. Native Audio & IPC Architecture

### 5.1 Native WASAPI Engine (`WasapiAudioEngine.h/.cpp`)
- Uses `IMMDeviceEnumerator` + `IAudioClient` + `IAudioCaptureClient` + `IAudioRenderClient` on `"Pro Audio"` MMCSS-elevated threads.
- **Device Hotplug:** Implements `IMMNotificationClient` to detect USB/Bluetooth headphone connect/disconnect and default device changes automatically.
- **Lock-Free SPSC Ring Buffers (`AudioRingBuffer`):** Decouples worker synthesis threads from the WASAPI render thread, recovers automatically from buffer underruns (zero-padding + `underrunCount` metric), and supports <1 ms `FlushPlayback()` on barge-in.
- **DSP Pipeline:** 80 Hz DC/rumble high-pass filter, 128-tap NLMS adaptive echo canceller fed by the live playback reference ring, adaptive noise floor gate, and real 16-band energy metering for `VoiceWaveform`.

### 5.2 Managed Python Worker (`VoiceWorkerClient.h/.cpp` & `src/voice_worker/klyro_voice_worker.py`)
- Spawned via `CreateProcessW` with `CREATE_NO_WINDOW` and attached to a Windows `JobObject` (`JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`) so no orphan processes ever outlive `Klyro.UI.exe`.
- Communicates over **anonymous stdin/stdout newline-delimited JSON-RPC** (zero open TCP ports) with base64-encoded float32 PCM chunks (`tts_chunk`, `tts_done`, `model_progress`).

### 5.3 Protocol v1 Bridge Extensions (`src/contracts/protocol.schema.json`)
- `voice.getConfig` / `voice.configure` (`voice.config`)
- `voice.listDevices` (`voice.devices`)
- `voice.listModels` / `voice.downloadModel` / `voice.deleteModel` (`voice.models`, `voice.modelProgress`)
- `voice.preview`, `voice.setMuted`, `voice.startCapture`, `voice.stopCapture`, `voice.speak`, `voice.stopSpeak` (`voice.status`, `voice.transcript`)

---

## 6. Known Limitations

1. **Hebrew Neural TTS:** Kokoro 82M does not natively speak Hebrew. When Hebrew (`he`) or mixed Hebrew/English text is detected, `VoiceEngine` routes to `chatterbox-multilingual` (if installed in the Python environment) or falls back to Windows SAPI (`ISpVoice`), which requires a Windows Hebrew TTS voice pack to be installed in Windows Settings.
2. **Cold Model Load:** Initial model load into VRAM takes ~23–32 seconds on cold start; subsequent utterances use the warm in-memory pipeline (<150 ms first audio).
3. **Echo Cancellation on High-Volume Speakers:** The 128-tap NLMS AEC handles typical desktop speaker/mic setups well, though headphones/headsets remain optimal for rapid barge-in in Continuous mode.
