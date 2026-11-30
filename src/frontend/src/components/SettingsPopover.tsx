import { useState } from "react";
import type { Locale, TranslationCatalog } from "../localization/i18n";
import type { AnchorMode, HotkeyModifier } from "../protocols/bridge";

interface SettingsPopoverProps {
  locale: Locale;
  onChangeLocale: (locale: Locale) => void;
  anchorMode: AnchorMode;
  onChangeAnchorMode: (mode: AnchorMode) => void;
  desktopControlEnabled: boolean;
  onChangeDesktopControl: (enabled: boolean) => void;
  hotkeyShortcut: string;
  hotkeyRegistered: boolean;
  hotkeyCollision: boolean;
  hotkeyMessage: string;
  onApplyHotkey: (modifiers: HotkeyModifier[], key: string) => Promise<void>;
  nativeAttached: boolean;
  dpi: number;
  workAreaWidthDip: number;
  workAreaHeightDip: number;
  reducedMotion: boolean;
  tSettings: TranslationCatalog["settings"];
  tCommon: TranslationCatalog["common"];
}

const ALL_MODIFIERS: HotkeyModifier[] = ["Ctrl", "Alt", "Shift"];
const ALLOWED_KEYS = ["K", "J", "L", "M", "Space"];

export function SettingsPopover({
  locale,
  onChangeLocale,
  anchorMode,
  onChangeAnchorMode,
  desktopControlEnabled,
  onChangeDesktopControl,
  hotkeyShortcut,
  hotkeyRegistered,
  hotkeyCollision,
  hotkeyMessage,
  onApplyHotkey,
  nativeAttached,
  dpi,
  workAreaWidthDip,
  workAreaHeightDip,
  reducedMotion,
  tSettings,
  tCommon,
}: SettingsPopoverProps) {
  const [mods, setMods] = useState<HotkeyModifier[]>(["Alt", "Shift"]);
  const [key, setKey] = useState<string>("K");
  const [saving, setSaving] = useState(false);
  const isHe = locale === "he-IL";

  const toggleMod = (mod: HotkeyModifier) => {
    setMods((prev) => {
      if (prev.includes(mod)) {
        return prev.length > 1 ? prev.filter((m) => m !== mod) : prev;
      }
      return [...prev, mod];
    });
  };

  const handleApply = async () => {
    if (!nativeAttached || mods.length === 0) return;
    setSaving(true);
    try {
      await onApplyHotkey(mods, key);
    } finally {
      setSaving(false);
    }
  };

  return (
    <div className="klyro-settings-page" role="region" aria-label={tSettings.title}>
      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">{tCommon.languageLabel}</span>
          <div className="klyro-seg">
            <button
              type="button"
              className={`klyro-seg-btn ${locale === "en-US" ? "klyro-seg-btn--active" : ""}`}
              onClick={() => onChangeLocale("en-US")}
            >
              {tCommon.english}
            </button>
            <button
              type="button"
              className={`klyro-seg-btn ${locale === "he-IL" ? "klyro-seg-btn--active" : ""}`}
              onClick={() => onChangeLocale("he-IL")}
            >
              {tCommon.hebrew}
            </button>
          </div>
        </div>
      </section>

      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">{isHe ? "מיקום חלונית" : "Window Anchor"}</span>
          <div className="klyro-seg">
            <button
              type="button"
              className={`klyro-seg-btn ${anchorMode === "top_notch" ? "klyro-seg-btn--active" : ""}`}
              onClick={() => onChangeAnchorMode("top_notch")}
            >
              {isHe ? "חלונית עליונה" : "Top Notch"}
            </button>
            <button
              type="button"
              className={`klyro-seg-btn ${anchorMode === "cursor" ? "klyro-seg-btn--active" : ""}`}
              onClick={() => onChangeAnchorMode("cursor")}
            >
              {isHe ? "ליד העכבר" : "Cursor"}
            </button>
          </div>
        </div>
      </section>

      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">
            {isHe ? "שליטה בשולחן העבודה (כבוי כברירת מחדל)" : "Desktop Control (Off by Default)"}
          </span>
          <button
            type="button"
            className={`klyro-pill-toggle ${desktopControlEnabled ? "klyro-pill-toggle--active" : ""}`}
            aria-pressed={desktopControlEnabled}
            onClick={() => onChangeDesktopControl(!desktopControlEnabled)}
          >
            {desktopControlEnabled ? (isHe ? "מופעל" : "Enabled") : (isHe ? "כבוי" : "Disabled")}
          </button>
        </div>
        <p className="klyro-muted klyro-no-margin">
          {isHe
            ? "כאשר מופעל, Klyro מבקש אישור מפורש לפני הפעלת עכבר או מקלדת ב-Notepad או בחלון הבדיקה. לחץ Escape או עצור בכל רגע."
            : "When enabled, Klyro asks for explicit approval before operating mouse or keyboard in Notepad or the test window. Press Escape or Stop anytime."}
        </p>
      </section>

      <section className="klyro-settings-card">
        <div className="klyro-popover-row">
          <span className="klyro-field-label">{tSettings.hotkeySection}</span>
          <span
            className={`klyro-pill ${
              hotkeyCollision ? "klyro-pill--err" : hotkeyRegistered ? "klyro-pill--ok" : "klyro-pill--muted"
            }`}
          >
            <span className="klyro-mono">{hotkeyShortcut}</span>
            {hotkeyCollision ? ` · ${tSettings.hotkeyCollision}` : hotkeyRegistered ? ` · ${tSettings.hotkeyActive}` : ""}
          </span>
        </div>
        <div className="klyro-hotkey-builder">
          {ALL_MODIFIERS.map((m) => (
            <button
              key={m}
              type="button"
              className={`klyro-chip ${mods.includes(m) ? "klyro-chip--selected" : ""}`}
              onClick={() => toggleMod(m)}
            >
              {m}
            </button>
          ))}
          <select
            aria-label={tSettings.hotkeySection}
            className="klyro-select klyro-mono"
            value={key}
            onChange={(e) => setKey(e.target.value)}
          >
            {ALLOWED_KEYS.map((k) => (
              <option key={k} value={k}>
                {k}
              </option>
            ))}
          </select>
          <button
            type="button"
            className="klyro-btn klyro-btn--primary klyro-btn--sm"
            disabled={!nativeAttached || saving}
            onClick={() => void handleApply()}
          >
            {tSettings.applyHotkey}
          </button>
        </div>
        {hotkeyMessage && <div className="klyro-muted">{hotkeyMessage}</div>}
      </section>

      <section className="klyro-settings-card">
        <span className="klyro-field-label">{tSettings.displaySection}</span>
        <div className="klyro-meta-grid">
          <div>
            <span className="klyro-muted">{tSettings.dpiLabel}: </span>
            <span className="klyro-mono">{dpi} ({Math.round((dpi / 96) * 100)}%)</span>
          </div>
          <div>
            <span className="klyro-muted">{tSettings.workAreaLabel}: </span>
            <span className="klyro-mono">
              {workAreaWidthDip}&times;{workAreaHeightDip}
            </span>
          </div>
          <div>
            <span className="klyro-muted">{tSettings.motionLabel}: </span>
            <span>{reducedMotion ? tSettings.motionReduced : tSettings.motionStandard}</span>
          </div>
        </div>
      </section>

      <section className="klyro-settings-card">
        <span className="klyro-field-label">{tSettings.privacySection}</span>
        <p className="klyro-muted klyro-no-margin">{tSettings.privacySummary}</p>
        <p className="klyro-muted klyro-no-margin">{tSettings.autostartNote}</p>
      </section>
    </div>
  );
}
