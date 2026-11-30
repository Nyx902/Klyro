import React, { useState } from "react";
import type { TranslationCatalog } from "../localization/i18n";
import type {
  InstalledModelInfo,
  ModelPullProgressPayload,
  SetupStatusPayload,
} from "../protocols/bridge";

interface ModelManagerPanelProps {
  t: TranslationCatalog;
  setupStatus: SetupStatusPayload | null;
  installedModels: InstalledModelInfo[];
  pullProgress: ModelPullProgressPayload | null;
  actionFeedback: string;
  loading: boolean;
  onRefresh: () => void;
  onStartOllama: () => void;
  onPullModel: (tag: string) => void;
  onCancelPull: (tag: string) => void;
  onDeleteModel: (tag: string) => void;
  onCompleteSetup: () => void;
}

type PendingConsent =
  | { kind: "startOllama"; label: string }
  | { kind: "pull"; tag: string; label: string }
  | { kind: "delete"; tag: string; label: string }
  | null;

function formatGb(mb: number): string {
  return `${(mb / 1024).toFixed(1)} GB`;
}

export const ModelManagerPanel: React.FC<ModelManagerPanelProps> = ({
  t,
  setupStatus,
  installedModels,
  pullProgress,
  actionFeedback,
  loading,
  onRefresh,
  onStartOllama,
  onPullModel,
  onCancelPull,
  onDeleteModel,
  onCompleteSetup,
}) => {
  const [manualTag, setManualTag] = useState("");
  const [pendingConsent, setPendingConsent] = useState<PendingConsent>(null);

  const hw = setupStatus?.hardware ?? null;
  const activePulling = pullProgress !== null && !pullProgress.done;
  const pullPct =
    pullProgress && pullProgress.totalBytes > 0
      ? Math.min(100, Math.round((pullProgress.completedBytes / pullProgress.totalBytes) * 100))
      : null;

  const confirmPending = () => {
    if (!pendingConsent) return;
    if (pendingConsent.kind === "startOllama") {
      onStartOllama();
    } else if (pendingConsent.kind === "pull") {
      onPullModel(pendingConsent.tag);
    } else if (pendingConsent.kind === "delete") {
      onDeleteModel(pendingConsent.tag);
    }
    setPendingConsent(null);
  };

  return (
    <div style={{ display: "flex", flexDirection: "column", gap: 10 }}>
      <div style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: 8 }}>
        <span style={{ fontSize: 12, fontWeight: 600, color: "var(--klyro-text-primary)" }}>
          {t.setup.hardwareHeading}
        </span>
        <div style={{ display: "flex", gap: 6, alignItems: "center" }}>
          {setupStatus?.firstRunCompleted && (
            <span className="klyro-badge-muted">{t.setup.setupCompletedBadge}</span>
          )}
          <button
            type="button"
            className="klyro-chip-btn"
            onClick={onRefresh}
            disabled={loading}
          >
            {t.chat.refreshModels}
          </button>
        </div>
      </div>

      {hw && (
        <div
          style={{
            display: "grid",
            gridTemplateColumns: "1fr 1fr",
            gap: 6,
            padding: 8,
            borderRadius: 10,
            border: "1px solid var(--klyro-border)",
            background: "rgba(255,255,255,0.025)",
            fontSize: 11,
            color: "var(--klyro-text-secondary)",
          }}
        >
          <div>
            <strong>CPU:</strong> {hw.cpuName} ({hw.logicalCores} threads)
          </div>
          <div>
            <strong>RAM:</strong> {formatGb(hw.totalRamMb)} ({formatGb(hw.availableRamMb)} free)
          </div>
          <div>
            <strong>GPU:</strong> {hw.gpuName} ({formatGb(hw.dedicatedVramMb)} VRAM)
          </div>
          <div>
            <strong>Disk:</strong> {formatGb(hw.freeDiskMb)} free · Tier: <code>{hw.hardwareTier}</code>
          </div>
          <div style={{ gridColumn: "1 / -1", display: "flex", alignItems: "center", justifyContent: "space-between", gap: 8 }}>
            <span>
              <strong>{t.setup.ollamaStatusLabel}:</strong>{" "}
              {hw.ollamaInstalled ? t.setup.ollamaInstalled : t.setup.ollamaNotInstalled}
              {setupStatus?.engineVersion ? ` (v${setupStatus.engineVersion})` : ""}
            </span>
            {hw.ollamaInstalled && setupStatus?.modelRuntimeStatus === "service_stopped" && (
              <button
                type="button"
                className="klyro-chip-btn"
                onClick={() =>
                  setPendingConsent({
                    kind: "startOllama",
                    label: `${t.setup.startOllamaBtn} (${hw.ollamaExecutablePath})`,
                  })
                }
              >
                {t.setup.startOllamaBtn}
              </button>
            )}
          </div>
        </div>
      )}

      {pendingConsent && (
        <div
          style={{
            padding: 8,
            borderRadius: 10,
            border: "1px solid rgba(251, 191, 36, 0.45)",
            background: "rgba(251, 191, 36, 0.08)",
            display: "flex",
            alignItems: "center",
            justifyContent: "space-between",
            gap: 8,
            fontSize: 11,
          }}
        >
          <span>
            <strong>{t.setup.confirmConsentPrefix}</strong> {pendingConsent.label}
          </span>
          <div style={{ display: "flex", gap: 6 }}>
            <button type="button" className="klyro-send-btn" onClick={confirmPending}>
              {t.setup.confirmActionBtn}
            </button>
            <button type="button" className="klyro-chip-btn" onClick={() => setPendingConsent(null)}>
              {t.common.cancel}
            </button>
          </div>
        </div>
      )}

      {pullProgress && (
        <div
          style={{
            padding: 8,
            borderRadius: 10,
            border: "1px solid var(--klyro-border)",
            background: "rgba(99, 102, 241, 0.08)",
            fontSize: 11,
            display: "flex",
            flexDirection: "column",
            gap: 4,
          }}
        >
          <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center" }}>
            <span>
              <strong>{pullProgress.model}</strong>: {pullProgress.status}
              {pullPct !== null ? ` (${pullPct}%)` : ""}
            </span>
            {activePulling && (
              <button
                type="button"
                className="klyro-chip-btn"
                onClick={() => onCancelPull(pullProgress.model)}
              >
                {t.setup.cancelPullBtn}
              </button>
            )}
          </div>
          {pullPct !== null && (
            <div style={{ height: 4, borderRadius: 4, background: "rgba(255,255,255,0.12)", overflow: "hidden" }}>
              <div style={{ width: `${pullPct}%`, height: "100%", background: "var(--klyro-accent)" }} />
            </div>
          )}
          {pullProgress.error && <span style={{ color: "#f87171" }}>{pullProgress.error}</span>}
        </div>
      )}

      {actionFeedback && (
        <div style={{ fontSize: 11, color: "var(--klyro-text-secondary)" }}>{actionFeedback}</div>
      )}

      {setupStatus && setupStatus.recommendations.length > 0 && (
        <div style={{ display: "flex", flexDirection: "column", gap: 6 }}>
          <span style={{ fontSize: 11, fontWeight: 600, color: "var(--klyro-text-secondary)" }}>
            {t.setup.recommendationsHeading}
          </span>
          {setupStatus.recommendations.map((rec) => {
            const alreadyInstalled = installedModels.some((m) => m.name === rec.tag);
            return (
              <div
                key={rec.tag}
                style={{
                  display: "flex",
                  alignItems: "center",
                  justifyContent: "space-between",
                  gap: 8,
                  padding: "6px 8px",
                  borderRadius: 8,
                  border: "1px solid var(--klyro-border)",
                  background: "rgba(255,255,255,0.02)",
                  fontSize: 11,
                }}
              >
                <div style={{ display: "flex", flexDirection: "column", gap: 2 }}>
                  <div style={{ display: "flex", gap: 6, alignItems: "center", flexWrap: "wrap" }}>
                    <strong>{rec.displayName}</strong>
                    <code>{rec.tag}</code>
                    <span className="klyro-badge-muted">~{rec.estimatedDownloadGb.toFixed(1)} GB</span>
                    {rec.recommended && <span className="klyro-badge-muted">{t.setup.recommendedBadge}</span>}
                    {rec.supportsVision && <span className="klyro-badge-muted">{t.setup.visionBadge}</span>}
                    {rec.supportsHebrew && <span className="klyro-badge-muted">{t.setup.hebrewBadge}</span>}
                    {!rec.diskSpaceSufficient && (
                      <span style={{ color: "#fbbf24" }}>{t.setup.lowDiskWarning}</span>
                    )}
                  </div>
                  <span style={{ color: "var(--klyro-text-muted)" }}>{rec.reason}</span>
                </div>
                <button
                  type="button"
                  className="klyro-chip-btn"
                  disabled={activePulling || alreadyInstalled}
                  onClick={() =>
                    setPendingConsent({
                      kind: "pull",
                      tag: rec.tag,
                      label: `ollama pull ${rec.tag} (~${rec.estimatedDownloadGb.toFixed(1)} GB)`,
                    })
                  }
                >
                  {alreadyInstalled ? t.setup.ollamaInstalled : t.setup.pullBtn}
                </button>
              </div>
            );
          })}
        </div>
      )}

      <div style={{ display: "flex", gap: 6, alignItems: "center" }}>
        <input
          type="text"
          value={manualTag}
          onChange={(e) => setManualTag(e.target.value)}
          placeholder={t.setup.manualTagPlaceholder}
          style={{
            flex: 1,
            padding: "6px 8px",
            borderRadius: 8,
            border: "1px solid var(--klyro-border)",
            background: "rgba(255,255,255,0.04)",
            color: "var(--klyro-text-primary)",
            fontSize: 11,
          }}
        />
        <button
          type="button"
          className="klyro-chip-btn"
          disabled={activePulling || !manualTag.trim()}
          onClick={() => {
            const tag = manualTag.trim();
            setPendingConsent({ kind: "pull", tag, label: `ollama pull ${tag}` });
          }}
        >
          {t.setup.pullBtn}
        </button>
      </div>

      <div style={{ display: "flex", flexDirection: "column", gap: 4 }}>
        <span style={{ fontSize: 11, fontWeight: 600, color: "var(--klyro-text-secondary)" }}>
          {t.setup.installedHeading} ({installedModels.length})
        </span>
        {installedModels.length === 0 ? (
          <span style={{ fontSize: 11, color: "var(--klyro-text-muted)" }}>{t.setup.noInstalledModels}</span>
        ) : (
          installedModels.map((m) => (
            <div
              key={m.name}
              style={{
                display: "flex",
                justifyContent: "space-between",
                alignItems: "center",
                padding: "4px 8px",
                borderRadius: 8,
                border: "1px solid var(--klyro-border)",
                fontSize: 11,
              }}
            >
              <span style={{ display: "inline-flex", gap: 4, alignItems: "center", flexWrap: "wrap" }}>
                <code>{m.name}</code>{" "}
                {m.parameterSize ? `· ${m.parameterSize}` : ""}{" "}
                {m.sizeBytes > 0 ? `· ${(m.sizeBytes / (1024 * 1024 * 1024)).toFixed(1)} GB` : ""}
                {m.supportsVision && <span className="klyro-cap-badge">Vision</span>}
                {m.supportsTools && <span className="klyro-cap-badge">Tools</span>}
                {m.supportsThinking && <span className="klyro-cap-badge">Think</span>}
                {m.isCloudTag && <span className="klyro-cap-badge klyro-cap-badge--warn">:cloud</span>}
              </span>
              <button
                type="button"
                className="klyro-chip-btn"
                onClick={() =>
                  setPendingConsent({ kind: "delete", tag: m.name, label: `Delete ${m.name}` })
                }
              >
                {t.setup.deleteBtn}
              </button>
            </div>
          ))
        )}
      </div>

      {setupStatus && !setupStatus.firstRunCompleted && (
        <div style={{ display: "flex", justifyContent: "flex-end" }}>
          <button type="button" className="klyro-send-btn" onClick={onCompleteSetup}>
            {t.setup.completeSetupBtn}
          </button>
        </div>
      )}
    </div>
  );
};
