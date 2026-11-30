# Klyro Design System Specification (`V1 Dark Matte`)

## 1. Visual Aesthetic & Color Tokens
Klyro is strictly **dark-mode only in V1** ([tokens.css](../src/frontend/src/styles/tokens.css)):
- **Surfaces:** `--klyro-canvas` (`#070709`), `--klyro-surface-1` (`#0e0f13`), `--klyro-surface-2` (`#191a20`), `--klyro-surface-3` (`#22242b`) with subtle surface vertical gradient.
- **Hairline Borders:** `--klyro-border` (`rgba(255,255,255,0.075)`), `--klyro-border-strong` (`rgba(255,255,255,0.13)`).
- **Text Hierarchy:** Primary `#f4f4f5`, Secondary `#a1a1aa`, Muted `#71717a`.
- **Monochrome Accent & Semantic Status:** Primary accent `#f4f4f5`; semantic state dots exclusively represent live runtime conditions (`--klyro-success` `#34d399`, `--klyro-warning` `#fbbf24`, `--klyro-error` `#f87171`, `--klyro-info` `#93c5fd`).

## 2. Typography & Spacing
- **UI Sans:** `"Segoe UI Variable Text", "Segoe UI", system-ui, sans-serif` (supports Latin & Hebrew).
- **Monospace:** `"Cascadia Code", "Consolas", ui-monospace, monospace` for model tags, HWNDs, SHA-256 digests, and tool names.
- **Spacing Scale:** `8px` grid with `4px` half-step (`--space-1`..`--space-6`); pill radius `999px`; notch corners `14px`–`18px`.

## 3. Explicit Notch State Machine
Every state renders honestly from actual backend or interaction state:
1. `idle` — resting collapsed capsule or quiet expanded drawer.
2. `hover` — capsule hover reveal widening subtly with live readiness indicator.
3. `compose` — non-empty draft or image attachments staged for send.
4. `thinking` — active local Ollama streaming / reasoning response.
5. `planning` — `TaskEngine` acquiring execution lease and generating/inspecting step plan.
6. `executing` — active desktop/file/process step with notch auto-collapsed and overlay highlight active.
7. `waiting_for_approval` — paused on `R3_Sensitive` SHA-256 `ApprovalChallenge` awaiting explicit user decision.
8. `success` — verified completion badge.
9. `error` — bridge, inference, or fail-closed denial alert.

## 4. Accessibility & Bilingual RTL
- Instant runtime switch between `en-US` (`dir="ltr"`) and `he-IL` (`dir="rtl"`) with logical CSS margins (`margin-inline-*`).
- Motion honors `prefers-reduced-motion: reduce` (`--duration-fast: 0ms`, `--duration-normal: 0ms`).

## 5. Desktop Overlay Grammar (`OverlayWindow`)
- **Spotlight Ring:** 3px warm amber border (`RGB(251,191,36)`) with translucent fill tracking target HWND geometry at 60ms intervals.
- **Instructional Pill & Arrow:** High-contrast `#141418` pill label connected by a downward pointing stem & triangle arrow directly into the target control bounds.
- **Perimeter Glow:** Non-activating multi-stop layered border glow signaling active autonomous screen control while the notch stays collapsed out of the way.
