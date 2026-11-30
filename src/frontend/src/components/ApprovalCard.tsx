import type { TranslationCatalog } from "../localization/i18n";
import type { ApprovalChallenge, ApprovalDecision } from "../protocols/bridge";

interface ApprovalCardProps {
  challenge: ApprovalChallenge;
  busy: boolean;
  onDecision: (decision: ApprovalDecision) => void;
  tTasks: TranslationCatalog["tasks"];
}

export function ApprovalCard({ challenge, busy, onDecision, tTasks }: ApprovalCardProps) {
  return (
    <section className="klyro-approval-card" role="alertdialog" aria-label={tTasks.approvalTitle}>
      <div className="klyro-timeline-head">
        <span className="klyro-section-label">{tTasks.approvalTitle}</span>
        <span className="klyro-pill klyro-pill--warn klyro-mono">{challenge.risk}</span>
      </div>

      <div className="klyro-approval-meta">
        <div>
          <span className="klyro-muted">{tTasks.approvalTarget}: </span>
          <span className="klyro-mono">
            {challenge.targetApp} &mdash; {challenge.targetDetail}
          </span>
        </div>
        <div>
          <span className="klyro-muted">{tTasks.approvalEffects}: </span>
          <span>{challenge.sideEffectSummary}</span>
        </div>
      </div>

      <div className="klyro-approval-preview">
        <div className="klyro-field-label">{tTasks.approvalPreview}</div>
        <div className="klyro-msg-body" dir="auto">
          {challenge.previewText}
        </div>
        <div className="klyro-muted klyro-mono">
          {tTasks.approvalDigest}: {challenge.previewDigest.slice(0, 16)}&hellip;
        </div>
      </div>

      <div className="klyro-approval-actions">
        <button
          type="button"
          className="klyro-btn"
          disabled={busy}
          onClick={() => onDecision("deny")}
        >
          {tTasks.denyAction}
        </button>
        <button
          type="button"
          className="klyro-btn klyro-btn--danger"
          disabled={busy}
          onClick={() => onDecision("cancel_task")}
        >
          {tTasks.cancelTask}
        </button>
        <button
          type="button"
          className="klyro-btn klyro-btn--primary"
          disabled={busy}
          onClick={() => onDecision("approve_once")}
        >
          {tTasks.approveOnce}
        </button>
      </div>
    </section>
  );
}
