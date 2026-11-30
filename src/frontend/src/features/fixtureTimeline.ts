import type { Locale } from "../localization/i18n";

export type TimelineStage =
  | "queued"
  | "preparing"
  | "observing"
  | "planning"
  | "executing"
  | "verifying"
  | "completed"
  | "cancelled";

export type StepOutcome = "pending" | "attempted" | "verified" | "cancelled";

export interface FixtureStep {
  id: string;
  title: string;
  stage: TimelineStage;
  targetApp: string;
  outcome: StepOutcome;
  timestamp: string;
  technicalNote: string;
}

export interface FixtureRun {
  id: string;
  prompt: string;
  attachmentCount: number;
  stage: TimelineStage;
  isThinking: boolean;
  planSummary: string;
  steps: FixtureStep[];
}

function nowTimeString(): string {
  const d = new Date();
  return d.toTimeString().slice(0, 8);
}

export function createFixtureRun(prompt: string, attachmentCount: number, locale: Locale): FixtureRun {
  const isHe = locale === "he-IL";
  const cleanPrompt = prompt.trim() || (isHe ? "(קבצים מצורפים בלבד)" : "(attachments only)");
  const shortPrompt = cleanPrompt.length > 72 ? `${cleanPrompt.slice(0, 72)}…` : cleanPrompt;

  const planSummary = isHe
    ? `תוכנית תרחיש דטרמיניסטית עבור "${shortPrompt}" (${attachmentCount} קבצים מצורפים): 1) אימות הקשר מקומי, 2) בדיקת מבנה חלון יעד (סימולציה), 3) אימות תוצאה נצפית ללא הפעלת כלים אמיתיים.`
    : `Deterministic M1 fixture plan for "${shortPrompt}" (${attachmentCount} attachment(s)): 1) validate local request context, 2) inspect fixture target state (simulated), 3) verify observable postcondition without executing real OS actions.`;

  const ts = nowTimeString();
  const steps: FixtureStep[] = isHe
    ? [
        {
          id: "step-1",
          title: "רישום בקשה בתור המקומי",
          stage: "preparing",
          targetApp: "Klyro.Core (Fixture)",
          outcome: "pending",
          timestamp: ts,
          technicalNote: "fixture.intake -> schemaVersion=1, no real OS side effects",
        },
        {
          id: "step-2",
          title: "בדיקת חלון יעד ויצירת תוכנית צעדים",
          stage: "planning",
          targetApp: "KlyroAutomationFixture (Planned M4)",
          outcome: "pending",
          timestamp: ts,
          technicalNote: "fixture.plan -> 3 bounded steps, risk=R0 (observe)",
        },
        {
          id: "step-3",
          title: "אימות מצב סופי ודיווח תוצאה",
          stage: "verifying",
          targetApp: "Klyro.UI (Fixture)",
          outcome: "pending",
          timestamp: ts,
          technicalNote: "fixture.verify -> postcondition checked deterministically",
        },
      ]
    : [
        {
          id: "step-1",
          title: "Register request in local fixture queue",
          stage: "preparing",
          targetApp: "Klyro.Core (Fixture)",
          outcome: "pending",
          timestamp: ts,
          technicalNote: "fixture.intake -> schemaVersion=1, zero OS side effects",
        },
        {
          id: "step-2",
          title: "Observe fixture target & build bounded plan",
          stage: "planning",
          targetApp: "KlyroAutomationFixture (Planned M4)",
          outcome: "pending",
          timestamp: ts,
          technicalNote: "fixture.plan -> 3 bounded steps, risk=R0 (observe)",
        },
        {
          id: "step-3",
          title: "Verify postcondition and summarize result",
          stage: "verifying",
          targetApp: "Klyro.UI (Fixture)",
          outcome: "pending",
          timestamp: ts,
          technicalNote: "fixture.verify -> postcondition confirmed deterministically",
        },
      ];

  return {
    id: `fix_${Date.now().toString(36)}`,
    prompt: cleanPrompt,
    attachmentCount,
    stage: "queued",
    isThinking: true,
    planSummary,
    steps,
  };
}

export function advanceFixtureRun(run: FixtureRun, tick: number): FixtureRun {
  if (run.stage === "cancelled" || run.stage === "completed") {
    return run;
  }
  const ts = nowTimeString();
  const nextSteps = run.steps.map((s) => ({ ...s }));

  if (tick === 1) {
    if (nextSteps[0]) {
      nextSteps[0].outcome = "verified";
      nextSteps[0].timestamp = ts;
    }
    return { ...run, stage: "planning", isThinking: true, steps: nextSteps };
  }

  if (tick === 2) {
    if (nextSteps[1]) {
      nextSteps[1].outcome = "attempted";
      nextSteps[1].timestamp = ts;
    }
    return { ...run, stage: "executing", isThinking: false, steps: nextSteps };
  }

  if (tick === 3) {
    if (nextSteps[1]) {
      nextSteps[1].outcome = "verified";
      nextSteps[1].timestamp = ts;
    }
    if (nextSteps[2]) {
      nextSteps[2].outcome = "attempted";
      nextSteps[2].timestamp = ts;
    }
    return { ...run, stage: "verifying", isThinking: false, steps: nextSteps };
  }

  if (nextSteps[2]) {
    nextSteps[2].outcome = "verified";
    nextSteps[2].timestamp = ts;
  }
  return { ...run, stage: "completed", isThinking: false, steps: nextSteps };
}

export function cancelFixtureRun(run: FixtureRun): FixtureRun {
  if (run.stage === "completed" || run.stage === "cancelled") {
    return run;
  }
  const ts = nowTimeString();
  const nextSteps = run.steps.map((s) =>
    s.outcome === "verified" ? s : { ...s, outcome: "cancelled" as const, timestamp: ts },
  );
  return {
    ...run,
    stage: "cancelled",
    isThinking: false,
    steps: nextSteps,
  };
}
