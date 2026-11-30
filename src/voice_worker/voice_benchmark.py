"""Real performance benchmark for Klyro Voice System on local hardware."""

from __future__ import annotations

import time
import numpy as np
import torch


def bench_silero_vad() -> None:
    from silero_vad import load_silero_vad

    t0 = time.perf_counter()
    model = load_silero_vad(onnx=True)
    load_ms = (time.perf_counter() - t0) * 1000
    chunk = torch.zeros(512, dtype=torch.float32)
    # Warmup
    _ = model(chunk, 16000)
    t1 = time.perf_counter()
    for _ in range(100):
        _ = model(chunk, 16000)
    per_chunk_ms = ((time.perf_counter() - t1) * 1000) / 100.0
    print(f"[Silero VAD ONNX] load={load_ms:.1f} ms | per_32ms_chunk={per_chunk_ms:.3f} ms")


def bench_kokoro(device: str) -> None:
    from kokoro import KPipeline

    t0 = time.perf_counter()
    pipe = KPipeline(lang_code="a", repo_id="hexgrad/Kokoro-82M", device=device)
    load_ms = (time.perf_counter() - t0) * 1000

    prompt = "Alright, that's done. I've updated three files and verified the build."
    # Warmup
    for _, _, _ in pipe("Hello.", voice="af_heart", speed=1.0):
        pass

    t1 = time.perf_counter()
    first_chunk_ms = None
    total_samples = 0
    for _, _, audio in pipe(prompt, voice="af_heart", speed=1.0):
        if first_chunk_ms is None:
            first_chunk_ms = (time.perf_counter() - t1) * 1000
        total_samples += len(audio)
    total_ms = (time.perf_counter() - t1) * 1000
    audio_sec = total_samples / 24000.0
    rtf = (total_ms / 1000.0) / max(0.001, audio_sec)
    print(
        f"[Kokoro 82M ({device})] load={load_ms:.0f} ms | first_audio={first_chunk_ms:.1f} ms | "
        f"total={total_ms:.1f} ms | audio={audio_sec:.2f}s | RTF={rtf:.3f}x"
    )


def bench_faster_whisper(device: str) -> None:
    from faster_whisper import WhisperModel

    compute = "float16" if device == "cuda" else "int8"
    t0 = time.perf_counter()
    model = WhisperModel("small", device=device, compute_type=compute)
    load_ms = (time.perf_counter() - t0) * 1000
    dummy = np.zeros(16000 * 3, dtype=np.float32)
    t1 = time.perf_counter()
    segs, _ = model.transcribe(dummy, language="en", beam_size=1)
    _ = list(segs)
    infer_ms = (time.perf_counter() - t1) * 1000
    print(f"[Faster-Whisper small ({device}/{compute})] load={load_ms:.0f} ms | 3s_infer={infer_ms:.1f} ms")


if __name__ == "__main__":
    print(f"CUDA available: {torch.cuda.is_available()}")
    if torch.cuda.is_available():
        print(f"GPU: {torch.cuda.get_device_name(0)}")
    bench_silero_vad()
    bench_kokoro("cuda" if torch.cuda.is_available() else "cpu")
    bench_kokoro("cpu")
    bench_faster_whisper("cuda" if torch.cuda.is_available() else "cpu")
