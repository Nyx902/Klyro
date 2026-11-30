import { useCallback, useEffect, useRef, useState } from "react";
import { ApprovalCard } from "../components/ApprovalCard";
import { type AttachedImage } from "../components/AttachmentTray";
import { ChatThread, type LocalChatMessage } from "../components/ChatThread";
import { KlyroMark } from "../components/KlyroMark";
import { KlyroPromptInput } from "../components/KlyroPromptInput";
import { MemoryPanel } from "../components/MemoryPanel";
import { ModelManagerPanel } from "../components/ModelManagerPanel";
import { ObservePanel } from "../components/ObservePanel";
import { SettingsPopover } from "../components/SettingsPopover";
import { TaskQueuePanel } from "../components/TaskQueuePanel";
import { VoicePanel } from "../components/VoicePanel";
import { VoiceWaveform } from "../components/VoiceWaveform";
import { TRANSLATIONS, getDirection, type Locale } from "../localization/i18n";
import {
  ALLOWED_VIRTUAL_HOST_ORIGIN,
  CLIENT_VERSION,
  KlyroBridgeClient,
  createBrowserWebViewTransport,
  generateOpaqueId,
  type AnchorMode,
  type AppStateResponse,
  type ApprovalDecision,
  type DesktopControlStatusPayload,
  type DesktopWindowInfo,
  type HotkeyModifier,
  type InstalledModelInfo,
  type MemorySnapshotPayload,
  type ModelPullProgressPayload,
  type ModelRuntimeStatus,
  type NotchState,
  type OcrWindowSnapshot,
  type ReasoningEffort,
  type ScheduleJobInfo,
  type SetupStatusPayload,
  type TaskQueueSnapshot,
  type UiaNodeInfo,
  type UiaTreeSnapshot,
  type VoiceConfigPayload,
  type VoiceDeviceInfo,
  type VoiceHardwareCapabilities,
  type VoiceModelInfo,
  type VoiceModelProgressPayload,
  type VoiceStatusPayload,
  type WindowCaptureSnapshot,
} from "../protocols/bridge";

type SettingsTab = "general" | "voice" | "tasks" | "observe" | "setup" | "memory";

type NotchVisualState =
  | "idle"
  | "hover"
  | "compose"
  | "thinking"
  | "planning"
  | "executing"
  | "waiting_for_approval"
  | "success"
  | "error";

async function encodeImageFileToBase64(file: File): Promise<{ base64: string; width?: number; height?: number }> {
  const objectUrl = URL.createObjectURL(file);
  try {
    if (typeof Image !== "undefined" && typeof document !== "undefined") {
      const dims = await new Promise<{ w: number; h: number; img: HTMLImageElement } | null>((resolve) => {
        const img = new Image();
        img.onload = () => resolve({ w: img.naturalWidth, h: img.naturalHeight, img });
        img.onerror = () => resolve(null);
        img.src = objectUrl;
      });
      if (dims && dims.w > 0 && dims.h > 0) {
        const maxSide = 1024;
        const scale = Math.min(1, maxSide / Math.max(dims.w, dims.h));
        const targetW = Math.max(1, Math.round(dims.w * scale));
        const targetH = Math.max(1, Math.round(dims.h * scale));
        const canvas = document.createElement("canvas");
        canvas.width = targetW;
        canvas.height = targetH;
        const ctx = canvas.getContext("2d");
        if (ctx) {
          ctx.drawImage(dims.img, 0, 0, targetW, targetH);
          const dataUrl = canvas.toDataURL("image/jpeg", 0.82);
          const comma = dataUrl.indexOf(",");
          if (comma !== -1) {
            return { base64: dataUrl.slice(comma + 1), width: dims.w, height: dims.h };
          }
        }
      }
    }
    const buf = await file.arrayBuffer();
    const bytes = new Uint8Array(buf);
    let bin = "";
    for (let i = 0; i < bytes.length; i += 1) {
      bin += String.fromCharCode(bytes[i]!);
    }
    return { base64: btoa(bin) };
  } finally {
    URL.revokeObjectURL(objectUrl);
  }
}

export function App() {
  const clientRef = useRef<KlyroBridgeClient | null>(null);
  const textareaRef = useRef<HTMLTextAreaElement | null>(null);
  const selfTestRanRef = useRef(false);
  const attachmentsRef = useRef<AttachedImage[]>([]);

  const [locale, setLocale] = useState<Locale>(() => {
    try {
      const saved = typeof window !== "undefined" ? window.localStorage.getItem("klyro.locale") : null;
      return saved === "he-IL" || saved === "en-US" ? saved : "en-US";
    } catch {
      return "en-US";
    }
  });
  const handleChangeLocale = useCallback((next: Locale) => {
    setLocale(next);
    try {
      window.localStorage.setItem("klyro.locale", next);
    } catch {
      // ignore storage errors
    }
  }, []);
  const modelsReceivedRef = useRef(false);
  const [settingsTab, setSettingsTab] = useState<SettingsTab>("general");
  const [notchState, setNotchState] = useState<NotchState>(() =>
    createBrowserWebViewTransport() ? "collapsed" : "expanded",
  );
  const [nativeAttached, setNativeAttached] = useState<boolean>(() => Boolean(createBrowserWebViewTransport()));
  const [hostState, setHostState] = useState<AppStateResponse["payload"] | null>(null);

  const [modelStatus, setModelStatus] = useState<ModelRuntimeStatus>("service_stopped");
  const [modelStatusMessage, setModelStatusMessage] = useState("");
  const [modelEndpoint, setModelEndpoint] = useState("http://127.0.0.1:11434");
  const [engineVersion, setEngineVersion] = useState("");
  const [installedModels, setInstalledModels] = useState<InstalledModelInfo[]>([]);
  const [selectedModel, setSelectedModel] = useState<string>("");
  const [refreshingModels, setRefreshingModels] = useState(false);

  const [chatMessages, setChatMessages] = useState<LocalChatMessage[]>([]);
  const [activeChatId, setActiveChatId] = useState<string | null>(null);

  const [taskSnapshot, setTaskSnapshot] = useState<TaskQueueSnapshot | null>(null);
  const [includeSensitiveStep, setIncludeSensitiveStep] = useState(true);
  const [taskBusy, setTaskBusy] = useState(false);

  const [obsWindows, setObsWindows] = useState<DesktopWindowInfo[]>([]);
  const [selectedHwnd, setSelectedHwnd] = useState("");
  const [obsTree, setObsTree] = useState<UiaTreeSnapshot | null>(null);
  const [obsCapture, setObsCapture] = useState<WindowCaptureSnapshot | null>(null);
  const [obsOcrResult, setObsOcrResult] = useState<OcrWindowSnapshot | null>(null);
  const [obsBusy, setObsBusy] = useState(false);

  const [schedules, setSchedules] = useState<ScheduleJobInfo[]>([]);
  const [capsuleHover, setCapsuleHover] = useState(false);

  const [setupStatus, setSetupStatus] = useState<SetupStatusPayload | null>(null);
  const [pullProgress, setPullProgress] = useState<ModelPullProgressPayload | null>(null);
  const [setupFeedback, setSetupFeedback] = useState("");
  const [setupLoading, setSetupLoading] = useState(false);

  const [memorySnapshot, setMemorySnapshot] = useState<MemorySnapshotPayload | null>(null);
  const [exportPreview, setExportPreview] = useState("");

  const [draft, setDraft] = useState("");
  const [effort, setEffort] = useState<ReasoningEffort>("balanced");
  const [attachments, setAttachments] = useState<AttachedImage[]>([]);
  const [previewAttachmentId, setPreviewAttachmentId] = useState<string | null>(null);
  const [dragActive, setDragActive] = useState(false);

  const [settingsOpen, setSettingsOpen] = useState(false);
  const [modelMenuOpen, setModelMenuOpen] = useState(false);
  const [errorBanner, setErrorBanner] = useState<string | null>(null);
  const [reducedMotion, setReducedMotion] = useState(false);
  const [anchorMode, setAnchorMode] = useState<AnchorMode>("top_notch");
  const [autoScreenContext, setAutoScreenContext] = useState<boolean>(true);
  const [desktopControlEnabled, setDesktopControlEnabled] = useState<boolean>(false);
  const [desktopControlStatus, setDesktopControlStatus] = useState<DesktopControlStatusPayload>({
    enabled: false,
    active: false,
    approved: false,
    requiresFreshApproval: false,
    sessionId: "",
    goal: "",
    targetApp: "",
    targetHwnd: 0,
    targetDpi: 96,
    lastStopReason: "",
    queuedActionCount: 0,
  });
  const [voiceStatus, setVoiceStatus] = useState<VoiceStatusPayload>({
    capturing: false,
    speaking: false,
    asrAvailable: false,
    ttsAvailable: true,
    turnState: "idle",
    mode: "push_to_talk",
    inputLevel: 0,
    outputLevel: 0,
    detail: "",
  });
  const [voiceConfig, setVoiceConfig] = useState<VoiceConfigPayload>({
    mode: "push_to_talk",
    personality: "natural",
    ttsModel: "kokoro-82m",
    asrModel: "small",
    voiceId: "af_heart",
    language: "auto",
    speed: 1.0,
    volume: 1.0,
    expressiveness: 0.5,
    micSensitivity: 0.5,
    bargeInSensitivity: 0.65,
    inputDeviceId: "",
    outputDeviceId: "",
    muted: false,
    autoSpeakResponses: true,
    aecEnabled: true,
    noiseSuppressionEnabled: true,
  });
  const [voiceDevices, setVoiceDevices] = useState<{ inputs: VoiceDeviceInfo[]; outputs: VoiceDeviceInfo[] }>({
    inputs: [],
    outputs: [],
  });
  const [voiceModels, setVoiceModels] = useState<VoiceModelInfo[]>([]);
  const [voiceHardware, setVoiceHardware] = useState<VoiceHardwareCapabilities | null>(null);
  const [voiceDownloadProgress, setVoiceDownloadProgress] = useState<VoiceModelProgressPayload | null>(null);
  const [proactiveCards, setProactiveCards] = useState<Array<{ id: string; title: string; prompt: string }>>([
    {
      id: "proactive_screen",
      title: "Explain what is on my screen",
      prompt: "Explain what is currently open on my screen and suggest the best next step",
    },
    {
      id: "proactive_organize",
      title: "Review active tasks",
      prompt: "Check the current task status and available tools",
    },
  ]);

  const t = TRANSLATIONS[locale];
  const dir = getDirection(locale);

  useEffect(() => {
    document.documentElement.lang = locale;
    document.documentElement.dir = dir;
  }, [locale, dir]);

  useEffect(() => {
    attachmentsRef.current = attachments;
  }, [attachments]);

  useEffect(() => {
    return () => {
      for (const att of attachmentsRef.current) URL.revokeObjectURL(att.objectUrl);
    };
  }, []);

  useEffect(() => {
    if (typeof window === "undefined" || typeof window.matchMedia !== "function") return;
    const mq = window.matchMedia("(prefers-reduced-motion: reduce)");
    setReducedMotion(mq.matches);
    const handler = (e: MediaQueryListEvent) => setReducedMotion(e.matches);
    mq.addEventListener("change", handler);
    return () => mq.removeEventListener("change", handler);
  }, []);

  const applyModelsSnapshot = useCallback(
    (
      status: ModelRuntimeStatus,
      endpoint: string,
      version: string,
      message: string,
      models: InstalledModelInfo[],
    ) => {
      setModelStatus(status);
      setModelEndpoint(endpoint || "http://127.0.0.1:11434");
      setEngineVersion(version);
      setModelStatusMessage(message);
      setInstalledModels(models);
      setSelectedModel((prev) => {
        if (prev && models.some((m) => m.name === prev)) return prev;
        const toolPreferred =
          models.find((m) => m.supportsTools && !m.isCloudTag) ?? models[0];
        return toolPreferred?.name ?? "";
      });
    },
    [],
  );

  const syncNotchState = useCallback(
    async (target: NotchState) => {
      setNotchState(target);
      if (target !== "expanded") {
        setSettingsOpen(false);
        setModelMenuOpen(false);
      }
      const client = clientRef.current;
      if (!client) return;
      try {
        const updated = await client.setNotchState(target, 520);
        setNotchState(updated.payload.state);
        setHostState((prev) =>
          prev
            ? {
                ...prev,
                notchState: updated.payload.state,
                dpi: updated.payload.dpi,
                workAreaWidthDip: updated.payload.workAreaWidthDip,
                workAreaHeightDip: updated.payload.workAreaHeightDip,
              }
            : prev,
        );
      } catch (err) {
        setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
      }
    },
    [t.errors.bridgeDisconnected],
  );

  useEffect(() => {
    if (notchState === "expanded") {
      requestAnimationFrame(() => textareaRef.current?.focus());
    }
  }, [notchState]);

  useEffect(() => {
    const el = textareaRef.current;
    if (!el) return;
    el.style.height = "auto";
    el.style.height = `${Math.min(136, Math.max(38, el.scrollHeight))}px`;
  }, [draft, notchState]);

  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      if (previewAttachmentId) {
        setPreviewAttachmentId(null);
        return;
      }
      if (settingsOpen) {
        setSettingsOpen(false);
        return;
      }
      if (modelMenuOpen) {
        setModelMenuOpen(false);
        return;
      }
      if (notchState === "expanded" && nativeAttached) {
        void syncNotchState("collapsed");
      }
    };
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [previewAttachmentId, settingsOpen, modelMenuOpen, notchState, nativeAttached, syncNotchState]);

  const runSelfTestHandshake = useCallback(async (client: KlyroBridgeClient) => {
    try {
      const ping = await client.ping();
      const state = await client.getAppState();
      setHostState(state.payload);
      const tasks = await client.listTasks();
      setTaskSnapshot(tasks.payload);
      const expanded = await client.setNotchState("expanded", 520);
      const collapsed = await client.setNotchState("collapsed");
      const allOk =
        ping.nonceMatched &&
        expanded.payload.state === "expanded" &&
        collapsed.payload.state === "collapsed" &&
        Array.isArray(tasks.payload.tasks);
      client.reportSelfTest(
        allOk,
        ping.nonceMatched,
        `Round-trip + notch + M3 task engine verified in ${ping.latencyMs}ms (PID ${ping.response.payload.nativeProcessId})`,
        ping.response.correlationId,
      );
    } catch (err) {
      const detail = err instanceof Error ? err.message : "Self-test error";
      client.reportSelfTest(false, false, detail, "selftest_err");
    }
  }, []);

  useEffect(() => {
    const transport = createBrowserWebViewTransport();
    if (!transport) {
      setNativeAttached(false);
      return;
    }

    setNativeAttached(true);
    const client = new KlyroBridgeClient(transport);
    clientRef.current = client;

    const offReady = client.onHostReady((evt) => {
      if (evt.payload.selfTestMode && !selfTestRanRef.current) {
        selfTestRanRef.current = true;
        void runSelfTestHandshake(client);
      }
    });

    const offNotch = client.onNotchStateChanged((evt) => {
      setNotchState(evt.payload.state);
      if (evt.payload.anchorMode) {
        setAnchorMode(evt.payload.anchorMode);
      }
      setHostState((prev) =>
        prev
          ? {
              ...prev,
              notchState: evt.payload.state,
              dpi: evt.payload.dpi,
              workAreaWidthDip: evt.payload.workAreaWidthDip,
              workAreaHeightDip: evt.payload.workAreaHeightDip,
            }
          : prev,
      );
    });

    const offHotkey = client.onHotkeyStatus((evt) => {
      setHostState((prev) =>
        prev
          ? {
              ...prev,
              hotkeyShortcut: evt.payload.shortcut,
              hotkeyRegistered: evt.payload.registered,
              hotkeyCollision: evt.payload.collisionDetected,
              hotkeyMessage: evt.payload.message,
            }
          : prev,
      );
    });

    const offVoice = client.onVoiceStatus((evt) => {
      setVoiceStatus(evt.payload);
    });

    const offVoiceTranscript = client.onVoiceTranscript((evt) => {
      if (evt.payload.ok && evt.payload.text) {
        setDraft((prev) => (prev ? `${prev} ${evt.payload.text}` : evt.payload.text));
      } else if (evt.payload.error) {
        setErrorBanner(evt.payload.error);
      }
    });

    const offVoiceModelProgress = client.onVoiceModelProgress((evt) => {
      setVoiceDownloadProgress(evt.payload);
    });

    const offDesktopControl = client.onDesktopControlStatus((evt) => {
      setDesktopControlStatus(evt.payload);
      setDesktopControlEnabled(evt.payload.enabled);
    });

    const offModels = client.onModelsList((evt) => {
      modelsReceivedRef.current = true;
      setRefreshingModels(false);
      applyModelsSnapshot(
        evt.payload.status,
        evt.payload.endpoint,
        evt.payload.engineVersion,
        evt.payload.message,
        evt.payload.models,
      );
    });

    const offDelta = client.onChatDelta((evt) => {
      setChatMessages((prev) =>
        prev.map((m) => (m.id === evt.payload.chatId ? { ...m, content: m.content + evt.payload.delta } : m)),
      );
    });

    const offDone = client.onChatCompleted((evt) => {
      setActiveChatId((curr) => (curr === evt.payload.chatId ? null : curr));
      setChatMessages((prev) =>
        prev.map((m) =>
          m.id === evt.payload.chatId
            ? {
                ...m,
                streaming: false,
                evalCount: evt.payload.evalCount,
                durationMs: evt.payload.durationMs,
              }
            : m,
        ),
      );
    });

    const offCancelled = client.onChatCancelled((evt) => {
      setActiveChatId((curr) => (curr === evt.payload.chatId ? null : curr));
      setChatMessages((prev) =>
        prev.map((m) => (m.id === evt.payload.chatId ? { ...m, streaming: false, cancelled: true } : m)),
      );
    });

    const offPullProgress = client.onModelPullProgress((evt) => {
      setPullProgress(evt.payload);
    });

    const offErr = client.onChatError((evt) => {
      setActiveChatId((curr) => (curr === evt.payload.chatId ? null : curr));
      setChatMessages((prev) =>
        prev.map((m) =>
          m.id === evt.payload.chatId
            ? { ...m, streaming: false, error: `${evt.payload.code}: ${evt.payload.message}` }
            : m,
        ),
      );
    });

    const offTasks = client.onTaskSnapshot((evt) => {
      setTaskSnapshot(evt.payload);
    });

    const isSelfTestQuery =
      typeof window !== "undefined" &&
      new URLSearchParams(window.location.search).get("selftest") === "1";
    if (isSelfTestQuery && !selfTestRanRef.current) {
      selfTestRanRef.current = true;
      void runSelfTestHandshake(client);
    } else {
      void client
        .getAppState()
        .then((res) => {
          setHostState(res.payload);
          setNotchState(res.payload.notchState);
          if (typeof res.payload.desktopControlEnabled === "boolean") {
            setDesktopControlEnabled(res.payload.desktopControlEnabled);
          }
          if (res.payload.desktopControl) {
            setDesktopControlStatus(res.payload.desktopControl);
          }
          if (!modelsReceivedRef.current || res.payload.installedModels.length > 0) {
            applyModelsSnapshot(
              res.payload.modelRuntimeStatus,
              res.payload.modelEndpoint,
              res.payload.engineVersion,
              "",
              res.payload.installedModels,
            );
          }
        })
        .catch(() => {});
      void client
        .listTasks()
        .then((res) => setTaskSnapshot(res.payload))
        .catch(() => {});
    }

    return () => {
      offReady();
      offNotch();
      offHotkey();
      offVoice();
      offVoiceTranscript();
      offVoiceModelProgress();
      offDesktopControl();
      offModels();
      offDelta();
      offDone();
      offCancelled();
      offPullProgress();
      offErr();
      offTasks();
      client.dispose();
      clientRef.current = null;
    };
  }, [runSelfTestHandshake, applyModelsSnapshot]);

  const handleRefreshModels = useCallback(async () => {
    const client = clientRef.current;
    if (!client) return;
    setRefreshingModels(true);
    setErrorBanner(null);
    try {
      const res = await client.refreshModels();
      modelsReceivedRef.current = true;
      applyModelsSnapshot(
        res.payload.status,
        res.payload.endpoint,
        res.payload.engineVersion,
        res.payload.message,
        res.payload.models,
      );
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setRefreshingModels(false);
    }
  }, [applyModelsSnapshot, t.errors.bridgeDisconnected]);

  const handleQuickStartOllama = useCallback(async () => {
    const client = clientRef.current;
    if (!client) return;
    setRefreshingModels(true);
    setErrorBanner(null);
    try {
      const res = await client.startOllamaService(true);
      if (!res.payload.ok && res.payload.message) {
        setErrorBanner(res.payload.message);
      }
      const modelsRes = await client.refreshModels();
      modelsReceivedRef.current = true;
      applyModelsSnapshot(
        modelsRes.payload.status,
        modelsRes.payload.endpoint,
        modelsRes.payload.engineVersion,
        modelsRes.payload.message,
        modelsRes.payload.models,
      );
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setRefreshingModels(false);
    }
  }, [applyModelsSnapshot, t.errors.bridgeDisconnected]);

  const handleToggleVoiceCapture = useCallback(() => {
    const client = clientRef.current;
    if (!client) return;
    if (!voiceStatus.capturing) {
      void client.startVoiceCapture().then((res) => setVoiceStatus(res.payload)).catch(() => {});
    } else {
      void client
        .stopVoiceCapture()
        .then((res) => {
          if (res.payload.ok && res.payload.text) {
            setDraft((prev) => (prev ? `${prev} ${res.payload.text}` : res.payload.text));
          } else if (res.payload.error) {
            setErrorBanner(res.payload.error);
          }
        })
        .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
    }
  }, [voiceStatus.capturing]);

  const attachFiles = useCallback(
    (files: FileList | File[]) => {
      const next: AttachedImage[] = [];
      const filesToEncode: Array<{ id: string; file: File }> = [];
      let rejected = false;
      for (const file of Array.from(files)) {
        if (!file.type.startsWith("image/")) {
          rejected = true;
          continue;
        }
        const id = `att_${Date.now().toString(36)}_${Math.random().toString(36).slice(2, 7)}`;
        next.push({
          id,
          name: file.name,
          sizeBytes: file.size,
          objectUrl: URL.createObjectURL(file),
        });
        filesToEncode.push({ id, file });
      }
      setErrorBanner(rejected ? t.errors.invalidImageType : null);
      if (next.length > 0) {
        setAttachments((prev) => [...prev, ...next]);
        for (const item of filesToEncode) {
          void encodeImageFileToBase64(item.file)
            .then((encoded) => {
              setAttachments((prev) =>
                prev.map((att) =>
                  att.id === item.id
                    ? {
                        ...att,
                        base64Data: encoded.base64,
                        ...(encoded.width !== undefined ? { width: encoded.width } : {}),
                        ...(encoded.height !== undefined ? { height: encoded.height } : {}),
                      }
                    : att,
                ),
              );
            })
            .catch(() => {
              // ignore non-fatal preview decode issue
            });
        }
      }
    },
    [t.errors.invalidImageType],
  );

  const removeAttachment = useCallback((id: string) => {
    setAttachments((prev) => {
      const target = prev.find((a) => a.id === id);
      if (target) URL.revokeObjectURL(target.objectUrl);
      return prev.filter((a) => a.id !== id);
    });
    setPreviewAttachmentId((prev) => (prev === id ? null : prev));
  }, []);

  const handleCancelChat = async () => {
    const client = clientRef.current;
    if (!client || !activeChatId) return;
    try {
      await client.cancelChat(activeChatId);
    } catch {
      // ignore
    }
  };

  const handleSubmit = async () => {
    const trimmed = draft.trim();
    const client = clientRef.current;
    if (!client || trimmed.length === 0) return;

    if (!selectedModel || activeChatId !== null) return;

    const encodedImages = attachments
      .map((a) => a.base64Data)
      .filter((b64): b64 is string => Boolean(b64 && b64.length > 0))
      .slice(0, 4);

    const activeModelMeta = installedModels.find((m) => m.name === selectedModel);
    if (encodedImages.length > 0 && activeModelMeta && activeModelMeta.supportsVision === false) {
      setErrorBanner(t.chat.nonVisionWarning);
    } else {
      setErrorBanner(null);
    }

    const userMsg: LocalChatMessage = { id: generateOpaqueId("usr"), role: "user", content: trimmed };
    const assistantId = generateOpaqueId("chat");
    const assistantPlaceholder: LocalChatMessage = {
      id: assistantId,
      role: "assistant",
      content: "",
      model: selectedModel,
      streaming: true,
    };

    const historyPayload = [
      ...chatMessages
        .filter((m) => m.content.trim().length > 0 && !m.error)
        .slice(-14)
        .map((m) => ({ role: m.role, content: m.content })),
      {
        role: "user" as const,
        content: trimmed,
        ...(encodedImages.length > 0 ? { imagesBase64: encodedImages } : {}),
      },
    ];

    setChatMessages((prev) => [...prev, userMsg, assistantPlaceholder]);
    setActiveChatId(assistantId);
    setDraft("");
    for (const att of attachments) {
      URL.revokeObjectURL(att.objectUrl);
    }
    setAttachments([]);
    setPreviewAttachmentId(null);

    try {
      await client.sendChat(assistantId, selectedModel, effort, historyPayload);
    } catch (err) {
      const msg = err instanceof Error ? err.message : t.errors.bridgeDisconnected;
      setActiveChatId(null);
      setChatMessages((prev) =>
        prev.map((m) => (m.id === assistantId ? { ...m, streaming: false, error: msg } : m)),
      );
    }
  };

  const handleApproveTask = async (
    taskId: string,
    actionId: string,
    previewDigest: string,
    decision: ApprovalDecision,
  ) => {
    const client = clientRef.current;
    if (!client) return;
    setTaskBusy(true);
    setErrorBanner(null);
    try {
      const snap = await client.approveTaskAction(taskId, actionId, previewDigest, decision);
      setTaskSnapshot(snap.payload);
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setTaskBusy(false);
    }
  };

  const handleCancelTask = async (taskId: string) => {
    const client = clientRef.current;
    if (!client) return;
    setTaskBusy(true);
    try {
      const snap = await client.cancelTask(taskId, "Cancelled by user.");
      setTaskSnapshot(snap.payload);
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setTaskBusy(false);
    }
  };

  const handleEmergencyStop = async () => {
    const client = clientRef.current;
    if (!client) return;
    setTaskBusy(true);
    try {
      const snap = await client.emergencyStop("Emergency Stop button pressed.");
      setTaskSnapshot(snap.payload);
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setTaskBusy(false);
    }
  };

  const handleRefreshWindows = async () => {
    const client = clientRef.current;
    if (!client) return;
    setObsBusy(true);
    setErrorBanner(null);
    try {
      const res = await client.listWindows();
      setObsWindows(res.payload.windows);
      if (res.payload.windows.length > 0 && !selectedHwnd) {
        setSelectedHwnd(res.payload.windows[0]?.hwnd ?? "");
      }
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setObsBusy(false);
    }
  };

  const handleInspectWindow = async (hwnd: string) => {
    const client = clientRef.current;
    if (!client) return;
    setObsBusy(true);
    setErrorBanner(null);
    try {
      const res = await client.inspectWindow(hwnd);
      setObsTree(res.payload);
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setObsBusy(false);
    }
  };

  const handleCaptureWindow = async (hwnd: string) => {
    const client = clientRef.current;
    if (!client) return;
    setObsBusy(true);
    setErrorBanner(null);
    try {
      const res = await client.captureWindow(hwnd);
      setObsCapture(res.payload);
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setObsBusy(false);
    }
  };

  const handleOcrWindow = async (hwnd: string) => {
    const client = clientRef.current;
    if (!client) return;
    setObsBusy(true);
    setErrorBanner(null);
    try {
      const res = await client.ocrWindow(hwnd);
      setObsOcrResult(res.payload);
    } catch (err) {
      setErrorBanner(err instanceof Error ? err.message : t.errors.bridgeDisconnected);
    } finally {
      setObsBusy(false);
    }
  };

  const refreshSchedules = useCallback(async () => {
    const client = clientRef.current;
    if (!client) return;
    try {
      const res = await client.listSchedules();
      setSchedules(res.payload.jobs);
    } catch {
      // ignore offline
    }
  }, []);

  const handleHighlightNode = async (node: UiaNodeInfo) => {
    const client = clientRef.current;
    if (!client || node.width <= 0 || node.height <= 0) return;
    try {
      await client.highlightRect(node.x, node.y, node.width, node.height, node.name || node.controlType);
    } catch {
      // ignore non-fatal highlight error
    }
  };

  const handleApplyHotkey = async (modifiers: HotkeyModifier[], key: string) => {
    const client = clientRef.current;
    if (!client) return;
    const status = await client.setHotkey(modifiers, key);
    setHostState((prev) =>
      prev
        ? {
            ...prev,
            hotkeyShortcut: status.payload.shortcut,
            hotkeyRegistered: status.payload.registered,
            hotkeyCollision: status.payload.collisionDetected,
            hotkeyMessage: status.payload.message,
          }
        : prev,
    );
  };

  const cycleEffort = () => {
    setEffort((prev) => (prev === "low" ? "balanced" : prev === "balanced" ? "high" : "low"));
  };

  const currentOrigin = typeof window !== "undefined" ? window.location.origin : "unknown";
  const isOfflineVirtualHost = currentOrigin === ALLOWED_VIRTUAL_HOST_ORIGIN;
  const isStreaming = activeChatId !== null;
  const activeTaskObj = taskSnapshot?.tasks.find((x) => x.taskId === taskSnapshot.activeTaskId) ?? null;

  let notchVisualState: NotchVisualState = "idle";
  if (errorBanner) {
    notchVisualState = "error";
  } else if (activeTaskObj?.pendingApproval || activeTaskObj?.status === "awaiting_approval") {
    notchVisualState = "waiting_for_approval";
  } else if (activeTaskObj?.status === "running") {
    notchVisualState = activeTaskObj.steps.length > 0 ? "executing" : "planning";
  } else if (isStreaming) {
    notchVisualState = "thinking";
  } else if (draft.trim().length > 0 || attachments.length > 0) {
    notchVisualState = "compose";
  } else if (capsuleHover) {
    notchVisualState = "hover";
  } else if (activeTaskObj?.status === "completed") {
    notchVisualState = "success";
  }

  useEffect(() => {
    if (!desktopControlStatus.active) return;
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === "Escape") {
        e.preventDefault();
        if (clientRef.current) {
          void clientRef.current.stopDesktopControl("Escape pressed in UI.");
        }
      }
    };
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [desktopControlStatus.active]);

  const canSend =
    nativeAttached && draft.trim().length > 0 && selectedModel.length > 0 && !isStreaming;

  if (notchState === "collapsed") {
    return (
      <div className="klyro-notch-capsule-host">
        <button
          type="button"
          className="klyro-notch-capsule"
          aria-label={t.notch.expandAria}
          onMouseEnter={() => setCapsuleHover(true)}
          onMouseLeave={() => setCapsuleHover(false)}
          onClick={() => {
            setCapsuleHover(false);
            void syncNotchState("expanded");
          }}
        >
          <span className="klyro-capsule-brand">
            <span className="klyro-mark-inline">
              <KlyroMark size={16} />
            </span>
            <span className="klyro-capsule-title">{t.common.appName}</span>
          </span>
          {(voiceStatus.capturing || voiceStatus.speaking || voiceStatus.muted) ? (
            <VoiceWaveform
              turnState={voiceStatus.turnState ?? (voiceStatus.speaking ? "speaking" : voiceStatus.capturing ? "listening" : "idle")}
              inputLevel={voiceStatus.inputLevel}
              outputLevel={voiceStatus.outputLevel ?? 0}
              bars={voiceStatus.waveformBars}
              compact
            />
          ) : (
            <span className={`klyro-state-pill klyro-state-pill--${notchVisualState}`}>
              <span className="klyro-state-dot" aria-hidden="true" />
              <span>{t.notch.states[notchVisualState]}</span>
            </span>
          )}
          <span className="klyro-capsule-kbd klyro-mono">
            {hostState?.hotkeyShortcut ?? "Alt+Shift+K"}
          </span>
        </button>
        {desktopControlStatus.active && (
          <button
            type="button"
            className="klyro-btn klyro-btn--danger klyro-btn--sm"
            aria-label="Stop desktop control"
            onClick={(e) => {
              e.stopPropagation();
              if (clientRef.current) {
                void clientRef.current.stopDesktopControl("Stop button clicked in capsule.");
              }
            }}
          >
            Stop (Esc)
          </button>
        )}
      </div>
    );
  }

  const effortLabel =
    effort === "low" ? t.input.effortLow : effort === "high" ? t.input.effortHigh : t.input.effortBalanced;

  return (
    <main
      className={`klyro-panel ${dragActive ? "klyro-panel--drag" : ""}`}
      onDragOver={(e) => {
        e.preventDefault();
        setDragActive(true);
      }}
      onDragLeave={() => setDragActive(false)}
      onDrop={(e) => {
        e.preventDefault();
        setDragActive(false);
        if (e.dataTransfer.files.length > 0) {
          attachFiles(e.dataTransfer.files);
        }
      }}
    >
      <header className="klyro-panel-header">
        <div className="klyro-header-top">
          <div className="klyro-brand">
            <span className="klyro-mark" aria-hidden="true">
              <KlyroMark size={16} />
            </span>
            <div className="klyro-brand-text">
              <div className="klyro-title-row">
                <h1 className="klyro-title">{t.common.appName}</h1>
                <span className="klyro-version-tag klyro-mono">v{CLIENT_VERSION}</span>
                <span className={`klyro-state-pill klyro-state-pill--${notchVisualState}`}>
                  <span className="klyro-state-dot" aria-hidden="true" />
                  <span>{t.notch.states[notchVisualState]}</span>
                </span>
              </div>
              <span className="klyro-subtitle">
                {isOfflineVirtualHost ? t.common.offlineLocal : t.common.previewMode}
              </span>
            </div>
          </div>

          <div className="klyro-header-controls">
            {!settingsOpen && (
              <button
                type="button"
                className="klyro-chip"
                aria-expanded={false}
                onClick={() => {
                  setModelMenuOpen(false);
                  setSettingsOpen(true);
                }}
              >
                {t.common.settings}
              </button>
            )}
            <button
              type="button"
              className="klyro-icon-btn"
              aria-label={t.notch.collapseAria}
              title={t.common.collapse}
              onClick={() => void syncNotchState("collapsed")}
            >
              <svg width="14" height="14" viewBox="0 0 24 24" fill="none" aria-hidden="true">
                <path d="M18 15L12 9L6 15" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" />
              </svg>
            </button>
            {nativeAttached && (
              <button
                type="button"
                className="klyro-icon-btn klyro-icon-btn--close"
                aria-label={t.notch.hideAria}
                title={t.common.hide}
                onClick={() => void syncNotchState("hidden")}
              >
                <svg width="13" height="13" viewBox="0 0 24 24" fill="none" aria-hidden="true">
                  <path d="M18 6L6 18M6 6L18 18" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" />
                </svg>
              </button>
            )}
          </div>
        </div>

        {!settingsOpen ? (
          <div className="klyro-hey-controls">
            <button
              type="button"
              className={`klyro-pill-toggle ${autoScreenContext ? "klyro-pill-toggle--active" : ""}`}
              aria-pressed={autoScreenContext}
              onClick={() => {
                const next = !autoScreenContext;
                setAutoScreenContext(next);
                if (clientRef.current) {
                  void clientRef.current.setScreenContext(next);
                }
              }}
            >
              {locale === "he-IL" ? "הקשר מסך" : "Screen Ask"}
            </button>

            <button
              type="button"
              className={`klyro-pill-toggle ${desktopControlEnabled ? "klyro-pill-toggle--active" : ""}`}
              aria-pressed={desktopControlEnabled}
              title="Off by default. Allows approved mouse & keyboard control in Notepad or test window."
              onClick={() => {
                const next = !desktopControlEnabled;
                setDesktopControlEnabled(next);
                if (clientRef.current) {
                  void clientRef.current.setDesktopControl(next).then((res) => {
                    setDesktopControlStatus(res.payload);
                    setDesktopControlEnabled(res.payload.enabled);
                  }).catch(() => {});
                }
              }}
            >
              {locale === "he-IL"
                ? desktopControlEnabled
                  ? "שליטה במסך: פועל"
                  : "שליטה במסך: כבוי"
                : desktopControlEnabled
                  ? "Desktop Control: ON"
                  : "Desktop Control: OFF"}
            </button>

            {desktopControlStatus.active && (
              <div className="klyro-dc-indicator" role="status" aria-live="polite">
                <span className="klyro-state-dot" aria-hidden="true" />
                <span>Controlling {desktopControlStatus.targetApp || "Target"}</span>
                <button
                  type="button"
                  className="klyro-btn klyro-btn--danger klyro-btn--sm"
                  onClick={() => {
                    if (clientRef.current) {
                      void clientRef.current.stopDesktopControl("Stop button clicked by user.");
                    }
                  }}
                >
                  Stop (Esc)
                </button>
              </div>
            )}

            <button
              type="button"
              className={`klyro-pill-toggle ${voiceStatus.capturing ? "klyro-pill-toggle--recording" : ""}`}
              onClick={handleToggleVoiceCapture}
            >
              {voiceStatus.capturing
                ? locale === "he-IL"
                  ? "עצור הקלטה"
                  : "Stop Mic"
                : voiceConfig.mode === "continuous"
                  ? locale === "he-IL"
                    ? "ללא ידיים"
                    : "Hands-Free"
                  : locale === "he-IL"
                    ? "לחץ לדיבור"
                    : "Push-to-Talk"}
            </button>

            {(voiceStatus.capturing || voiceStatus.speaking) && (
              <VoiceWaveform
                turnState={voiceStatus.turnState ?? (voiceStatus.speaking ? "speaking" : voiceStatus.capturing ? "listening" : "idle")}
                inputLevel={voiceStatus.inputLevel}
                outputLevel={voiceStatus.outputLevel ?? 0}
                bars={voiceStatus.waveformBars}
                compact
              />
            )}

            <button
              type="button"
              className={`klyro-pill-toggle ${voiceStatus.muted ? "klyro-pill-toggle--recording" : ""}`}
              onClick={() => {
                if (clientRef.current) {
                  void clientRef.current.setVoiceMuted(!voiceStatus.muted).then((res) => setVoiceStatus(res.payload)).catch(() => {});
                }
              }}
            >
              {voiceStatus.muted
                ? locale === "he-IL"
                  ? "מושתק"
                  : "Muted"
                : locale === "he-IL"
                  ? "השתק"
                  : "Mute"}
            </button>

            {voiceStatus.speaking && (
              <button
                type="button"
                className="klyro-pill-toggle klyro-pill-toggle--recording"
                onClick={() => {
                  if (clientRef.current) {
                    void clientRef.current.stopSpeaking().then((res) => setVoiceStatus(res.payload)).catch(() => {});
                  }
                }}
              >
                {locale === "he-IL" ? "עצור דיבור" : "Stop Voice"}
              </button>
            )}
          </div>
        ) : (
          <div className="klyro-settings-header">
            <div className="klyro-settings-title-row">
              <button
                type="button"
                className="klyro-settings-back"
                onClick={() => setSettingsOpen(false)}
              >
                <svg width="14" height="14" viewBox="0 0 24 24" fill="none" aria-hidden="true">
                  <path d="M15 18L9 12L15 6" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" />
                </svg>
                <span>{locale === "he-IL" ? "חזרה לצ'אט" : "Back to Chat"}</span>
              </button>
              <span className="klyro-settings-heading">{t.common.settings}</span>
            </div>
            <nav className="klyro-nav-tabs" aria-label="Settings sections">
              <button
                type="button"
                className={`klyro-nav-tab ${settingsTab === "general" ? "klyro-nav-tab--active" : ""}`}
                onClick={() => setSettingsTab("general")}
              >
                {locale === "he-IL" ? "כללי" : "General"}
              </button>
              <button
                type="button"
                className={`klyro-nav-tab ${settingsTab === "voice" ? "klyro-nav-tab--active" : ""}`}
                onClick={() => {
                  setSettingsTab("voice");
                  if (clientRef.current) {
                    void clientRef.current.getVoiceConfig().then((r) => setVoiceConfig(r.payload)).catch(() => {});
                    void clientRef.current.listVoiceDevices().then((r) => setVoiceDevices(r.payload)).catch(() => {});
                    void clientRef.current
                      .listVoiceModels()
                      .then((r) => {
                        setVoiceModels(r.payload.models);
                        setVoiceHardware(r.payload.hardware);
                      })
                      .catch(() => {});
                  }
                }}
              >
                {locale === "he-IL" ? "קול" : "Voice"}
              </button>
              <button
                type="button"
                className={`klyro-nav-tab ${settingsTab === "tasks" ? "klyro-nav-tab--active" : ""}`}
                onClick={() => {
                  setSettingsTab("tasks");
                  void refreshSchedules();
                }}
              >
                {t.tasks.tabTasks}
              </button>
              <button
                type="button"
                className={`klyro-nav-tab ${settingsTab === "observe" ? "klyro-nav-tab--active" : ""}`}
                onClick={() => setSettingsTab("observe")}
              >
                {t.observe.tabObserve}
              </button>
              <button
                type="button"
                className={`klyro-nav-tab ${settingsTab === "setup" ? "klyro-nav-tab--active" : ""}`}
                onClick={() => {
                  setSettingsTab("setup");
                  if (!setupStatus && clientRef.current) {
                    setSetupLoading(true);
                    void clientRef.current
                      .getSetupStatus()
                      .then((res) => setSetupStatus(res.payload))
                      .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)))
                      .finally(() => setSetupLoading(false));
                  }
                }}
              >
                {t.setup.tabSetup}
              </button>
              <button
                type="button"
                className={`klyro-nav-tab ${settingsTab === "memory" ? "klyro-nav-tab--active" : ""}`}
                onClick={() => {
                  setSettingsTab("memory");
                  if (clientRef.current) {
                    void clientRef.current
                      .listMemories()
                      .then((res) => setMemorySnapshot(res.payload))
                      .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
                  }
                }}
              >
                {t.memory.tabMemory}
              </button>
            </nav>
          </div>
        )}
      </header>

      {!nativeAttached && <div className="klyro-banner">{t.notch.standaloneHint}</div>}
      {errorBanner && <div className="klyro-banner klyro-banner--err">{errorBanner}</div>}

      <div className="klyro-timeline-scroll">
        {!settingsOpen && activeTaskObj?.pendingApproval && (
          <ApprovalCard
            challenge={activeTaskObj.pendingApproval}
            busy={taskBusy}
            onDecision={(decision) =>
              void handleApproveTask(
                activeTaskObj.taskId,
                activeTaskObj.pendingApproval!.actionId,
                activeTaskObj.pendingApproval!.previewDigest,
                decision,
              )
            }
            tTasks={t.tasks}
          />
        )}
        {!settingsOpen && chatMessages.length === 0 && proactiveCards.length > 0 && (
          <div className="klyro-proactive-bar" aria-label="Proactive suggestions">
            {proactiveCards.map((card) => (
              <div key={card.id} className="klyro-proactive-card">
                <div className="klyro-proactive-title">{card.title}</div>
                <div className="klyro-proactive-actions">
                  <button
                    type="button"
                    className="klyro-chip-btn"
                    onClick={() => {
                      setDraft(card.prompt);
                      setProactiveCards((prev) => prev.filter((c) => c.id !== card.id));
                      requestAnimationFrame(() => textareaRef.current?.focus());
                    }}
                  >
                    {locale === "he-IL" ? "בצע" : "Do it"}
                  </button>
                  <button
                    type="button"
                    className="klyro-chip-btn"
                    onClick={() => setProactiveCards((prev) => prev.filter((c) => c.id !== card.id))}
                  >
                    {locale === "he-IL" ? "דלג" : "Nah"}
                  </button>
                </div>
              </div>
            ))}
          </div>
        )}
        {!settingsOpen ? (
          <ChatThread
            messages={chatMessages}
            modelStatus={modelStatus}
            modelStatusMessage={modelStatusMessage}
            modelEndpoint={modelEndpoint}
            engineVersion={engineVersion}
            isStreaming={isStreaming}
            onCancelStream={() => void handleCancelChat()}
            onClear={() => setChatMessages([])}
            onRefreshModels={() => void handleRefreshModels()}
            refreshingModels={refreshingModels}
            onStartOllama={() => void handleQuickStartOllama()}
            onSpeak={(text) => {
              if (clientRef.current) {
                void clientRef.current
                  .speakText(text)
                  .then((res) => setVoiceStatus(res.payload))
                  .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
              }
            }}
            onSelectFollowUp={(pill) => setDraft(pill)}
            locale={locale}
            tChat={t.chat}
            tThinking={t.thinking}
            tCommon={t.common}
            tSetup={t.setup}
          />
        ) : settingsTab === "general" ? (
          <SettingsPopover
            locale={locale}
            onChangeLocale={handleChangeLocale}
            anchorMode={anchorMode}
            onChangeAnchorMode={(next) => {
              setAnchorMode(next);
              if (clientRef.current) {
                void clientRef.current.setAnchorMode(next);
              }
            }}
            desktopControlEnabled={desktopControlEnabled}
            onChangeDesktopControl={(next) => {
              setDesktopControlEnabled(next);
              if (clientRef.current) {
                void clientRef.current.setDesktopControl(next).then((res) => {
                  setDesktopControlStatus(res.payload);
                  setDesktopControlEnabled(res.payload.enabled);
                }).catch(() => {});
              }
            }}
            hotkeyShortcut={hostState?.hotkeyShortcut ?? "Alt+Shift+K"}
            hotkeyRegistered={hostState?.hotkeyRegistered ?? false}
            hotkeyCollision={hostState?.hotkeyCollision ?? false}
            hotkeyMessage={hostState?.hotkeyMessage ?? ""}
            onApplyHotkey={handleApplyHotkey}
            nativeAttached={nativeAttached}
            dpi={hostState?.dpi ?? 96}
            workAreaWidthDip={hostState?.workAreaWidthDip ?? 1920}
            workAreaHeightDip={hostState?.workAreaHeightDip ?? 1040}
            reducedMotion={reducedMotion}
            tSettings={t.settings}
            tCommon={t.common}
          />
        ) : settingsTab === "voice" ? (
          <VoicePanel
            config={voiceConfig}
            status={voiceStatus}
            inputs={voiceDevices.inputs}
            outputs={voiceDevices.outputs}
            models={voiceModels}
            hardware={voiceHardware}
            downloadProgress={voiceDownloadProgress}
            nativeAttached={nativeAttached}
            onUpdateConfig={async (patch) => {
              const merged = { ...voiceConfig, ...patch };
              setVoiceConfig(merged);
              if (clientRef.current) {
                const res = await clientRef.current.configureVoice(merged);
                setVoiceConfig(res.payload);
              }
            }}
            onPreview={async () => {
              if (clientRef.current) {
                const res = await clientRef.current.previewVoice();
                setVoiceStatus(res.payload);
              }
            }}
            onDownloadModel={async (modelId) => {
              if (clientRef.current) {
                const res = await clientRef.current.downloadVoiceModel(modelId);
                setVoiceModels(res.payload.models);
                setVoiceHardware(res.payload.hardware);
              }
            }}
            onDeleteModel={async (modelId) => {
              if (clientRef.current) {
                const res = await clientRef.current.deleteVoiceModel(modelId);
                setVoiceModels(res.payload.models);
                setVoiceHardware(res.payload.hardware);
              }
            }}
            onRefresh={async () => {
              if (clientRef.current) {
                const [devRes, modRes] = await Promise.all([
                  clientRef.current.listVoiceDevices(),
                  clientRef.current.listVoiceModels(),
                ]);
                setVoiceDevices(devRes.payload);
                setVoiceModels(modRes.payload.models);
                setVoiceHardware(modRes.payload.hardware);
              }
            }}
          />
        ) : settingsTab === "tasks" ? (
          <TaskQueuePanel
            snapshot={taskSnapshot}
            includeSensitiveStep={includeSensitiveStep}
            onToggleSensitive={setIncludeSensitiveStep}
            busy={taskBusy}
            onApprove={(taskId, actionId, digest, decision) =>
              void handleApproveTask(taskId, actionId, digest, decision)
            }
            onCancelTask={(taskId) => void handleCancelTask(taskId)}
            onEmergencyStop={() => void handleEmergencyStop()}
            schedules={schedules}
            onUpsertSchedule={(title, prompt, intervalMinutes) => {
              if (!clientRef.current) return;
              void clientRef.current
                .upsertSchedule({ title, prompt, intervalMinutes, enabled: true, requireApprovalOnSensitive: true })
                .then((res) => setSchedules(res.payload.jobs))
                .catch(() => {});
            }}
            onToggleSchedule={(id, enabled) => {
              if (!clientRef.current) return;
              void clientRef.current
                .toggleSchedule(id, enabled)
                .then((res) => setSchedules(res.payload.jobs))
                .catch(() => {});
            }}
            onDeleteSchedule={(id) => {
              if (!clientRef.current) return;
              void clientRef.current
                .deleteSchedule(id)
                .then((res) => setSchedules(res.payload.jobs))
                .catch(() => {});
            }}
            tTasks={t.tasks}
            tThinking={t.thinking}
            tCommon={t.common}
          />
        ) : settingsTab === "observe" ? (
          <ObservePanel
            windows={obsWindows}
            selectedHwnd={selectedHwnd}
            onSelectHwnd={setSelectedHwnd}
            tree={obsTree}
            capture={obsCapture}
            ocrResult={obsOcrResult}
            busy={obsBusy}
            onRefreshWindows={() => void handleRefreshWindows()}
            onInspect={(hwnd) => void handleInspectWindow(hwnd)}
            onCapture={(hwnd) => void handleCaptureWindow(hwnd)}
            onOcr={(hwnd) => void handleOcrWindow(hwnd)}
            onClearCapture={() => setObsCapture(null)}
            onHighlightNode={(node) => void handleHighlightNode(node)}
            tObserve={t.observe}
          />
        ) : settingsTab === "setup" ? (
          <ModelManagerPanel
            t={t}
            setupStatus={setupStatus}
            installedModels={installedModels}
            pullProgress={pullProgress}
            actionFeedback={setupFeedback}
            loading={setupLoading}
            onRefresh={() => {
              if (!clientRef.current) return;
              setSetupLoading(true);
              void clientRef.current
                .getSetupStatus()
                .then((res) => setSetupStatus(res.payload))
                .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)))
                .finally(() => setSetupLoading(false));
            }}
            onStartOllama={() => {
              if (!clientRef.current) return;
              void clientRef.current
                .startOllamaService(true)
                .then((res) => {
                  setSetupFeedback(res.payload.message);
                  return clientRef.current?.getSetupStatus();
                })
                .then((st) => {
                  if (st) setSetupStatus(st.payload);
                })
                .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)));
            }}
            onPullModel={(tag) => {
              if (!clientRef.current) return;
              setPullProgress({ model: tag, status: "starting", completedBytes: 0, totalBytes: 0, done: false, error: "" });
              void clientRef.current
                .pullModel(tag, true)
                .then((res) => setSetupFeedback(res.payload.message))
                .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)));
            }}
            onCancelPull={(tag) => {
              if (!clientRef.current) return;
              void clientRef.current
                .cancelModelPull(tag)
                .then((res) => setSetupFeedback(res.payload.message))
                .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)));
            }}
            onDeleteModel={(tag) => {
              if (!clientRef.current) return;
              void clientRef.current
                .deleteModel(tag, true)
                .then((res) => setSetupFeedback(res.payload.message))
                .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)));
            }}
            onCompleteSetup={() => {
              if (!clientRef.current) return;
              void clientRef.current
                .completeSetup()
                .then((res) => setSetupStatus(res.payload))
                .catch((err) => setSetupFeedback(err instanceof Error ? err.message : String(err)));
            }}
          />
        ) : (
          <MemoryPanel
            t={t}
            snapshot={memorySnapshot}
            exportPreview={exportPreview}
            onRefresh={(q) => {
              if (!clientRef.current) return;
              void clientRef.current.listMemories(q).then((res) => setMemorySnapshot(res.payload)).catch(() => {});
            }}
            onUpsert={(item) => {
              if (!clientRef.current) return;
              void clientRef.current
                .upsertMemory(item)
                .then((res) => setMemorySnapshot(res.payload))
                .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
            }}
            onDelete={(id) => {
              if (!clientRef.current) return;
              void clientRef.current
                .deleteMemory(id)
                .then((res) => setMemorySnapshot(res.payload))
                .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
            }}
            onWipeAll={() => {
              if (!clientRef.current) return;
              void clientRef.current
                .wipeMemories(true)
                .then((res) => setMemorySnapshot(res.payload))
                .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
            }}
            onExportMemories={() => {
              if (!clientRef.current) return;
              void clientRef.current
                .exportMemories()
                .then((res) => setExportPreview(res.payload.json))
                .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
            }}
            onExportDiagnostics={() => {
              if (!clientRef.current) return;
              void clientRef.current
                .exportScrubbedDiagnostics()
                .then((res) => setExportPreview(res.payload.json))
                .catch((err) => setErrorBanner(err instanceof Error ? err.message : String(err)));
            }}
            onClearExportPreview={() => setExportPreview("")}
          />
        )}
      </div>

      {!settingsOpen && (
        <div className="klyro-composer-dock">
          <KlyroPromptInput
            draft={draft}
            onDraftChange={setDraft}
            placeholder={t.chat.emptyChatHint}
            textareaRef={textareaRef}
            attachments={attachments}
            previewAttachmentId={previewAttachmentId}
            onSelectPreview={setPreviewAttachmentId}
            onAttachFiles={attachFiles}
            onRemoveAttachment={removeAttachment}
            installedModels={installedModels}
            selectedModel={selectedModel}
            onSelectModel={setSelectedModel}
            modelStatus={modelStatus}
            modelMenuOpen={modelMenuOpen}
            onToggleModelMenu={() => {
              setSettingsOpen(false);
              setModelMenuOpen((v) => !v);
            }}
            onCloseModelMenu={() => setModelMenuOpen(false)}
            onRefreshModels={() => void handleRefreshModels()}
            refreshingModels={refreshingModels}
            nativeAttached={nativeAttached}
            effort={effort}
            effortLabel={effortLabel}
            onCycleEffort={cycleEffort}
            isStreaming={isStreaming}
            canSend={canSend}
            voiceCapturing={voiceStatus.capturing}
            onToggleVoiceCapture={handleToggleVoiceCapture}
            onSubmit={() => void handleSubmit()}
            onCancelStream={() => void handleCancelChat()}
            dragActive={dragActive}
            tInput={t.input}
            tAttachments={t.attachments}
            tChat={t.chat}
            tCommon={t.common}
          />
        </div>
      )}
    </main>
  );
}
