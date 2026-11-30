import { useCallback, useEffect, useRef, useState } from "react";
import type { TranslationCatalog } from "../localization/i18n";

export interface AttachedImage {
  id: string;
  name: string;
  sizeBytes: number;
  objectUrl: string;
  base64Data?: string;
  width?: number;
  height?: number;
}

interface AttachmentTrayProps {
  attachments: AttachedImage[];
  previewId: string | null;
  onSelectPreview: (id: string | null) => void;
  onRemove: (id: string) => void;
  tInput: TranslationCatalog["input"];
  tAttachments: TranslationCatalog["attachments"];
}

function CloseSmallIcon() {
  return (
    <svg width="9" height="9" viewBox="0 0 14 14" fill="none" aria-hidden="true">
      <path
        d="M2.5 2.5L11.5 11.5M11.5 2.5L2.5 11.5"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
      />
    </svg>
  );
}

function AttachmentGalleryModal({
  attachment,
  originRect,
  tAttachments,
  onClose,
}: {
  attachment: AttachedImage;
  originRect: DOMRect | null;
  tAttachments: TranslationCatalog["attachments"];
  onClose: () => void;
}) {
  const [phase, setPhase] = useState<"opening" | "open" | "closing">("opening");
  const [targetRect, setTargetRect] = useState<{
    top: number;
    left: number;
    width: number;
    height: number;
    radius: number;
  } | null>(null);

  useEffect(() => {
    const maxW = Math.min(window.innerWidth * 0.86, 560);
    const maxH = Math.min(window.innerHeight * 0.78, 520);
    const naturalW = attachment.width || 800;
    const naturalH = attachment.height || 600;
    const scale = Math.min(maxW / naturalW, maxH / naturalH, 1.5);
    const width = Math.max(180, naturalW * scale);
    const height = Math.max(140, naturalH * scale);

    setTargetRect({
      top: (window.innerHeight - height) / 2,
      left: (window.innerWidth - width) / 2,
      width,
      height,
      radius: 18,
    });

    const raf = requestAnimationFrame(() => setPhase("open"));
    return () => cancelAnimationFrame(raf);
  }, [attachment]);

  const handleClose = useCallback(() => {
    if (!originRect) {
      onClose();
      return;
    }
    setPhase("closing");
  }, [originRect, onClose]);

  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === "Escape") {
        e.stopPropagation();
        handleClose();
      }
    };
    window.addEventListener("keydown", onKeyDown, true);
    return () => window.removeEventListener("keydown", onKeyDown, true);
  }, [handleClose]);

  const isOpen = phase === "open";
  const isClosing = phase === "closing";

  const fallbackOrigin = targetRect ?? {
    top: window.innerHeight / 2 - 40,
    left: window.innerWidth / 2 - 40,
    width: 80,
    height: 80,
    radius: 12,
  };
  const geometry =
    isOpen && targetRect
      ? targetRect
      : originRect
        ? {
            top: originRect.top,
            left: originRect.left,
            width: originRect.width,
            height: originRect.height,
            radius: 12,
          }
        : fallbackOrigin;

  const animEasing = isClosing ? "ease-out" : "cubic-bezier(0.175, 0.885, 0.32, 1.275)";
  const animDur = isClosing ? "0.26s" : "0.42s";
  const flipTransition = `top ${animDur} ${animEasing}, left ${animDur} ${animEasing}, width ${animDur} ${animEasing}, height ${animDur} ${animEasing}, border-radius ${animDur} ${animEasing}`;

  return (
    <div
      className="klyro-flip-backdrop"
      role="dialog"
      aria-modal="true"
      aria-label={tAttachments.previewTitle}
      onClick={handleClose}
    >
      <div className="klyro-flip-scrim" style={{ opacity: isOpen ? 1 : 0 }} />
      <div
        className="klyro-flip-frame"
        style={{
          top: geometry.top,
          left: geometry.left,
          width: geometry.width,
          height: geometry.height,
          borderRadius: geometry.radius,
          transition: flipTransition,
          boxShadow: isOpen ? "0 24px 60px -12px rgba(0, 0, 0, 0.55)" : "0 0 0 0 rgba(0,0,0,0)",
        }}
        onTransitionEnd={() => {
          if (phase === "closing") onClose();
        }}
        onClick={(e) => e.stopPropagation()}
      >
        <img src={attachment.objectUrl} alt={attachment.name} className="klyro-flip-img" draggable={false} />
      </div>

      <button
        type="button"
        className="klyro-flip-close"
        aria-label={tAttachments.closePreviewAria}
        onClick={handleClose}
        style={{
          opacity: isOpen ? 1 : 0,
          transform: isOpen ? "scale(1)" : "scale(0.7)",
          pointerEvents: isOpen ? "auto" : "none",
        }}
      >
        <CloseSmallIcon />
      </button>
    </div>
  );
}

export function AttachmentTray({
  attachments,
  previewId,
  onSelectPreview,
  onRemove,
  tInput,
  tAttachments,
}: AttachmentTrayProps) {
  const thumbRefs = useRef<Map<string, HTMLButtonElement | null>>(new Map());
  const [originRect, setOriginRect] = useState<DOMRect | null>(null);
  const previewItem = attachments.find((a) => a.id === previewId) ?? null;
  const hasAttachments = attachments.length > 0;

  return (
    <>
      <div
        className={`klyro-att-tab-wrap ${hasAttachments ? "klyro-att-tab-wrap--open" : ""}`}
        aria-hidden={!hasAttachments}
      >
        <div
          className={`klyro-att-tab ${hasAttachments ? "klyro-att-tab--open" : ""}`}
          role="list"
        >
          {attachments.map((item, index) => (
            <button
              key={item.id}
              ref={(el) => {
                thumbRefs.current.set(item.id, el);
              }}
              type="button"
              role="listitem"
              className="klyro-att-thumb"
              style={{ animationDelay: `${index * 35}ms` }}
              aria-label={`${tAttachments.openPreviewAria}: ${item.name}`}
              onClick={() => {
                const el = thumbRefs.current.get(item.id);
                setOriginRect(el ? el.getBoundingClientRect() : null);
                onSelectPreview(item.id);
              }}
            >
              <img src={item.objectUrl} alt={item.name} className="klyro-att-thumb-img" draggable={false} />
              <span
                role="button"
                tabIndex={-1}
                className="klyro-att-remove"
                aria-label={`${tInput.removeAttachment}: ${item.name}`}
                onMouseDown={(e) => {
                  e.preventDefault();
                  e.stopPropagation();
                }}
                onClick={(e) => {
                  e.stopPropagation();
                  onRemove(item.id);
                }}
              >
                <CloseSmallIcon />
              </span>
            </button>
          ))}
        </div>
      </div>

      {previewItem && (
        <AttachmentGalleryModal
          attachment={previewItem}
          originRect={originRect}
          tAttachments={tAttachments}
          onClose={() => onSelectPreview(null)}
        />
      )}
    </>
  );
}
