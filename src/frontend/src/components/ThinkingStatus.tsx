import * as React from "react";
import { useState } from "react";
import type { TranslationCatalog } from "../localization/i18n";

export interface ThinkingStatusProps {
  isThinking: boolean;
  summary: string;
  t: TranslationCatalog["thinking"];
  defaultOpen?: boolean;
}

export const ThinkingStatus = React.memo(function ThinkingStatus({
  isThinking,
  summary,
  t,
  defaultOpen = false,
}: ThinkingStatusProps) {
  const [expanded, setExpanded] = useState(defaultOpen);
  const hasSummary = summary.trim().length > 0;
  const label = isThinking ? t.thinkingLabel : t.planLabel;

  return (
    <div className="klyro-thinking">
      <button
        type="button"
        className={`klyro-thinking-trigger ${hasSummary ? "klyro-thinking-trigger--interactive" : ""}`}
        disabled={!hasSummary}
        aria-expanded={hasSummary ? expanded : undefined}
        aria-label={expanded ? t.collapseSummaryAria : t.expandSummaryAria}
        onClick={() => hasSummary && setExpanded((prev) => !prev)}
      >
        <span className={isThinking ? "klyro-shimmer-text" : "klyro-thinking-static"}>{label}</span>
        {hasSummary && (
          <svg
            className={`klyro-chevron ${expanded ? "klyro-chevron--open" : ""}`}
            width="12"
            height="12"
            viewBox="0 0 24 24"
            fill="none"
            aria-hidden="true"
          >
            <path
              d="M9 6L15 12L9 18"
              stroke="currentColor"
              strokeWidth="2.2"
              strokeLinecap="round"
              strokeLinejoin="round"
            />
          </svg>
        )}
      </button>

      {hasSummary && expanded && (
        <div className="klyro-thinking-body" role="region" aria-label={label}>
          {summary}
        </div>
      )}
    </div>
  );
});
