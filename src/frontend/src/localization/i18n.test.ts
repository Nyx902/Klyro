import { describe, expect, it } from "vitest";
import { TRANSLATIONS, getDirection } from "./i18n";

function collectLeafKeys(obj: Record<string, unknown>, prefix = ""): string[] {
  const keys: string[] = [];
  for (const [k, v] of Object.entries(obj)) {
    const full = prefix ? `${prefix}.${k}` : k;
    if (typeof v === "object" && v !== null && !Array.isArray(v)) {
      keys.push(...collectLeafKeys(v as Record<string, unknown>, full));
    } else {
      keys.push(full);
    }
  }
  return keys.sort();
}

describe("Localization (en-US & he-IL RTL)", () => {
  it("keeps 100% translation key parity between English and Hebrew", () => {
    const enKeys = collectLeafKeys(TRANSLATIONS["en-US"] as unknown as Record<string, unknown>);
    const heKeys = collectLeafKeys(TRANSLATIONS["he-IL"] as unknown as Record<string, unknown>);
    expect(heKeys).toEqual(enKeys);
  });

  it("maps locales to accurate text directions", () => {
    expect(getDirection("en-US")).toBe("ltr");
    expect(getDirection("he-IL")).toBe("rtl");
  });
});
