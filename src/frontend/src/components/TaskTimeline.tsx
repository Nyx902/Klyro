import { useState } from "react";
import type { FixtureRun } from "../features/fixtureTimeline";
import type { TranslationCatalog } from "../localization/i18n";
import { ThinkingStatus } from "./ThinkingStatus";

interface TaskTimelineProps {
  run: FixtureRun | null;
  onCancel: () => void;
  tTimeline: TranslationCatalog["timeline"];
  tThinking: TranslationCatalog["thinking"];
  tCommon: TranslationCatalog["common"];
}

export function TaskTimeline({ run, onCancel, tTimeline, tThinking, tCommon }: TaskTimelineProps) {
  const [showTech, setShowTech] = useState(false);

  if (!run) {
    return (
      <section className="klyro-timeline-empty" aria-live="polite">
        <div className="klyro-timeline-head">
          <span className="klyro-section-label">{tTimeline.heading}</span>
          <span className="klyro-pill klyro-pill--muted">{tTimeline.fixtureBadge}</span>
        </div>
        <p className="klyro-muted">{tTimeline.emptyState}</p>
      </section>
    );
  }

  const isActive = run.stage !== "completed" && run.stage !== "cancelled";
  const stageText = tTimeline.stages[run.stage];

  return (
    <section className="klyro-timeline" aria-live="polite">
      <div className="klyro-timeline-head">
        <div className="klyro-timeline-title-group">
          <span className="klyro-section-label">{tTimeline.heading}</span>
          <span
            className={`klyro-pill ${
              run.stage === "completed"
                ? "klyro-pill--ok"
                : run.stage === "cancelled"
                  ? "klyro-pill--warn"
                  : "klyro-pill--accent"
            }`}
          >
            {stageText}
          </span>
        </div>
        <div className="klyro-timeline-head-actions">
          <span className="klyro-pill klyro-pill--muted">{tTimeline.fixtureBadge}</span>
          {isActive && (
            <button type="button" className="klyro-btn klyro-btn--danger klyro-btn--sm" onClick={onCancel}>
              {tCommon.stop}
            </button>
          )}
        </div>
      </div>

      <ThinkingStatus isThinking={run.isThinking} summary={run.planSummary} t={tThinking} />

      <ol className="klyro-step-list">
        {run.steps.map((step) => {
          const outcomeLabel =
            step.outcome === "verified"
              ? tTimeline.verified
              : step.outcome === "attempted"
                ? tTimeline.attempted
                : step.outcome === "cancelled"
                  ? tTimeline.cancelled
                  : tTimeline.pending;

          return (
            <li
              key={step.id}
              className={`klyro-step-row klyro-step-row--${step.outcome}`}
            >
              <div className="klyro-step-main">
                <span className="klyro-step-dot" aria-hidden="true" />
                <div className="klyro-step-text">
                  <div className="klyro-step-title">{step.title}</div>
                  <div className="klyro-step-meta">
                    <span>
                      {tTimeline.targetApp}: <span className="klyro-mono">{step.targetApp}</span>
                    </span>
                    <span className="klyro-mono">{step.timestamp}</span>
                  </div>
                  {showTech && <div className="klyro-step-tech klyro-mono">{step.technicalNote}</div>}
                </div>
              </div>
              <span className={`klyro-step-badge klyro-step-badge--${step.outcome}`}>{outcomeLabel}</span>
            </li>
          );
        })}
      </ol>

      <button
        type="button"
        className="klyro-link-btn"
        aria-expanded={showTech}
        onClick={() => setShowTech((v) => !v)}
      >
        {tTimeline.technicalDetails}
      </button>
    </section>
  );
}
