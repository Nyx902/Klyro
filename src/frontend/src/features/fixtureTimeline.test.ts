import { describe, expect, it } from "vitest";
import { advanceFixtureRun, cancelFixtureRun, createFixtureRun } from "./fixtureTimeline";

describe("Deterministic Milestone 1 Fixture Timeline", () => {
  it("progresses cleanly from queued -> planning -> executing -> verifying -> completed", () => {
    let run = createFixtureRun("Inspect Notepad", 1, "en-US");
    expect(run.stage).toBe("queued");
    expect(run.isThinking).toBe(true);

    run = advanceFixtureRun(run, 1);
    expect(run.stage).toBe("planning");
    expect(run.steps[0]?.outcome).toBe("verified");

    run = advanceFixtureRun(run, 2);
    expect(run.stage).toBe("executing");
    expect(run.isThinking).toBe(false);
    expect(run.steps[1]?.outcome).toBe("attempted");

    run = advanceFixtureRun(run, 3);
    expect(run.stage).toBe("verifying");
    expect(run.steps[1]?.outcome).toBe("verified");
    expect(run.steps[2]?.outcome).toBe("attempted");

    run = advanceFixtureRun(run, 4);
    expect(run.stage).toBe("completed");
    expect(run.steps.every((s) => s.outcome === "verified")).toBe(true);
  });

  it("stops deterministically on cancellation without overwriting already-verified steps", () => {
    let run = createFixtureRun("בדיקת תרחיש בעברית", 0, "he-IL");
    run = advanceFixtureRun(run, 1);
    run = cancelFixtureRun(run);

    expect(run.stage).toBe("cancelled");
    expect(run.isThinking).toBe(false);
    expect(run.steps[0]?.outcome).toBe("verified");
    expect(run.steps[1]?.outcome).toBe("cancelled");
    expect(run.steps[2]?.outcome).toBe("cancelled");

    // Subsequent ticks must be no-ops after cancellation
    const afterTick = advanceFixtureRun(run, 2);
    expect(afterTick.stage).toBe("cancelled");
  });
});
