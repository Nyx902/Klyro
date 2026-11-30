import type { VoiceTurnState } from "../protocols/bridge";

interface VoiceWaveformProps {
  turnState: VoiceTurnState;
  inputLevel: number;
  outputLevel: number;
  bars?: number[] | undefined;
  compact?: boolean;
}

const CENTER_WEIGHTS = [0.45, 0.6, 0.78, 0.92, 1.0, 0.96, 0.85, 0.72, 0.72, 0.85, 0.96, 1.0, 0.92, 0.78, 0.6, 0.45];

export function VoiceWaveform({
  turnState,
  inputLevel,
  outputLevel,
  bars,
  compact = false,
}: VoiceWaveformProps) {
  const barCount = compact ? 8 : 16;
  const activeLevel = turnState === "speaking" ? Math.max(outputLevel, inputLevel * 0.3) : inputLevel;

  const computedHeights = Array.from({ length: barCount }, (_, idx) => {
    if (turnState === "muted" || turnState === "error" || turnState === "idle") {
      return compact ? 3 : 4;
    }
    if (turnState === "thinking") {
      return compact ? 6 : 8;
    }
    const rawIdx = compact ? idx * 2 : idx;
    const bandVal = bars && bars.length >= 16 ? (bars[rawIdx] ?? 0) : activeLevel;
    const weighted = turnState === "speaking"
      ? outputLevel * (CENTER_WEIGHTS[rawIdx] ?? 0.7)
      : Math.max(bandVal, activeLevel * (CENTER_WEIGHTS[rawIdx] ?? 0.6));
    const maxPx = compact ? 16 : 24;
    const minPx = compact ? 3 : 4;
    return Math.round(minPx + Math.min(1, Math.max(0, weighted)) * (maxPx - minPx));
  });

  return (
    <div
      className={`klyro-waveform klyro-waveform--${turnState} ${compact ? "klyro-waveform--compact" : ""}`}
      role="img"
      aria-label={`Voice state: ${turnState}`}
    >
      {computedHeights.map((h, i) => (
        <span
          key={i}
          className="klyro-waveform-bar"
          style={{ height: `${h}px` }}
        />
      ))}
    </div>
  );
}
