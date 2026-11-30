import type { TranslationCatalog } from "../localization/i18n";
import type {
  DesktopWindowInfo,
  OcrWindowSnapshot,
  UiaNodeInfo,
  UiaTreeSnapshot,
  WindowCaptureSnapshot,
} from "../protocols/bridge";

interface ObservePanelProps {
  windows: DesktopWindowInfo[];
  selectedHwnd: string;
  onSelectHwnd: (hwnd: string) => void;
  tree: UiaTreeSnapshot | null;
  capture: WindowCaptureSnapshot | null;
  ocrResult: OcrWindowSnapshot | null;
  busy: boolean;
  onRefreshWindows: () => void;
  onInspect: (hwnd: string) => void;
  onCapture: (hwnd: string) => void;
  onOcr: (hwnd: string) => void;
  onClearCapture: () => void;
  onHighlightNode: (node: UiaNodeInfo) => void;
  tObserve: TranslationCatalog["observe"];
}

export function ObservePanel({
  windows,
  selectedHwnd,
  onSelectHwnd,
  tree,
  capture,
  ocrResult,
  busy,
  onRefreshWindows,
  onInspect,
  onCapture,
  onOcr,
  onClearCapture,
  onHighlightNode,
  tObserve,
}: ObservePanelProps) {
  return (
    <section className="klyro-chat-wrap" aria-live="polite">
      <div className="klyro-timeline-head">
        <div className="klyro-timeline-head-actions">
          <button
            type="button"
            className="klyro-btn klyro-btn--primary klyro-btn--sm"
            disabled={busy}
            onClick={onRefreshWindows}
          >
            {tObserve.refreshWindows}
          </button>
          <button
            type="button"
            className="klyro-chip"
            disabled={busy || !selectedHwnd}
            onClick={() => selectedHwnd && onInspect(selectedHwnd)}
          >
            {tObserve.inspectUia}
          </button>
          <button
            type="button"
            className="klyro-chip"
            disabled={busy || !selectedHwnd}
            onClick={() => selectedHwnd && onCapture(selectedHwnd)}
          >
            {tObserve.captureWindow}
          </button>
          <button
            type="button"
            className="klyro-chip"
            disabled={busy || !selectedHwnd}
            onClick={() => selectedHwnd && onOcr(selectedHwnd)}
          >
            {tObserve.ocrWindow}
          </button>
        </div>
        {capture?.ok && (
          <button type="button" className="klyro-chip" onClick={onClearCapture}>
            {tObserve.clearCapture}
          </button>
        )}
      </div>

      {windows.length === 0 ? (
        <div className="klyro-chat-empty">
          <p className="klyro-muted klyro-no-margin">{tObserve.noWindows}</p>
          <p className="klyro-muted klyro-no-margin">{tObserve.captureActiveNotice}</p>
        </div>
      ) : (
        <ul className="klyro-model-list">
          {windows.slice(0, 12).map((w) => (
            <li key={w.hwnd}>
              <button
                type="button"
                className={`klyro-model-item ${selectedHwnd === w.hwnd ? "klyro-model-item--active" : ""}`}
                onClick={() => onSelectHwnd(w.hwnd)}
              >
                <span className="klyro-attachment-name" dir="auto">
                  {w.title}
                </span>
                <span className="klyro-muted klyro-mono">
                  {w.processName} &middot; {w.width}&times;{w.height}
                </span>
              </button>
            </li>
          ))}
        </ul>
      )}

      {capture?.ok && capture.pngBase64 && (
        <div className="klyro-capture-box">
          <div className="klyro-muted">
            {tObserve.captureActiveNotice}{" "}
            <span className="klyro-mono">
              ({capture.widthPx}&times;{capture.heightPx} @ {capture.dpi} DPI)
            </span>
          </div>
          <img
            src={`data:image/png;base64,${capture.pngBase64}`}
            alt="Scoped window capture"
            className="klyro-capture-img"
          />
        </div>
      )}

      {ocrResult && (
        <div className="klyro-task-detail">
          <div className="klyro-timeline-head">
            <span className="klyro-section-label">{tObserve.ocrResultTitle}</span>
            <span className="klyro-pill klyro-pill--muted klyro-mono">
              {ocrResult.languageTag || "auto"} · {ocrResult.lines.length}
            </span>
          </div>
          <pre
            className="klyro-mono"
            dir="auto"
            style={{
              margin: 0,
              whiteSpace: "pre-wrap",
              fontSize: 11,
              color: "var(--klyro-text-secondary)",
              maxHeight: 140,
              overflowY: "auto",
            }}
          >
            {ocrResult.ok
              ? ocrResult.fullText || tObserve.ocrNoText
              : ocrResult.errorDetail || tObserve.ocrNoText}
          </pre>
        </div>
      )}

      {tree && (
        <div className="klyro-task-detail">
          <div className="klyro-timeline-head">
            <span className="klyro-section-label" dir="auto">
              {tree.windowTitle || tree.hwnd}
            </span>
            <span className="klyro-pill klyro-pill--muted klyro-mono">
              {tree.nodes.length} {tObserve.controlsFound}
              {tree.truncated ? "+" : ""}
            </span>
          </div>
          <div className="klyro-muted">{tObserve.highlightHint}</div>
          <ul className="klyro-model-list">
            {tree.nodes.slice(0, 40).map((n, idx) => (
              <li key={`${n.automationId}_${idx}`}>
                <button
                  type="button"
                  className="klyro-model-item"
                  onClick={() => onHighlightNode(n)}
                >
                  <span className="klyro-attachment-name" dir="auto">
                    [{n.controlType}] {n.name || n.automationId || "(unnamed)"}
                  </span>
                  <span className="klyro-muted klyro-mono">
                    {n.width}&times;{n.height}
                  </span>
                </button>
              </li>
            ))}
          </ul>
        </div>
      )}
    </section>
  );
}
