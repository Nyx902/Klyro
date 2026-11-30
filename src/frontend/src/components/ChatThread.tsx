import { useEffect, useRef } from "react";
import type { TranslationCatalog } from "../localization/i18n";
import type { ModelRuntimeStatus } from "../protocols/bridge";
import { KlyroMark } from "./KlyroMark";
import { ThinkingStatus } from "./ThinkingStatus";

export interface LocalChatMessage {
  id: string;
  role: "user" | "assistant";
  content: string;
  model?: string;
  streaming?: boolean;
  cancelled?: boolean;
  error?: string;
  evalCount?: number;
  durationMs?: number;
}

interface ChatThreadProps {
  messages: LocalChatMessage[];
  modelStatus: ModelRuntimeStatus;
  modelStatusMessage: string;
  modelEndpoint: string;
  engineVersion: string;
  isStreaming: boolean;
  onCancelStream: () => void;
  onClear: () => void;
  onRefreshModels: () => void;
  refreshingModels: boolean;
  onStartOllama?: () => void;
  onSpeak?: (text: string) => void;
  onSelectFollowUp?: (prompt: string) => void;
  locale?: "en-US" | "he-IL";
  tChat: TranslationCatalog["chat"];
  tThinking: TranslationCatalog["thinking"];
  tCommon: TranslationCatalog["common"];
  tSetup?: TranslationCatalog["setup"];
}

function DoubleCheckIcon() {
  return (
    <svg width="12" height="12" viewBox="0 0 24 24" fill="none" aria-hidden="true">
      <path
        d="M18 6L7 17L2 12M22 10L14.5 17.5L13 16"
        stroke="currentColor"
        strokeWidth="2.2"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    </svg>
  );
}

export function ChatThread({
  messages,
  modelStatus,
  modelStatusMessage,
  modelEndpoint,
  engineVersion,
  isStreaming,
  onCancelStream,
  onClear,
  onRefreshModels,
  refreshingModels,
  onStartOllama,
  onSpeak,
  onSelectFollowUp,
  locale = "en-US",
  tChat,
  tThinking,
  tCommon,
  tSetup,
}: ChatThreadProps) {
  const bottomRef = useRef<HTMLDivElement | null>(null);

  useEffect(() => {
    bottomRef.current?.scrollIntoView({ behavior: "smooth", block: "end" });
  }, [messages]);

  const statusDotClass =
    modelStatus === "ready"
      ? "klyro-status-dot--ok"
      : modelStatus === "no_models"
        ? "klyro-status-dot--warn"
        : "klyro-status-dot--err";

  const statusText = refreshingModels
    ? tChat.checkingModels
    : modelStatus === "ready"
      ? tChat.statusReady
      : modelStatus === "no_models"
        ? tChat.statusNoModels
        : modelStatus === "service_stopped"
          ? tChat.statusStopped
          : tChat.statusError;

  return (
    <section className="klyro-saas-chat" aria-live="polite">
      <div className="klyro-saas-chat-bar">
        <div className="klyro-saas-chat-status">
          <span className={`klyro-status-dot ${statusDotClass}`} />
          <span className="klyro-saas-status-text">{statusText}</span>
          {engineVersion && <span className="klyro-badge-muted klyro-mono">v{engineVersion}</span>}
        </div>
        <div className="klyro-saas-chat-actions">
          {modelStatus === "service_stopped" && onStartOllama && (
            <button
              type="button"
              className="klyro-btn klyro-btn--primary klyro-btn--sm"
              disabled={refreshingModels}
              onClick={onStartOllama}
            >
              {tSetup?.startOllamaBtn ?? (locale === "he-IL" ? "הפעל את Ollama" : "Start Ollama")}
            </button>
          )}
          <button
            type="button"
            className="klyro-chip-btn"
            disabled={refreshingModels}
            onClick={onRefreshModels}
          >
            {tChat.refreshModels}
          </button>
          {isStreaming ? (
            <button type="button" className="klyro-btn klyro-btn--danger klyro-btn--sm" onClick={onCancelStream}>
              {tCommon.stop}
            </button>
          ) : (
            messages.length > 0 && (
              <button type="button" className="klyro-chip-btn" onClick={onClear}>
                {tChat.clearChat}
              </button>
            )
          )}
        </div>
      </div>

      {messages.length === 0 ? (
        <div className="klyro-saas-empty">
          <div className="klyro-saas-empty-avatar" aria-hidden="true">
            <KlyroMark size={20} />
          </div>
          <p className="klyro-saas-empty-title">{tChat.assistantRole}</p>
          <p className="klyro-saas-empty-sub">
            {modelStatus === "service_stopped"
              ? tChat.ollamaStoppedHint
              : modelStatus === "no_models"
                ? tChat.noModelsPulledHint
                : tChat.emptyChatHint}
          </p>
          {modelStatusMessage && (
            <span className="klyro-badge-muted" title={modelEndpoint}>
              {modelStatusMessage}
            </span>
          )}
        </div>
      ) : (
        <div className="klyro-saas-messages">
          {messages.map((msg) =>
            msg.role === "user" ? (
              <div key={msg.id} className="klyro-bubble-row klyro-bubble-row--user">
                <div className="klyro-bubble klyro-bubble--user">
                  <div className="klyro-bubble-text" dir="auto">
                    {msg.content}
                  </div>
                  <div className="klyro-bubble-meta klyro-bubble-meta--user">
                    <span>{tChat.userRole}</span>
                    <DoubleCheckIcon />
                  </div>
                </div>
              </div>
            ) : (
              <div key={msg.id} className="klyro-bubble-row klyro-bubble-row--assistant">
                <div className="klyro-bubble-avatar" aria-hidden="true">
                  <KlyroMark size={13} />
                </div>
                <div className="klyro-bubble klyro-bubble--assistant">
                  {msg.streaming && msg.content.length === 0 ? (
                    <ThinkingStatus isThinking summary="" t={tThinking} />
                  ) : (
                    <div className="klyro-bubble-text" dir="auto">
                      {msg.content}
                    </div>
                  )}

                  {msg.cancelled && <div className="klyro-muted">{tChat.cancelledLabel}</div>}
                  {msg.error && <div className="klyro-msg-error">{msg.error}</div>}

                  <div className="klyro-bubble-meta">
                    <span className="klyro-mono">{msg.model || tChat.assistantRole}</span>
                    {!msg.streaming && !msg.error && msg.durationMs !== undefined && (
                      <span className="klyro-mono">
                        {msg.evalCount ? `${msg.evalCount} ${tChat.tokensUnit} · ` : ""}
                        {msg.durationMs}ms
                      </span>
                    )}
                    {!msg.streaming && msg.content.trim().length > 0 && onSpeak && (
                      <button
                        type="button"
                        className="klyro-chip-btn"
                        onClick={() => onSpeak(msg.content)}
                        title={locale === "he-IL" ? "הקרא בקול" : "Read aloud"}
                      >
                        {locale === "he-IL" ? "הקרא" : "Speak"}
                      </button>
                    )}
                  </div>
                </div>
              </div>
            ),
          )}
          {!isStreaming &&
            (() => {
              const lastMsg = messages[messages.length - 1];
              if (!lastMsg || lastMsg.role !== "assistant" || lastMsg.error) {
                return null;
              }
              return (
                <div className="klyro-next-steps" aria-label="Next steps">
                  {(locale === "he-IL"
                    ? ["תסביר בקצרה", "תצביע על הכפתור במסך", "בצע את הצעד הבא"]
                    : ["Make it shorter", "Point to it on screen", "Do the next step"]
                  ).map((pill) => (
                    <button
                      key={pill}
                      type="button"
                      className="klyro-next-pill"
                      onClick={() => onSelectFollowUp && onSelectFollowUp(pill)}
                    >
                      {pill}
                    </button>
                  ))}
                </div>
              );
            })()}
          <div ref={bottomRef} />
        </div>
      )}
    </section>
  );
}
