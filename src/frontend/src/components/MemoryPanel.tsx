import React, { useState } from "react";
import type { TranslationCatalog } from "../localization/i18n";
import type { MemoryItemInfo, MemorySnapshotPayload } from "../protocols/bridge";

interface MemoryPanelProps {
  t: TranslationCatalog;
  snapshot: MemorySnapshotPayload | null;
  exportPreview: string;
  onRefresh: (query: string) => void;
  onUpsert: (item: { id?: string; category: string; title: string; content: string }) => void;
  onDelete: (id: string) => void;
  onWipeAll: () => void;
  onExportMemories: () => void;
  onExportDiagnostics: () => void;
  onClearExportPreview: () => void;
}

export const MemoryPanel: React.FC<MemoryPanelProps> = ({
  t,
  snapshot,
  exportPreview,
  onRefresh,
  onUpsert,
  onDelete,
  onWipeAll,
  onExportMemories,
  onExportDiagnostics,
  onClearExportPreview,
}) => {
  const [query, setQuery] = useState("");
  const [editingId, setEditingId] = useState<string | undefined>(undefined);
  const [category, setCategory] = useState<MemoryItemInfo["category"]>("preference");
  const [title, setTitle] = useState("");
  const [content, setContent] = useState("");
  const [confirmWipe, setConfirmWipe] = useState(false);

  const items = snapshot?.items ?? [];

  const handleSave = () => {
    if (!title.trim() || !content.trim()) return;
    onUpsert(
      editingId
        ? { id: editingId, category, title: title.trim(), content: content.trim() }
        : { category, title: title.trim(), content: content.trim() },
    );
    setEditingId(undefined);
    setTitle("");
    setContent("");
  };

  return (
    <div style={{ display: "flex", flexDirection: "column", gap: 8 }}>
      <div style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: 6, flexWrap: "wrap" }}>
        <span style={{ fontSize: 12, fontWeight: 600 }}>
          {t.memory.heading} ({snapshot?.totalCount ?? 0})
        </span>
        <div style={{ display: "flex", gap: 6, flexWrap: "wrap" }}>
          <button type="button" className="klyro-chip-btn" onClick={onExportMemories}>
            {t.memory.exportBtn}
          </button>
          <button type="button" className="klyro-chip-btn" onClick={onExportDiagnostics}>
            {t.memory.diagnosticsBtn}
          </button>
          <button type="button" className="klyro-chip-btn" onClick={() => setConfirmWipe(true)}>
            {t.memory.wipeBtn}
          </button>
        </div>
      </div>

      {snapshot?.recoveredFromCorruption && (
        <div className="klyro-banner">{t.memory.recoveredBanner}</div>
      )}

      {confirmWipe && (
        <div
          style={{
            padding: 8,
            borderRadius: 8,
            border: "1px solid rgba(248,113,113,0.45)",
            background: "rgba(248,113,113,0.1)",
            display: "flex",
            justifyContent: "space-between",
            alignItems: "center",
            gap: 8,
            fontSize: 11,
          }}
        >
          <span>{t.memory.confirmWipePrompt}</span>
          <div style={{ display: "flex", gap: 6 }}>
            <button
              type="button"
              className="klyro-send-btn"
              onClick={() => {
                onWipeAll();
                setConfirmWipe(false);
              }}
            >
              {t.memory.wipeBtn}
            </button>
            <button type="button" className="klyro-chip-btn" onClick={() => setConfirmWipe(false)}>
              {t.common.cancel}
            </button>
          </div>
        </div>
      )}

      <div style={{ display: "flex", gap: 6 }}>
        <input
          type="text"
          dir="auto"
          value={query}
          onChange={(e) => {
            setQuery(e.target.value);
            onRefresh(e.target.value);
          }}
          placeholder={t.memory.searchPlaceholder}
          style={{
            flex: 1,
            padding: "5px 8px",
            borderRadius: 8,
            border: "1px solid var(--klyro-border)",
            background: "rgba(255,255,255,0.04)",
            color: "var(--klyro-text-primary)",
            fontSize: 11,
          }}
        />
      </div>

      <div
        style={{
          display: "flex",
          flexDirection: "column",
          gap: 6,
          padding: 8,
          borderRadius: 8,
          border: "1px solid var(--klyro-border)",
          background: "rgba(255,255,255,0.02)",
        }}
      >
        <div style={{ display: "flex", gap: 6 }}>
          <select
            value={category}
            onChange={(e) => setCategory(e.target.value as MemoryItemInfo["category"])}
            style={{
              padding: "4px 6px",
              borderRadius: 6,
              border: "1px solid var(--klyro-border)",
              background: "var(--klyro-surface)",
              color: "var(--klyro-text-primary)",
              fontSize: 11,
            }}
          >
            <option value="preference">preference</option>
            <option value="fact">fact</option>
            <option value="workflow">workflow</option>
            <option value="note">note</option>
          </select>
          <input
            type="text"
            dir="auto"
            value={title}
            onChange={(e) => setTitle(e.target.value)}
            placeholder={t.memory.titlePlaceholder}
            style={{
              flex: 1,
              padding: "4px 8px",
              borderRadius: 6,
              border: "1px solid var(--klyro-border)",
              background: "rgba(255,255,255,0.04)",
              color: "var(--klyro-text-primary)",
              fontSize: 11,
            }}
          />
        </div>
        <textarea
          rows={2}
          dir="auto"
          value={content}
          onChange={(e) => setContent(e.target.value)}
          placeholder={t.memory.contentPlaceholder}
          style={{
            padding: "5px 8px",
            borderRadius: 6,
            border: "1px solid var(--klyro-border)",
            background: "rgba(255,255,255,0.04)",
            color: "var(--klyro-text-primary)",
            fontSize: 11,
            resize: "vertical",
          }}
        />
        <div style={{ display: "flex", justifyContent: "flex-end", gap: 6 }}>
          {editingId && (
            <button
              type="button"
              className="klyro-chip-btn"
              onClick={() => {
                setEditingId(undefined);
                setTitle("");
                setContent("");
              }}
            >
              {t.common.cancel}
            </button>
          )}
          <button type="button" className="klyro-send-btn" onClick={handleSave}>
            {editingId ? t.memory.updateBtn : t.memory.saveBtn}
          </button>
        </div>
      </div>

      {exportPreview && (
        <div
          style={{
            padding: 8,
            borderRadius: 8,
            border: "1px solid var(--klyro-border)",
            background: "rgba(0,0,0,0.28)",
            display: "flex",
            flexDirection: "column",
            gap: 4,
          }}
        >
          <div style={{ display: "flex", justifyContent: "space-between", alignItems: "center", fontSize: 11 }}>
            <span>JSON</span>
            <button type="button" className="klyro-chip-btn" onClick={onClearExportPreview}>
              {t.common.close}
            </button>
          </div>
          <pre
            style={{
              margin: 0,
              maxHeight: 120,
              overflow: "auto",
              fontSize: 10,
              whiteSpace: "pre-wrap",
              wordBreak: "break-word",
            }}
          >
            {exportPreview}
          </pre>
        </div>
      )}

      {items.length === 0 ? (
        <span style={{ fontSize: 11, color: "var(--klyro-text-muted)" }}>{t.memory.emptyState}</span>
      ) : (
        <div style={{ display: "flex", flexDirection: "column", gap: 6 }}>
          {items.map((item) => (
            <div
              key={item.id}
              style={{
                padding: "6px 8px",
                borderRadius: 8,
                border: "1px solid var(--klyro-border)",
                background: "rgba(255,255,255,0.02)",
                display: "flex",
                justifyContent: "space-between",
                alignItems: "flex-start",
                gap: 8,
                fontSize: 11,
              }}
            >
              <div style={{ display: "flex", flexDirection: "column", gap: 2 }}>
                <div style={{ display: "flex", gap: 6, alignItems: "center" }}>
                  <strong>{item.title}</strong>
                  <span className="klyro-badge-muted">{item.category}</span>
                </div>
                <span style={{ color: "var(--klyro-text-secondary)" }}>{item.content}</span>
              </div>
              <div style={{ display: "flex", gap: 4 }}>
                <button
                  type="button"
                  className="klyro-chip-btn"
                  onClick={() => {
                    setEditingId(item.id);
                    setCategory(item.category);
                    setTitle(item.title);
                    setContent(item.content);
                  }}
                >
                  {t.memory.editBtn}
                </button>
                <button type="button" className="klyro-chip-btn" onClick={() => onDelete(item.id)}>
                  {t.memory.deleteBtn}
                </button>
              </div>
            </div>
          ))}
        </div>
      )}
    </div>
  );
};
