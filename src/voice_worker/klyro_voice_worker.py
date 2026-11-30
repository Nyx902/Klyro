"""Klyro Managed Voice Worker (Local-First IPC over stdin/stdout JSON-Lines).

Integrates:
- Silero VAD (MIT) for low-latency speech probability detection
- Faster-Whisper (MIT) for CUDA/CPU multilingual ASR (English, Hebrew, mixed)
- Kokoro TTS (Apache-2.0) for ultra-low-latency natural English speech
- Chatterbox TTS (MIT, optional) for expressive & Hebrew multilingual speech
"""

from __future__ import annotations

import base64
import gc
import importlib.util
import json
import os
import shutil
import sys
import threading
import time
import traceback
from pathlib import Path
from typing import Any, Dict, List, Optional

import numpy as np

# Ensure stdout/stderr use UTF-8 without buffering issues on Windows
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if hasattr(sys.stderr, "reconfigure"):
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

_WRITE_LOCK = threading.Lock()


def emit(msg: Dict[str, Any]) -> None:
    line = json.dumps(msg, ensure_ascii=False)
    with _WRITE_LOCK:
        sys.stdout.write(line + "\n")
        sys.stdout.flush()


def get_voice_root() -> Path:
    local_app = os.environ.get("LOCALAPPDATA") or str(Path.home() / "AppData" / "Local")
    root = Path(local_app) / "Klyro" / "voice"
    root.mkdir(parents=True, exist_ok=True)
    return root


def get_models_dir() -> Path:
    d = get_voice_root() / "models"
    d.mkdir(parents=True, exist_ok=True)
    return d


def detect_hardware() -> Dict[str, Any]:
    cuda_ok = False
    gpu_name = ""
    vram_total_mb = 0
    vram_free_mb = 0
    try:
        import torch

        if torch.cuda.is_available():
            cuda_ok = True
            gpu_name = torch.cuda.get_device_name(0)
            free_b, total_b = torch.cuda.mem_get_info(0)
            vram_free_mb = int(free_b // (1024 * 1024))
            vram_total_mb = int(total_b // (1024 * 1024))
    except Exception:
        pass
    return {
        "cudaAvailable": cuda_ok,
        "gpuName": gpu_name,
        "vramTotalMb": vram_total_mb,
        "vramFreeMb": vram_free_mb,
        "cpuThreads": os.cpu_count() or 4,
    }


def has_pkg(name: str) -> bool:
    return importlib.util.find_spec(name) is not None


KOKORO_VOICES = [
    {"id": "af_heart", "name": "Heart (Natural US Female)", "lang": "en", "gender": "female"},
    {"id": "af_bella", "name": "Bella (Warm US Female)", "lang": "en", "gender": "female"},
    {"id": "af_nicole", "name": "Nicole (Calm US Female)", "lang": "en", "gender": "female"},
    {"id": "am_adam", "name": "Adam (Clear US Male)", "lang": "en", "gender": "male"},
    {"id": "am_michael", "name": "Michael (Deep US Male)", "lang": "en", "gender": "male"},
    {"id": "bf_emma", "name": "Emma (British Female)", "lang": "en", "gender": "female"},
    {"id": "bm_george", "name": "George (British Male)", "lang": "en", "gender": "male"},
]

MODEL_CATALOG = [
    {
        "id": "kokoro-82m",
        "name": "Kokoro 82M (Default Fast Natural TTS)",
        "kind": "tts",
        "license": "Apache-2.0",
        "sizeMb": 320,
        "languages": ["en"],
        "supportsSpeed": True,
        "supportsExpressiveness": False,
        "voices": KOKORO_VOICES,
        "repoId": "hexgrad/Kokoro-82M",
    },
    {
        "id": "chatterbox-multilingual",
        "name": "Chatterbox Multilingual (Expressive + Hebrew)",
        "kind": "tts",
        "license": "MIT",
        "sizeMb": 2100,
        "languages": ["en", "he"],
        "supportsSpeed": True,
        "supportsExpressiveness": True,
        "voices": [
            {"id": "default_en", "name": "Chatterbox Natural (EN)", "lang": "en", "gender": "neutral"},
            {"id": "default_he", "name": "Chatterbox Hebrew (HE)", "lang": "he", "gender": "neutral"},
        ],
        "repoId": "ResembleAI/chatterbox",
    },
    {
        "id": "faster-whisper-small",
        "name": "Faster-Whisper Small (Fast EN/HE ASR)",
        "kind": "asr",
        "license": "MIT",
        "sizeMb": 480,
        "languages": ["en", "he", "auto"],
        "supportsSpeed": False,
        "supportsExpressiveness": False,
        "voices": [],
        "repoId": "Systran/faster-whisper-small",
    },
    {
        "id": "faster-whisper-large-v3-turbo",
        "name": "Faster-Whisper Large-v3-Turbo (High-Accuracy EN/HE ASR)",
        "kind": "asr",
        "license": "MIT",
        "sizeMb": 1600,
        "languages": ["en", "he", "auto"],
        "supportsSpeed": False,
        "supportsExpressiveness": False,
        "voices": [],
        "repoId": "mobiuslabsgmbh/faster-whisper-large-v3-turbo",
    },
    {
        "id": "silero-vad",
        "name": "Silero VAD v5 (Real-Time Speech Detection)",
        "kind": "vad",
        "license": "MIT",
        "sizeMb": 2,
        "languages": ["auto"],
        "supportsSpeed": False,
        "supportsExpressiveness": False,
        "voices": [],
        "repoId": "snakers4/silero-vad",
    },
]


class VoiceRuntime:
    def __init__(self) -> None:
        self.lock = threading.RLock()
        self.vad_lock = threading.RLock()
        self.asr_lock = threading.RLock()
        self.tts_lock = threading.Lock()
        self.vad_model = None
        self.asr_model = None
        self.asr_model_id = ""
        self.kokoro_pipeline = None
        self.chatterbox_model = None
        self.active_tts_cancel = threading.Event()

    def is_model_installed(self, model_id: str) -> bool:
        if model_id == "silero-vad":
            return has_pkg("silero_vad")
        if model_id == "kokoro-82m":
            if not has_pkg("kokoro"):
                return False
            marker = get_models_dir() / "kokoro-82m.ready"
            if marker.exists():
                return True
            # Check HuggingFace cache
            hf_cache = Path.home() / ".cache" / "huggingface" / "hub" / "models--hexgrad--Kokoro-82M"
            return hf_cache.exists()
        if model_id == "chatterbox-multilingual":
            if not has_pkg("chatterbox"):
                return False
            hf_cache = Path.home() / ".cache" / "huggingface" / "hub" / "models--ResembleAI--chatterbox"
            return (get_models_dir() / "chatterbox-multilingual.ready").exists() or hf_cache.exists()
        if model_id.startswith("faster-whisper-"):
            if not has_pkg("faster_whisper"):
                return False
            short = model_id.replace("faster-whisper-", "")
            marker = get_models_dir() / f"{model_id}.ready"
            if marker.exists():
                return True
            hf_hub = Path.home() / ".cache" / "huggingface" / "hub"
            if hf_hub.exists():
                for p in hf_hub.iterdir():
                    if short in p.name and "whisper" in p.name.lower():
                        return True
            return False
        return False

    def list_models(self) -> Dict[str, Any]:
        hw = detect_hardware()
        models = []
        for entry in MODEL_CATALOG:
            item = dict(entry)
            item["installed"] = self.is_model_installed(entry["id"])
            item["packageAvailable"] = (
                has_pkg("kokoro")
                if entry["id"] == "kokoro-82m"
                else has_pkg("chatterbox")
                if entry["id"] == "chatterbox-multilingual"
                else has_pkg("faster_whisper")
                if entry["kind"] == "asr"
                else has_pkg("silero_vad")
            )
            models.append(item)
        return {"hardware": hw, "models": models}

    def ensure_vad(self) -> Any:
        with self.lock:
            if self.vad_model is not None:
                return self.vad_model
            from silero_vad import load_silero_vad

            self.vad_model = load_silero_vad(onnx=True)
            return self.vad_model

    def process_vad_chunk(self, pcm_b64: str) -> float:
        import torch

        raw = base64.b64decode(pcm_b64)
        samples = np.frombuffer(raw, dtype=np.float32)
        if len(samples) < 512:
            return 0.0
        with self.lock:
            model = self.ensure_vad()
            # Silero VAD expects 512 samples at 16kHz
            probs = []
            for i in range(0, len(samples) - 511, 512):
                chunk = torch.from_numpy(samples[i : i + 512].copy())
                prob = float(model(chunk, 16000).item())
                probs.append(prob)
        return max(probs) if probs else 0.0

    def ensure_asr(self, model_size: str = "small") -> Any:
        with self.lock:
            if self.asr_model is not None and self.asr_model_id == model_size:
                return self.asr_model
            from faster_whisper import WhisperModel

            hw = detect_hardware()
            device = "cuda" if hw["cudaAvailable"] and hw["vramFreeMb"] >= 1200 else "cpu"
            compute = "float16" if device == "cuda" else "int8"
            try:
                self.asr_model = WhisperModel(model_size, device=device, compute_type=compute)
            except Exception:
                # Automatic CPU fallback if CUDA init or OOM fails
                self.asr_model = WhisperModel(model_size, device="cpu", compute_type="int8")
            self.asr_model_id = model_size
            (get_models_dir() / f"faster-whisper-{model_size}.ready").write_text("ok", encoding="utf-8")
            return self.asr_model

    def transcribe(self, pcm_b64: str, language: str = "auto", model_size: str = "small") -> Dict[str, Any]:
        t0 = time.perf_counter()
        raw = base64.b64decode(pcm_b64)
        audio = np.frombuffer(raw, dtype=np.float32)
        if len(audio) < 1600:
            return {"ok": False, "text": "", "language": "", "latencyMs": 0, "error": "Audio too short"}

        with self.lock:
            model = self.ensure_asr(model_size)
            lang_arg = None if language in ("", "auto", "mixed") else language
            segments, info = model.transcribe(
                audio,
                language=lang_arg,
                beam_size=1,
                best_of=1,
                vad_filter=True,
                vad_parameters={"min_silence_duration_ms": 350},
            )
            text = " ".join(seg.text.strip() for seg in segments).strip()
        latency_ms = int((time.perf_counter() - t0) * 1000)
        return {
            "ok": bool(text),
            "text": text,
            "language": getattr(info, "language", "") or "",
            "languageProbability": round(float(getattr(info, "language_probability", 0.0)), 3),
            "latencyMs": latency_ms,
            "error": "" if text else "No speech detected.",
        }

    def ensure_kokoro(self, lang_code: str = "a") -> Any:
        with self.lock:
            if self.kokoro_pipeline is not None and getattr(self.kokoro_pipeline, "lang_code", "a") == lang_code:
                return self.kokoro_pipeline
            from kokoro import KPipeline
            import torch

            device = "cuda" if torch.cuda.is_available() else "cpu"
            try:
                self.kokoro_pipeline = KPipeline(lang_code=lang_code, repo_id="hexgrad/Kokoro-82M", device=device)
            except Exception:
                self.kokoro_pipeline = KPipeline(lang_code=lang_code, repo_id="hexgrad/Kokoro-82M", device="cpu")
            (get_models_dir() / "kokoro-82m.ready").write_text("ok", encoding="utf-8")
            return self.kokoro_pipeline

    def ensure_chatterbox(self) -> Any:
        with self.lock:
            if self.chatterbox_model is not None:
                return self.chatterbox_model
            import torch
            from chatterbox.mtl_tts import ChatterboxMultilingualTTS

            dev = "cuda" if torch.cuda.is_available() else "cpu"
            try:
                self.chatterbox_model = ChatterboxMultilingualTTS.from_pretrained(device=dev)
            except Exception:
                self.chatterbox_model = ChatterboxMultilingualTTS.from_pretrained(device="cpu")
            (get_models_dir() / "chatterbox-multilingual.ready").write_text("ok", encoding="utf-8")
            return self.chatterbox_model

    def synthesize_stream(self, req_id: str, payload: Dict[str, Any]) -> None:
        # Cancel any prior synthesis before acquiring tts_lock so streams never interleave.
        self.active_tts_cancel.set()
        with self.tts_lock:
            self.active_tts_cancel.clear()
            text = str(payload.get("text", "")).strip()
            model_id = str(payload.get("model", "kokoro-82m"))
            voice_id = str(payload.get("voiceId", "af_heart"))
            speed = float(payload.get("speed", 1.0))
            language = str(payload.get("language", "en"))

            if not text:
                emit({"type": "tts_done", "requestId": req_id, "ok": True, "firstAudioMs": 0, "rtf": 0.0})
                return

            t0 = time.perf_counter()
            first_audio_ms = 0
            total_audio_sec = 0.0

            try:
                if model_id == "chatterbox-multilingual":
                    if not has_pkg("chatterbox"):
                        emit(
                            {
                                "type": "tts_done",
                                "requestId": req_id,
                                "ok": False,
                                "error": "Chatterbox multilingual package not installed.",
                                "firstAudioMs": 0,
                                "rtf": 0.0,
                            }
                        )
                        return
                    cb_model = self.ensure_chatterbox()
                    exag = float(payload.get("expressiveness", 0.5))
                    wav = cb_model.generate(
                        text,
                        language_id="he" if language == "he" else "en",
                        exaggeration=exag,
                    )
                    pcm = wav.squeeze().detach().cpu().numpy().astype(np.float32)
                    sr = int(getattr(cb_model, "sr", 24000))
                    first_audio_ms = int((time.perf_counter() - t0) * 1000)
                    total_audio_sec = len(pcm) / float(sr)
                    if not self.active_tts_cancel.is_set():
                        emit(
                            {
                                "type": "tts_chunk",
                                "requestId": req_id,
                                "sampleRate": sr,
                                "pcmB64": base64.b64encode(pcm.tobytes()).decode("ascii"),
                            }
                        )
                else:
                    lang_code = "b" if voice_id.startswith("b") else "a"
                    pipeline = self.ensure_kokoro(lang_code=lang_code)

                    generator = pipeline(text, voice=voice_id, speed=max(0.5, min(2.0, speed)))
                    for _gs, _ps, audio in generator:
                        if self.active_tts_cancel.is_set():
                            break
                        pcm = audio.detach().cpu().numpy().astype(np.float32) if hasattr(audio, "detach") else np.asarray(audio, dtype=np.float32)
                        if first_audio_ms == 0:
                            first_audio_ms = int((time.perf_counter() - t0) * 1000)
                        total_audio_sec += len(pcm) / 24000.0
                        emit(
                            {
                                "type": "tts_chunk",
                                "requestId": req_id,
                                "sampleRate": 24000,
                                "pcmB64": base64.b64encode(pcm.tobytes()).decode("ascii"),
                            }
                        )

                elapsed = max(0.001, time.perf_counter() - t0)
                rtf = round(elapsed / max(0.001, total_audio_sec), 3) if total_audio_sec > 0 else 0.0
                emit(
                    {
                        "type": "tts_done",
                        "requestId": req_id,
                        "ok": not self.active_tts_cancel.is_set(),
                        "cancelled": self.active_tts_cancel.is_set(),
                        "firstAudioMs": first_audio_ms,
                        "rtf": rtf,
                    }
                )
            except Exception as exc:
                # Handle CUDA OOM gracefully by clearing cache
                try:
                    import torch

                    if torch.cuda.is_available():
                        torch.cuda.empty_cache()
                except Exception:
                    pass
                emit(
                    {
                        "type": "tts_done",
                        "requestId": req_id,
                        "ok": False,
                        "error": str(exc),
                        "firstAudioMs": first_audio_ms,
                        "rtf": 0.0,
                    }
                )

    def download_model(self, req_id: str, model_id: str) -> None:
        try:
            emit({"type": "model_progress", "requestId": req_id, "modelId": model_id, "percent": 5, "stage": "preparing"})
            if model_id == "kokoro-82m":
                if not has_pkg("kokoro"):
                    raise RuntimeError("Package for kokoro-82m is not installed in this Python runtime.")
                emit({"type": "model_progress", "requestId": req_id, "modelId": model_id, "percent": 25, "stage": "downloading_weights"})
                self.ensure_kokoro()
            elif model_id == "chatterbox-multilingual":
                if not has_pkg("chatterbox"):
                    raise RuntimeError("Package for chatterbox-multilingual is not installed in this Python runtime.")
                emit({"type": "model_progress", "requestId": req_id, "modelId": model_id, "percent": 25, "stage": "downloading_weights"})
                self.ensure_chatterbox()
            elif model_id.startswith("faster-whisper-"):
                if not has_pkg("faster_whisper"):
                    raise RuntimeError(f"Package for {model_id} is not installed in this Python runtime.")
                short = model_id.replace("faster-whisper-", "")
                emit({"type": "model_progress", "requestId": req_id, "modelId": model_id, "percent": 25, "stage": "downloading_weights"})
                self.ensure_asr(short)
            elif model_id == "silero-vad":
                if not has_pkg("silero_vad"):
                    raise RuntimeError("Package for silero-vad is not installed in this Python runtime.")
                self.ensure_vad()
            else:
                raise RuntimeError(f"Unknown model id: {model_id}")
            emit({"type": "model_progress", "requestId": req_id, "modelId": model_id, "percent": 100, "stage": "ready"})
            emit({"type": "response", "requestId": req_id, "ok": True, "modelId": model_id})
        except Exception as exc:
            emit({"type": "response", "requestId": req_id, "ok": False, "modelId": model_id, "error": str(exc)})

    def delete_model(self, model_id: str) -> bool:
        with self.lock:
            marker = get_models_dir() / f"{model_id}.ready"
            if marker.exists():
                marker.unlink(missing_ok=True)
            hf_hub = Path.home() / ".cache" / "huggingface" / "hub"
            if model_id == "kokoro-82m":
                self.kokoro_pipeline = None
                hf = hf_hub / "models--hexgrad--Kokoro-82M"
                if hf.exists():
                    shutil.rmtree(hf, ignore_errors=True)
            elif model_id == "chatterbox-multilingual":
                self.chatterbox_model = None
                hf = hf_hub / "models--ResembleAI--chatterbox"
                if hf.exists():
                    shutil.rmtree(hf, ignore_errors=True)
            elif model_id.startswith("faster-whisper-"):
                short = model_id.replace("faster-whisper-", "")
                if self.asr_model_id == short:
                    self.asr_model = None
                    self.asr_model_id = ""
                if hf_hub.exists():
                    for p in hf_hub.iterdir():
                        if short in p.name and "whisper" in p.name.lower():
                            shutil.rmtree(p, ignore_errors=True)
            gc.collect()
            return True


def main() -> None:
    runtime = VoiceRuntime()
    emit({"type": "worker_ready", "hardware": detect_hardware()})

    def _bg_warmup() -> None:
        try:
            if has_pkg("silero_vad"):
                runtime.ensure_vad()
            if has_pkg("kokoro"):
                runtime.ensure_kokoro()
        except Exception:
            pass

    threading.Thread(target=_bg_warmup, daemon=True).start()

    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except Exception:
            continue

        cmd = msg.get("cmd", "")
        req_id = str(msg.get("requestId", ""))
        payload = msg.get("payload", {}) or {}

        try:
            if cmd == "ping":
                emit({"type": "response", "requestId": req_id, "ok": True, "hardware": detect_hardware()})
            elif cmd == "model.list":
                emit({"type": "response", "requestId": req_id, "ok": True, **runtime.list_models()})
            elif cmd == "model.warmup":
                tts_model = str(payload.get("ttsModel", "kokoro-82m"))
                asr_model = str(payload.get("asrModel", "small"))
                runtime.ensure_vad()
                if tts_model == "kokoro-82m" and has_pkg("kokoro"):
                    runtime.ensure_kokoro()
                if has_pkg("faster_whisper"):
                    runtime.ensure_asr(asr_model)
                emit({"type": "response", "requestId": req_id, "ok": True})
            elif cmd == "model.download":
                model_id = str(payload.get("modelId", ""))
                threading.Thread(target=runtime.download_model, args=(req_id, model_id), daemon=True).start()
            elif cmd == "model.delete":
                model_id = str(payload.get("modelId", ""))
                ok = runtime.delete_model(model_id)
                emit({"type": "response", "requestId": req_id, "ok": ok, "modelId": model_id})
            elif cmd == "vad.process":
                prob = runtime.process_vad_chunk(str(payload.get("pcmB64", "")))
                emit({"type": "response", "requestId": req_id, "ok": True, "speechProb": round(prob, 4)})
            elif cmd == "asr.transcribe":
                def _run_asr(r_id: str = req_id, p: dict[str, Any] = payload) -> None:
                    try:
                        res = runtime.transcribe(
                            str(p.get("pcmB64", "")),
                            str(p.get("language", "auto")),
                            str(p.get("modelSize", "small")),
                        )
                        emit({"type": "response", "requestId": r_id, **res})
                    except Exception as exc:
                        emit(
                            {
                                "type": "response",
                                "requestId": r_id,
                                "ok": False,
                                "error": f"{exc}\n{traceback.format_exc(limit=2)}",
                            }
                        )

                threading.Thread(target=_run_asr, daemon=True).start()
            elif cmd == "tts.speak":
                threading.Thread(target=runtime.synthesize_stream, args=(req_id, payload), daemon=True).start()
            elif cmd == "tts.cancel":
                runtime.active_tts_cancel.set()
                emit({"type": "response", "requestId": req_id, "ok": True})
            elif cmd == "shutdown":
                emit({"type": "response", "requestId": req_id, "ok": True})
                break
            else:
                emit({"type": "response", "requestId": req_id, "ok": False, "error": f"Unknown command: {cmd}"})
        except Exception as exc:
            emit(
                {
                    "type": "response",
                    "requestId": req_id,
                    "ok": False,
                    "error": f"{exc}\n{traceback.format_exc(limit=2)}",
                }
            )


if __name__ == "__main__":
    main()
