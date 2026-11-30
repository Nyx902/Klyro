import * as React from "react";
import { useEffect, useRef, useState } from "react";
import type { TranslationCatalog } from "../localization/i18n";
import type { InstalledModelInfo, ModelRuntimeStatus, ReasoningEffort } from "../protocols/bridge";
import { AttachmentTray, type AttachedImage } from "./AttachmentTray";

interface KlyroPromptInputProps {
  draft: string;
  onDraftChange: (value: string) => void;
  placeholder: string;
  textareaRef: React.RefObject<HTMLTextAreaElement | null>;
  attachments: AttachedImage[];
  previewAttachmentId: string | null;
  onSelectPreview: (id: string | null) => void;
  onAttachFiles: (files: FileList | File[]) => void;
  onRemoveAttachment: (id: string) => void;
  installedModels: InstalledModelInfo[];
  selectedModel: string;
  onSelectModel: (model: string) => void;
  modelStatus: ModelRuntimeStatus;
  modelMenuOpen: boolean;
  onToggleModelMenu: () => void;
  onCloseModelMenu: () => void;
  onRefreshModels: () => void;
  refreshingModels: boolean;
  nativeAttached: boolean;
  effort: ReasoningEffort;
  effortLabel: string;
  onCycleEffort: () => void;
  isStreaming: boolean;
  canSend: boolean;
  voiceCapturing?: boolean;
  onToggleVoiceCapture?: () => void;
  onSubmit: () => void;
  onCancelStream: () => void;
  dragActive: boolean;
  tInput: TranslationCatalog["input"];
  tAttachments: TranslationCatalog["attachments"];
  tChat: TranslationCatalog["chat"];
  tCommon: TranslationCatalog["common"];
}

function MorphingText({ text }: { text: string }) {
  const [width, setWidth] = useState<number | "auto">("auto");
  const measureRef = useRef<HTMLSpanElement>(null);

  useEffect(() => {
    if (measureRef.current) {
      setWidth(measureRef.current.offsetWidth);
    }
  }, [text]);

  return (
    <span className="klyro-morph-text" style={{ width }}>
      <span ref={measureRef} className="klyro-morph-measure">
        {text}
      </span>
      <span key={text} className="klyro-morph-live">
        {text}
      </span>
    </span>
  );
}

function LocalModelCubeIcon() {
  return (
    <svg width="13" height="13" viewBox="0 0 16 16" fill="none" aria-hidden="true">
      <path
        d="M8 1.75L13.5 4.85V11.15L8 14.25L2.5 11.15V4.85L8 1.75Z"
        stroke="currentColor"
        strokeWidth="1.4"
        strokeLinejoin="round"
      />
      <path d="M8 8.2L13.2 5.1M8 8.2L2.8 5.1M8 8.2V14" stroke="currentColor" strokeWidth="1.3" strokeLinecap="round" />
    </svg>
  );
}

function DynamicBarsIcon({ effort }: { effort: ReasoningEffort }) {
  const isMediumOrHigh = effort === "balanced" || effort === "high";
  const isHigh = effort === "high";
  return (
    <svg width="13" height="13" viewBox="0 0 14 14" fill="none" aria-hidden="true">
      <rect x="1.5" y="8" width="2.5" height="4.5" rx="1" fill="currentColor" opacity={1} />
      <rect
        x="5.75"
        y="5"
        width="2.5"
        height="7.5"
        rx="1"
        fill="currentColor"
        style={{ transition: "opacity 220ms ease" }}
        opacity={isMediumOrHigh ? 1 : 0.28}
      />
      <rect
        x="10"
        y="2"
        width="2.5"
        height="10.5"
        rx="1"
        fill="currentColor"
        style={{ transition: "opacity 220ms ease" }}
        opacity={isHigh ? 1 : 0.28}
      />
    </svg>
  );
}

function PlusIcon() {
  return (
    <svg width="14" height="14" viewBox="0 0 14 14" fill="none" aria-hidden="true">
      <path d="M7 2.5V11.5M2.5 7H11.5" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" />
    </svg>
  );
}

function ArrowUpIcon() {
  return (
    <svg width="13" height="13" viewBox="0 0 14 14" fill="none" aria-hidden="true">
      <path
        d="M7 11.75V2.25M7 2.25L2.75 6.5M7 2.25L11.25 6.5"
        stroke="currentColor"
        strokeWidth="1.8"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    </svg>
  );
}

function StopIcon() {
  return (
    <svg width="13" height="13" viewBox="0 0 14 14" fill="none" aria-hidden="true">
      <rect x="3.5" y="3.5" width="7" height="7" rx="1.6" fill="currentColor" />
    </svg>
  );
}

function MicIcon() {
  return (
    <svg width="13" height="13" viewBox="0 0 14 14" fill="none" aria-hidden="true">
      <rect x="5" y="1.2" width="4" height="6.8" rx="2" stroke="currentColor" strokeWidth="1.45" />
      <path
        d="M2.8 6.5V7a4.2 4.2 0 0 0 8.4 0v-.5M7 11.2V12.9"
        stroke="currentColor"
        strokeWidth="1.45"
        strokeLinecap="round"
      />
    </svg>
  );
}

function formatSizeGb(sizeBytes: number): string {
  if (!Number.isFinite(sizeBytes) || sizeBytes <= 0) return "";
  return `${(sizeBytes / (1024 * 1024 * 1024)).toFixed(1)} GB`;
}

export function KlyroPromptInput({
  draft,
  onDraftChange,
  placeholder,
  textareaRef,
  attachments,
  previewAttachmentId,
  onSelectPreview,
  onAttachFiles,
  onRemoveAttachment,
  installedModels,
  selectedModel,
  onSelectModel,
  modelStatus,
  modelMenuOpen,
  onToggleModelMenu,
  onCloseModelMenu,
  onRefreshModels,
  refreshingModels,
  nativeAttached,
  effort,
  effortLabel,
  onCycleEffort,
  isStreaming,
  canSend,
  voiceCapturing = false,
  onToggleVoiceCapture,
  onSubmit,
  onCancelStream,
  dragActive,
  tInput,
  tAttachments,
  tChat,
  tCommon,
}: KlyroPromptInputProps) {
  const fileInputRef = useRef<HTMLInputElement | null>(null);
  const dropdownRef = useRef<HTMLDivElement | null>(null);
  const topFadeRef = useRef<HTMLDivElement | null>(null);
  const bottomFadeRef = useRef<HTMLDivElement | null>(null);
  const [hoverIdx, setHoverIdx] = useState<number | null>(null);

  const updateFades = () => {
    const el = textareaRef.current;
    if (!el) return;
    const { scrollTop, scrollHeight, clientHeight } = el;
    if (topFadeRef.current) {
      topFadeRef.current.style.opacity = String(Math.min(scrollTop / 18, 1));
    }
    if (bottomFadeRef.current) {
      const remaining = scrollHeight - clientHeight - scrollTop;
      bottomFadeRef.current.style.opacity = String(Math.min(Math.max(remaining - 8, 0) / 14, 1));
    }
  };

  useEffect(() => {
    const el = textareaRef.current;
    if (!el) return;
    el.style.height = "auto";
    const next = Math.max(40, Math.min(el.scrollHeight, 148));
    el.style.height = `${next}px`;
    updateFades();
  }, [draft, textareaRef]);

  useEffect(() => {
    if (!modelMenuOpen) {
      setHoverIdx(null);
      return;
    }
    const onDown = (e: MouseEvent) => {
      if (dropdownRef.current && !dropdownRef.current.contains(e.target as Node)) {
        onCloseModelMenu();
      }
    };
    document.addEventListener("mousedown", onDown);
    return () => document.removeEventListener("mousedown", onDown);
  }, [modelMenuOpen, onCloseModelMenu]);

  const showStop = isStreaming;
  const showArrow = !isStreaming && canSend;
  const showMic = !isStreaming && !canSend;

  return (
    <section className="klyro-prompt-shell">
      <input
        ref={fileInputRef}
        type="file"
        accept="image/*"
        multiple
        hidden
        onChange={(e) => {
          if (e.target.files) {
            onAttachFiles(e.target.files);
            e.target.value = "";
          }
        }}
      />

      <AttachmentTray
        attachments={attachments}
        previewId={previewAttachmentId}
        onSelectPreview={onSelectPreview}
        onRemove={onRemoveAttachment}
        tInput={tInput}
        tAttachments={tAttachments}
      />

      <div className="klyro-prompt-card">
        <div className="klyro-prompt-editor-wrap">
          <div ref={topFadeRef} className="klyro-scroll-fade klyro-scroll-fade--top" style={{ opacity: 0 }} />
          <textarea
            ref={textareaRef}
            className="klyro-prompt-textarea"
            dir="auto"
            rows={1}
            value={draft}
            placeholder={placeholder}
            onScroll={updateFades}
            onChange={(e) => onDraftChange(e.target.value)}
            onKeyDown={(e) => {
              if (e.key === "Enter" && !e.shiftKey) {
                e.preventDefault();
                if (canSend) onSubmit();
              }
            }}
          />
          <div ref={bottomFadeRef} className="klyro-scroll-fade klyro-scroll-fade--bottom" style={{ opacity: 0 }} />
        </div>

        <div className="klyro-prompt-bar">
          <div className="klyro-prompt-bar-left">
            <div className="klyro-dropdown-wrap" ref={dropdownRef}>
              <button
                type="button"
                className={`klyro-morph-pill ${modelMenuOpen ? "klyro-morph-pill--active" : ""}`}
                aria-expanded={modelMenuOpen}
                onMouseDown={(e) => e.preventDefault()}
                onClick={onToggleModelMenu}
              >
                <LocalModelCubeIcon />
                <MorphingText text={selectedModel || tInput.noModelsInstalled} />
              </button>

              <div
                className={`klyro-model-menu ${modelMenuOpen ? "klyro-model-menu--open" : ""}`}
                role="dialog"
                aria-label={tInput.modelPickerLabel}
                onMouseLeave={() => setHoverIdx(null)}
              >
                <div className="klyro-model-menu-head">
                  <span className="klyro-dropdown-title">
                    {installedModels.length > 0 ? tChat.statusReady : tInput.noModelsInstalled}
                  </span>
                  <button
                    type="button"
                    className="klyro-chip"
                    disabled={!nativeAttached || refreshingModels}
                    onClick={onRefreshModels}
                  >
                    {tChat.refreshModels}
                  </button>
                </div>

                {installedModels.length === 0 ? (
                  <p className="klyro-muted klyro-no-margin" style={{ padding: "4px 6px" }}>
                    {modelStatus === "service_stopped" ? tChat.ollamaStoppedHint : tChat.noModelsPulledHint}
                  </p>
                ) : (
                  <div className="klyro-model-menu-list">
                    <div
                      className="klyro-model-hover-bg"
                      style={{
                        opacity: hoverIdx !== null ? 1 : 0,
                        transform: `translateY(${(hoverIdx ?? 0) * 34}px) scale(${hoverIdx !== null ? 1 : 0.96})`,
                      }}
                    />
                    {installedModels.map((m, idx) => (
                      <button
                        key={m.name}
                        type="button"
                        className={`klyro-model-menu-item ${selectedModel === m.name ? "klyro-model-menu-item--selected" : ""}`}
                        onMouseEnter={() => setHoverIdx(idx)}
                        onClick={() => {
                          onSelectModel(m.name);
                          onCloseModelMenu();
                        }}
                      >
                        <span className="klyro-model-menu-name klyro-mono">
                          <LocalModelCubeIcon />
                          {m.name}
                          {m.supportsVision && <span className="klyro-cap-badge">V</span>}
                          {m.supportsTools && <span className="klyro-cap-badge">T</span>}
                          {m.isCloudTag && <span className="klyro-cap-badge klyro-cap-badge--warn">cloud</span>}
                        </span>
                        <span className="klyro-muted klyro-mono">
                          {[m.parameterSize, formatSizeGb(m.sizeBytes)].filter(Boolean).join(" · ")}
                        </span>
                      </button>
                    ))}
                  </div>
                )}
              </div>
            </div>

            <button
              type="button"
              className="klyro-morph-pill"
              title={tInput.effortLabel}
              onMouseDown={(e) => e.preventDefault()}
              onClick={onCycleEffort}
            >
              <DynamicBarsIcon effort={effort} />
              <MorphingText text={effortLabel} />
            </button>
          </div>

          <div className="klyro-prompt-bar-right">
            <button
              type="button"
              className="klyro-orb-ghost"
              title={tInput.attachImage}
              aria-label={tInput.attachImage}
              disabled={attachments.length >= 6}
              onMouseDown={(e) => e.preventDefault()}
              onClick={() => fileInputRef.current?.click()}
            >
              <PlusIcon />
            </button>

            <button
              type="button"
              className={`klyro-action-orb ${
                showStop || voiceCapturing
                  ? "klyro-action-orb--stop"
                  : showMic && !onToggleVoiceCapture
                    ? "klyro-action-orb--idle"
                    : ""
              }`}
              disabled={showMic && (!nativeAttached || !onToggleVoiceCapture)}
              title={
                showStop
                  ? tCommon.stop
                  : showArrow
                    ? tChat.sendLabel
                    : voiceCapturing
                      ? tCommon.stop
                      : "Voice input"
              }
              aria-label={
                showStop
                  ? tCommon.stop
                  : showArrow
                    ? tChat.sendLabel
                    : voiceCapturing
                      ? tCommon.stop
                      : "Voice input"
              }
              onMouseDown={(e) => e.preventDefault()}
              onClick={() => {
                if (showStop) onCancelStream();
                else if (showArrow) onSubmit();
                else if (showMic && onToggleVoiceCapture) onToggleVoiceCapture();
              }}
            >
              <span className={`klyro-orb-icon ${showArrow ? "klyro-orb-icon--visible" : ""}`}>
                <ArrowUpIcon />
              </span>
              <span className={`klyro-orb-icon ${showStop || voiceCapturing ? "klyro-orb-icon--visible" : ""}`}>
                <StopIcon />
              </span>
              <span className={`klyro-orb-icon ${showMic && !voiceCapturing ? "klyro-orb-icon--visible" : ""}`}>
                <MicIcon />
              </span>
            </button>
          </div>
        </div>
      </div>

      <div className="klyro-input-hint">{dragActive ? tInput.dropImagesHint : tInput.enterHint}</div>
    </section>
  );
}
