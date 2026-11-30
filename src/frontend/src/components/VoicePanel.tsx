import { useState } from "react";
import type {
  VoiceConfigPayload,
  VoiceDeviceInfo,
  VoiceHardwareCapabilities,
  VoiceModelInfo,
  VoiceModelProgressPayload,
  VoicePersonality,
  VoiceStatusPayload,
} from "../protocols/bridge";

interface VoicePanelProps {
  config: VoiceConfigPayload;
  status: VoiceStatusPayload;
  inputs: VoiceDeviceInfo[];
  outputs: VoiceDeviceInfo[];
  models: VoiceModelInfo[];
  hardware: VoiceHardwareCapabilities | null;
  downloadProgress: VoiceModelProgressPayload | null;
  nativeAttached: boolean;
  onUpdateConfig: (patch: Partial<VoiceConfigPayload>) => Promise<void>;
  onPreview: () => Promise<void>;
  onDownloadModel: (modelId: string) => Promise<void>;
  onDeleteModel: (modelId: string) => Promise<void>;
  onRefresh: () => Promise<void>;
}

const PERSONALITIES: Array<{ id: VoicePersonality; label: string; hint: string }> = [
  { id: "natural", label: "Natural", hint: "Balanced & conversational" },
  { id: "professional", label: "Professional", hint: "Clear & focused" },
  { id: "friendly", label: "Friendly", hint: "Warm & approachable" },
  { id: "calm", label: "Calm", hint: "Relaxed & unhurried" },
  { id: "energetic", label: "Energetic", hint: "Crisp & upbeat" },
];

export function VoicePanel({
  config,
  status,
  inputs,
  outputs,
  models,
  hardware,
  downloadProgress,
  nativeAttached,
  onUpdateConfig,
  onPreview,
  onDownloadModel,
  onDeleteModel,
  onRefresh,
}: VoicePanelProps) {
  const [busyModel, setBusyModel] = useState<string | null>(null);

  const ttsModels = models.filter((m) => m.kind === "tts");
  const activeModelMeta = ttsModels.find((m) => m.id === config.ttsModel);
  const supportsSpeed = config.ttsModel === "windows-sapi" ? false : (activeModelMeta?.supportsSpeed ?? true);
  const supportsExpressiveness = activeModelMeta?.supportsExpressiveness ?? false;
  const availableVoices = activeModelMeta?.voices ?? [];

  return (
    <div className="klyro-settings-page" role="region" aria-label="Voice Settings">
      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">Conversation Mode</span>
          <span className={`klyro-pill ${status.cudaAvailable ? "klyro-pill--ok" : "klyro-pill--muted"}`}>
            {hardware?.cudaAvailable
              ? `CUDA · ${hardware.gpuName}`
              : hardware?.workerRunning
                ? "CPU Mode"
                : "Windows SAPI"}
          </span>
        </div>

        <div className="klyro-seg">
          <button
            type="button"
            className={`klyro-seg-btn ${config.mode === "push_to_talk" ? "klyro-seg-btn--active" : ""}`}
            onClick={() => void onUpdateConfig({ mode: "push_to_talk" })}
          >
            Push-to-Talk
          </button>
          <button
            type="button"
            className={`klyro-seg-btn ${config.mode === "continuous" ? "klyro-seg-btn--active" : ""}`}
            onClick={() => void onUpdateConfig({ mode: "continuous" })}
          >
            Continuous (Hands-Free)
          </button>
        </div>

        <div className="klyro-voice-toggle-row">
          <label className="klyro-checkbox-label">
            <input
              type="checkbox"
              checked={config.autoSpeakResponses}
              onChange={(e) => void onUpdateConfig({ autoSpeakResponses: e.target.checked })}
            />
            <span>Speak AI responses automatically</span>
          </label>
          <label className="klyro-checkbox-label">
            <input
              type="checkbox"
              checked={config.aecEnabled}
              onChange={(e) => void onUpdateConfig({ aecEnabled: e.target.checked })}
            />
            <span>Echo cancellation (AEC)</span>
          </label>
          <label className="klyro-checkbox-label">
            <input
              type="checkbox"
              checked={config.noiseSuppressionEnabled}
              onChange={(e) => void onUpdateConfig({ noiseSuppressionEnabled: e.target.checked })}
            />
            <span>Noise suppression</span>
          </label>
        </div>
      </section>

      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">Voice Personality</span>
          <button
            type="button"
            className="klyro-btn-secondary"
            disabled={!nativeAttached}
            onClick={() => void onPreview()}
          >
            Preview Voice
          </button>
        </div>
        <div className="klyro-chip-row">
          {PERSONALITIES.map((p) => (
            <button
              key={p.id}
              type="button"
              title={p.hint}
              className={`klyro-chip ${config.personality === p.id ? "klyro-chip--selected" : ""}`}
              onClick={() => void onUpdateConfig({ personality: p.id })}
            >
              {p.label}
            </button>
          ))}
        </div>

        <div className="klyro-voice-grid">
          <label className="klyro-voice-field">
            <span className="klyro-muted">TTS Model</span>
            <select
              className="klyro-select"
              value={config.ttsModel}
              onChange={(e) => {
                const nextId = e.target.value;
                const nextModel = ttsModels.find((m) => m.id === nextId);
                const firstVoice = nextModel?.voices[0]?.id ?? config.voiceId;
                void onUpdateConfig({ ttsModel: nextId, voiceId: firstVoice });
              }}
            >
              <option value="kokoro-82m">Kokoro 82M (Default Fast)</option>
              <option value="chatterbox-multilingual">Chatterbox Multilingual (EN + HE)</option>
              <option value="windows-sapi">Windows SAPI (Built-in)</option>
            </select>
          </label>

          {availableVoices.length > 0 && (
            <label className="klyro-voice-field">
              <span className="klyro-muted">Voice Identity</span>
              <select
                className="klyro-select"
                value={config.voiceId}
                onChange={(e) => void onUpdateConfig({ voiceId: e.target.value })}
              >
                {availableVoices.map((v) => (
                  <option key={v.id} value={v.id}>
                    {v.name}
                  </option>
                ))}
              </select>
            </label>
          )}

          <label className="klyro-voice-field">
            <span className="klyro-muted">Language</span>
            <select
              className="klyro-select"
              value={config.language}
              onChange={(e) => void onUpdateConfig({ language: e.target.value })}
            >
              <option value="auto">Auto (English / Hebrew)</option>
              <option value="en">English</option>
              <option value="he">Hebrew (עברית)</option>
            </select>
          </label>

          <label className="klyro-voice-field">
            <span className="klyro-muted">ASR Model</span>
            <select
              className="klyro-select"
              value={config.asrModel}
              onChange={(e) => void onUpdateConfig({ asrModel: e.target.value })}
            >
              <option value="small">Faster-Whisper Small</option>
              <option value="large-v3-turbo">Faster-Whisper Large-v3-Turbo</option>
            </select>
          </label>
        </div>

        <div className="klyro-voice-sliders">
          {supportsSpeed && (
            <label className="klyro-slider-row">
              <span>Speed ({config.speed.toFixed(2)}x)</span>
              <input
                type="range"
                min="0.65"
                max="1.5"
                step="0.05"
                value={config.speed}
                onChange={(e) => void onUpdateConfig({ speed: Number(e.target.value) })}
              />
            </label>
          )}

          <label className="klyro-slider-row">
            <span>Volume ({Math.round(config.volume * 100)}%)</span>
            <input
              type="range"
              min="0.1"
              max="1.4"
              step="0.05"
              value={config.volume}
              onChange={(e) => void onUpdateConfig({ volume: Number(e.target.value) })}
            />
          </label>

          {supportsExpressiveness && (
            <label className="klyro-slider-row">
              <span>Expressiveness ({Math.round(config.expressiveness * 100)}%)</span>
              <input
                type="range"
                min="0"
                max="1"
                step="0.05"
                value={config.expressiveness}
                onChange={(e) => void onUpdateConfig({ expressiveness: Number(e.target.value) })}
              />
            </label>
          )}

          <label className="klyro-slider-row">
            <span>Mic Sensitivity ({Math.round(config.micSensitivity * 100)}%)</span>
            <input
              type="range"
              min="0.1"
              max="1"
              step="0.05"
              value={config.micSensitivity}
              onChange={(e) => void onUpdateConfig({ micSensitivity: Number(e.target.value) })}
            />
          </label>

          <label className="klyro-slider-row">
            <span>Barge-In Sensitivity ({Math.round(config.bargeInSensitivity * 100)}%)</span>
            <input
              type="range"
              min="0.1"
              max="1"
              step="0.05"
              value={config.bargeInSensitivity}
              onChange={(e) => void onUpdateConfig({ bargeInSensitivity: Number(e.target.value) })}
            />
          </label>
        </div>
      </section>

      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">Audio Devices (WASAPI)</span>
          <button type="button" className="klyro-btn-secondary" onClick={() => void onRefresh()}>
            Refresh
          </button>
        </div>
        <div className="klyro-voice-grid">
          <label className="klyro-voice-field">
            <span className="klyro-muted">Microphone</span>
            <select
              className="klyro-select"
              value={config.inputDeviceId}
              onChange={(e) => void onUpdateConfig({ inputDeviceId: e.target.value })}
            >
              <option value="">System Default</option>
              {inputs.map((d) => (
                <option key={d.id} value={d.id}>
                  {d.name} {d.isDefault ? "(Default)" : ""}
                </option>
              ))}
            </select>
          </label>
          <label className="klyro-voice-field">
            <span className="klyro-muted">Speaker / Headphones</span>
            <select
              className="klyro-select"
              value={config.outputDeviceId}
              onChange={(e) => void onUpdateConfig({ outputDeviceId: e.target.value })}
            >
              <option value="">System Default</option>
              {outputs.map((d) => (
                <option key={d.id} value={d.id}>
                  {d.name} {d.isDefault ? "(Default)" : ""}
                </option>
              ))}
            </select>
          </label>
        </div>
      </section>

      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">Voice Model Manager & Metrics</span>
          <span className="klyro-muted klyro-mono">
            First Audio: {status.firstAudioMs ?? 0}ms · ASR: {status.asrLatencyMs ?? 0}ms · RTF: {(status.ttsRtf ?? 0).toFixed(2)}x
          </span>
        </div>

        {downloadProgress && downloadProgress.percent < 100 && (
          <div className="klyro-voice-progress">
            <span className="klyro-muted">
              Downloading {downloadProgress.modelId}: {downloadProgress.percent}% ({downloadProgress.stage})
            </span>
            <div className="klyro-progress-track">
              <div className="klyro-progress-fill" style={{ width: `${downloadProgress.percent}%` }} />
            </div>
          </div>
        )}

        <div className="klyro-voice-model-list">
          {models.map((m) => (
            <div key={m.id} className="klyro-voice-model-row">
              <div className="klyro-voice-model-info">
                <strong>{m.name}</strong>
                <span className="klyro-muted">
                  {m.kind.toUpperCase()} · {m.sizeMb} MB · {m.license} · {m.languages.join(", ")}
                </span>
              </div>
              <div className="klyro-voice-model-actions">
                {m.installed ? (
                  <button
                    type="button"
                    className="klyro-btn-secondary"
                    disabled={busyModel === m.id}
                    onClick={() => {
                      setBusyModel(m.id);
                      void onDeleteModel(m.id).finally(() => setBusyModel(null));
                    }}
                  >
                    Remove
                  </button>
                ) : (
                  <button
                    type="button"
                    className="klyro-btn-primary"
                    disabled={busyModel === m.id || !m.packageAvailable}
                    onClick={() => {
                      setBusyModel(m.id);
                      void onDownloadModel(m.id).finally(() => setBusyModel(null));
                    }}
                  >
                    {m.packageAvailable ? "Download" : "Pkg Missing"}
                  </button>
                )}
              </div>
            </div>
          ))}
        </div>
      </section>
    </div>
  );
}
