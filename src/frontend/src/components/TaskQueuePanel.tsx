import { useState } from "react";
import type { TranslationCatalog } from "../localization/i18n";
import type { ApprovalDecision, ScheduleJobInfo, TaskQueueSnapshot } from "../protocols/bridge";
import { ApprovalCard } from "./ApprovalCard";
import { ThinkingStatus } from "./ThinkingStatus";

interface TaskQueuePanelProps {
  snapshot: TaskQueueSnapshot | null;
  includeSensitiveStep: boolean;
  onToggleSensitive: (next: boolean) => void;
  busy: boolean;
  onApprove: (taskId: string, actionId: string, previewDigest: string, decision: ApprovalDecision) => void;
  onCancelTask: (taskId: string) => void;
  onEmergencyStop: () => void;
  schedules: ScheduleJobInfo[];
  onUpsertSchedule: (title: string, prompt: string, intervalMinutes: number) => void;
  onToggleSchedule: (id: string, enabled: boolean) => void;
  onDeleteSchedule: (id: string) => void;
  tTasks: TranslationCatalog["tasks"];
  tThinking: TranslationCatalog["thinking"];
  tCommon: TranslationCatalog["common"];
}

export function TaskQueuePanel({
  snapshot,
  includeSensitiveStep,
  onToggleSensitive,
  busy,
  onApprove,
  onCancelTask,
  onEmergencyStop,
  schedules,
  onUpsertSchedule,
  onToggleSchedule,
  onDeleteSchedule,
  tTasks,
  tThinking,
  tCommon,
}: TaskQueuePanelProps) {
  const [schedTitle, setSchedTitle] = useState("");
  const [schedPrompt, setSchedPrompt] = useState("");
  const [schedMins, setSchedMins] = useState(15);
  const tasks = snapshot?.tasks ?? [];
  const activeTask =
    tasks.find((t) => t.taskId === snapshot?.activeTaskId) ??
    (tasks.length > 0 ? tasks[tasks.length - 1] : null);
  const hasActiveOrQueued = tasks.some(
    (t) => t.status === "running" || t.status === "awaiting_approval" || t.status === "queued",
  );

  return (
    <section className="klyro-chat-wrap" aria-live="polite">
      <div className="klyro-timeline-head">
        <label className="klyro-checkbox-label">
          <input
            type="checkbox"
            checked={includeSensitiveStep}
            onChange={(e) => onToggleSensitive(e.target.checked)}
          />
          <span>{tTasks.includeSensitiveToggle}</span>
        </label>
        <button
          type="button"
          className="klyro-btn klyro-btn--danger klyro-btn--sm"
          title={tTasks.emergencyStopHint}
          onClick={onEmergencyStop}
        >
          {tTasks.emergencyStop}
        </button>
      </div>

      {!activeTask ? (
        <div className="klyro-chat-empty">
          <p className="klyro-muted klyro-no-margin">{tTasks.emptyQueue}</p>
          <p className="klyro-muted klyro-no-margin">{tTasks.emergencyStopHint}</p>
        </div>
      ) : (
        <div className="klyro-task-detail">
          <div className="klyro-timeline-head">
            <div className="klyro-timeline-title-group">
              <span className="klyro-section-label" dir="auto">
                {activeTask.prompt}
              </span>
              <span
                className={`klyro-pill ${
                  activeTask.status === "completed"
                    ? "klyro-pill--ok"
                    : activeTask.status === "awaiting_approval" || activeTask.status === "partially_completed"
                      ? "klyro-pill--warn"
                      : activeTask.status === "cancelled" || activeTask.status === "failed"
                        ? "klyro-pill--err"
                        : "klyro-pill--accent"
                }`}
              >
                {tTasks.statuses[activeTask.status]}
              </span>
            </div>
            <div className="klyro-timeline-head-actions">
              <span className="klyro-muted klyro-mono">
                {activeTask.verifiedSteps}/{activeTask.totalSteps} {tTasks.verifiedCount}
              </span>
              {hasActiveOrQueued && activeTask.taskId === snapshot?.activeTaskId && (
                <button
                  type="button"
                  className="klyro-chip"
                  disabled={busy}
                  onClick={() => onCancelTask(activeTask.taskId)}
                >
                  {tCommon.cancel}
                </button>
              )}
            </div>
          </div>

          <ThinkingStatus
            isThinking={activeTask.status === "running"}
            summary={activeTask.planSummary}
            t={tThinking}
          />

          {activeTask.pendingApproval && (
            <ApprovalCard
              challenge={activeTask.pendingApproval}
              busy={busy}
              onDecision={(decision) =>
                onApprove(
                  activeTask.taskId,
                  activeTask.pendingApproval!.actionId,
                  activeTask.pendingApproval!.previewDigest,
                  decision,
                )
              }
              tTasks={tTasks}
            />
          )}

          <ol className="klyro-step-list">
            {activeTask.steps.map((s) => (
              <li key={s.actionId} className={`klyro-step-row klyro-step-row--${s.status}`}>
                <div className="klyro-step-main">
                  <span className="klyro-step-dot" aria-hidden="true" />
                  <div className="klyro-step-text">
                    <div className="klyro-step-title">{s.title}</div>
                    <div className="klyro-step-meta">
                      <span className="klyro-mono">{s.operation}</span>
                      <span className="klyro-mono">{s.risk}</span>
                      {s.evidence && <span>{s.evidence}</span>}
                    </div>
                  </div>
                </div>
                <span className={`klyro-step-badge klyro-step-badge--${s.status}`}>{s.status}</span>
              </li>
            ))}
          </ol>

          {activeTask.summaryMessage && <div className="klyro-muted">{activeTask.summaryMessage}</div>}
        </div>
      )}

      {tasks.length > 1 && (
        <div className="klyro-queue-summary">
          <div className="klyro-field-label">{tTasks.queuedListTitle}</div>
          <ul className="klyro-model-list">
            {tasks
              .slice()
              .reverse()
              .slice(0, 5)
              .map((item) => (
                <li key={item.taskId} className="klyro-queue-item">
                  <span className="klyro-attachment-name" dir="auto">
                    {item.prompt}
                  </span>
                  <span className="klyro-pill klyro-pill--muted">{tTasks.statuses[item.status]}</span>
                </li>
              ))}
          </ul>
        </div>
      )}

      <div className="klyro-queue-summary">
        <div className="klyro-field-label">{tTasks.schedulesTitle}</div>
        <div style={{ display: "flex", gap: 6, flexWrap: "wrap", alignItems: "center" }}>
          <input
            type="text"
            value={schedTitle}
            onChange={(e) => setSchedTitle(e.target.value)}
            placeholder={tTasks.scheduleTitlePlaceholder}
            style={{
              flex: "1 1 120px",
              padding: "4px 8px",
              borderRadius: 8,
              border: "1px solid var(--klyro-border)",
              background: "rgba(255,255,255,0.04)",
              color: "var(--klyro-text-primary)",
              fontSize: 11,
            }}
          />
          <input
            type="text"
            value={schedPrompt}
            onChange={(e) => setSchedPrompt(e.target.value)}
            placeholder={tTasks.schedulePromptPlaceholder}
            style={{
              flex: "2 1 180px",
              padding: "4px 8px",
              borderRadius: 8,
              border: "1px solid var(--klyro-border)",
              background: "rgba(255,255,255,0.04)",
              color: "var(--klyro-text-primary)",
              fontSize: 11,
            }}
          />
          <input
            type="number"
            min={5}
            max={1440}
            value={schedMins}
            onChange={(e) => setSchedMins(Math.max(5, Number(e.target.value) || 5))}
            style={{
              width: 58,
              padding: "4px 6px",
              borderRadius: 8,
              border: "1px solid var(--klyro-border)",
              background: "rgba(255,255,255,0.04)",
              color: "var(--klyro-text-primary)",
              fontSize: 11,
            }}
          />
          <span className="klyro-muted">{tTasks.scheduleMinutesUnit}</span>
          <button
            type="button"
            className="klyro-chip"
            disabled={!schedTitle.trim() || !schedPrompt.trim()}
            onClick={() => {
              onUpsertSchedule(schedTitle.trim(), schedPrompt.trim(), Math.max(5, schedMins));
              setSchedTitle("");
              setSchedPrompt("");
            }}
          >
            {tTasks.addSchedule}
          </button>
        </div>

        {schedules.length === 0 ? (
          <div className="klyro-muted">{tTasks.scheduleEmpty}</div>
        ) : (
          <ul className="klyro-model-list">
            {schedules.map((job) => (
              <li key={job.id} className="klyro-queue-item">
                <span className="klyro-attachment-name" dir="auto">
                  {job.title} ({job.intervalMinutes} {tTasks.scheduleMinutesUnit}) · {job.lastStatus}
                </span>
                <div style={{ display: "flex", gap: 4 }}>
                  <button
                    type="button"
                    className="klyro-chip"
                    onClick={() => onToggleSchedule(job.id, !job.enabled)}
                  >
                    {job.enabled ? "ON" : "OFF"}
                  </button>
                  <button
                    type="button"
                    className="klyro-chip"
                    onClick={() => onDeleteSchedule(job.id)}
                  >
                    ×
                  </button>
                </div>
              </li>
            ))}
          </ul>
        )}
      </div>
    </section>
  );
}
