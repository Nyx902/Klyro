export const PROTOCOL_SCHEMA_VERSION = 1 as const;
export const CLIENT_VERSION = "1.0.0-rc.1";
export const ALLOWED_VIRTUAL_HOST_ORIGIN = "https://app.klyro.local";

export type BridgeKind = "request" | "response" | "event";
export type NotchState = "hidden" | "collapsed" | "expanded";
export type AnchorMode = "top_notch" | "cursor";
export type HotkeyModifier = "Ctrl" | "Alt" | "Shift" | "Win";
export type ReasoningEffort = "low" | "balanced" | "high";
export type ModelRuntimeStatus = "ready" | "no_models" | "service_stopped" | "error";
export type RiskLevel = "R0_observe" | "R1_reversible" | "R2_mutating" | "R3_sensitive" | "R4_critical";
export type TaskStatus =
  | "queued"
  | "running"
  | "awaiting_approval"
  | "completed"
  | "partially_completed"
  | "failed"
  | "cancelled";
export type StepStatus = "pending" | "attempted" | "awaiting_approval" | "verified" | "denied" | "cancelled";
export type ApprovalDecision = "approve_once" | "deny" | "cancel_task";

export interface ApprovalChallenge {
  actionId: string;
  taskId: string;
  risk: RiskLevel;
  operation: string;
  targetApp: string;
  targetDetail: string;
  sideEffectSummary: string;
  previewText: string;
  previewDigest: string;
  expiresAtUtc: string;
}

export interface TaskStepInfo {
  actionId: string;
  operation: string;
  title: string;
  targetApp: string;
  risk: RiskLevel;
  status: StepStatus;
  evidence: string;
  updatedAtUtc: string;
}

export interface TaskRecordInfo {
  taskId: string;
  prompt: string;
  status: TaskStatus;
  planSummary: string;
  verifiedSteps: number;
  totalSteps: number;
  summaryMessage: string;
  createdAtUtc: string;
  steps: TaskStepInfo[];
  pendingApproval: ApprovalChallenge | null;
}

export interface TaskQueueSnapshot {
  activeTaskId: string;
  leaseEpoch: number;
  emergencyStopCount: number;
  tasks: TaskRecordInfo[];
}

export interface DesktopWindowInfo {
  hwnd: string;
  pid: number;
  title: string;
  processName: string;
  x: number;
  y: number;
  width: number;
  height: number;
  dpi: number;
  isForeground: boolean;
}

export interface UiaNodeInfo {
  automationId: string;
  name: string;
  controlType: string;
  x: number;
  y: number;
  width: number;
  height: number;
  depth: number;
  isEnabled: boolean;
  isOffscreen: boolean;
  isPassword: boolean;
}

export interface UiaTreeSnapshot {
  ok: boolean;
  hwnd: string;
  windowTitle: string;
  dpi: number;
  truncated: boolean;
  errorCategory: string;
  errorDetail: string;
  nodes: UiaNodeInfo[];
}

export interface WindowCaptureSnapshot {
  ok: boolean;
  hwnd: string;
  widthPx: number;
  heightPx: number;
  dpi: number;
  capturedAtUtc: string;
  pngBase64: string;
  errorDetail: string;
}

export interface HardwareProfileInfo {
  cpuName: string;
  logicalCores: number;
  totalRamMb: number;
  availableRamMb: number;
  gpuName: string;
  dedicatedVramMb: number;
  hasDiscreteGpu: boolean;
  freeDiskMb: number;
  hardwareTier: string;
  ollamaInstalled: boolean;
  ollamaExecutablePath: string;
}

export interface ModelRecommendationInfo {
  tag: string;
  displayName: string;
  estimatedDownloadGb: number;
  recommended: boolean;
  fitsHardware: boolean;
  diskSpaceSufficient: boolean;
  supportsVision: boolean;
  supportsHebrew: boolean;
  reason: string;
}

export interface SetupStatusPayload {
  hardware: HardwareProfileInfo;
  recommendations: ModelRecommendationInfo[];
  modelRuntimeStatus: ModelRuntimeStatus;
  engineVersion: string;
  installedModels: InstalledModelInfo[];
  firstRunCompleted: boolean;
}

export interface ModelPullProgressPayload {
  model: string;
  status: string;
  completedBytes: number;
  totalBytes: number;
  done: boolean;
  error: string;
}

export interface ModelsActionResultPayload {
  action: string;
  ok: boolean;
  message: string;
}

export interface MemoryItemInfo {
  id: string;
  category: "preference" | "fact" | "workflow" | "note";
  title: string;
  content: string;
  createdAtUtc: string;
  updatedAtUtc: string;
}

export interface MemorySnapshotPayload {
  items: MemoryItemInfo[];
  totalCount: number;
  recoveredFromCorruption: boolean;
}

export interface MemoryExportedPayload {
  json: string;
  itemCount: number;
}

export interface DiagnosticsExportedPayload {
  json: string;
  scrubbed: boolean;
}

export type BridgeErrorCode =
  | "INVALID_JSON"
  | "UNSUPPORTED_SCHEMA_VERSION"
  | "UNKNOWN_MESSAGE_TYPE"
  | "INVALID_PAYLOAD"
  | "PAYLOAD_TOO_LARGE"
  | "ORIGIN_DENIED";

export interface InstalledModelInfo {
  name: string;
  digest: string;
  sizeBytes: number;
  family: string;
  parameterSize: string;
  quantizationLevel: string;
  capabilities?: string[];
  supportsVision?: boolean;
  supportsTools?: boolean;
  supportsThinking?: boolean;
  isCloudTag?: boolean;
  contextLength?: number;
}

export interface ChatTurnMessage {
  role: "user" | "assistant";
  content: string;
  imagesBase64?: string[];
}

export interface OcrLineInfo {
  text: string;
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface OcrWindowSnapshot {
  ok: boolean;
  hwnd: string;
  languageTag: string;
  fullText: string;
  errorDetail: string;
  lines: OcrLineInfo[];
}

export interface ScheduleJobInfo {
  id: string;
  title: string;
  prompt: string;
  intervalMinutes: number;
  requireApprovalOnSensitive: boolean;
  enabled: boolean;
  lastStatus: string;
  lastMessage: string;
}

export interface BridgeEnvelopeBase<
  TKind extends BridgeKind,
  TType extends string,
  TPayload extends Record<string, unknown>,
> {
  schemaVersion: typeof PROTOCOL_SCHEMA_VERSION;
  kind: TKind;
  type: TType;
  requestId: string;
  correlationId: string;
  timestampUtc: string;
  payload: TPayload;
}

export type BridgePingRequest = BridgeEnvelopeBase<
  "request",
  "bridge.ping",
  { nonce: string; clientVersion: string }
>;

export type BridgePongResponse = BridgeEnvelopeBase<
  "response",
  "bridge.pong",
  {
    nonce: string;
    appVersion: string;
    osBuild: string;
    arch: string;
    deploymentMode: string;
    nativeProcessId: number;
    receivedAtUtc: string;
  }
>;

export type AppGetStateRequest = BridgeEnvelopeBase<"request", "app.getState", Record<string, never>>;

export type DesktopControlStatusPayload = {
  enabled: boolean;
  active: boolean;
  approved: boolean;
  requiresFreshApproval: boolean;
  sessionId: string;
  goal: string;
  targetApp: string;
  targetHwnd: number;
  targetDpi: number;
  lastStopReason: string;
  queuedActionCount: number;
};

export type AppStateResponse = BridgeEnvelopeBase<
  "response",
  "app.state",
  {
    appVersion: string;
    osBuild: string;
    arch: string;
    deploymentMode: string;
    nativeProcessId: number;
    notchState: NotchState;
    anchorMode?: AnchorMode;
    autoScreenContext?: boolean;
    desktopControlEnabled?: boolean;
    desktopControl?: DesktopControlStatusPayload | undefined;
    dpi: number;
    workAreaWidthDip: number;
    workAreaHeightDip: number;
    hotkeyShortcut: string;
    hotkeyRegistered: boolean;
    hotkeyCollision: boolean;
    hotkeyMessage: string;
    modelRuntimeStatus: ModelRuntimeStatus;
    modelEndpoint: string;
    engineVersion: string;
    installedModels: InstalledModelInfo[];
  }
>;

export type NotchSetStateRequest = BridgeEnvelopeBase<
  "request",
  "notch.setState",
  { state: NotchState; expandedHeightDip?: number }
>;

export type NotchSetAnchorModeRequest = BridgeEnvelopeBase<
  "request",
  "notch.setAnchorMode",
  { anchorMode: AnchorMode }
>;

export type ChatSetScreenContextRequest = BridgeEnvelopeBase<
  "request",
  "chat.setScreenContext",
  { enabled: boolean }
>;

export type ChatSetDesktopControlRequest = BridgeEnvelopeBase<
  "request",
  "chat.setDesktopControl",
  { enabled: boolean }
>;

export type DesktopControlStopRequest = BridgeEnvelopeBase<
  "request",
  "desktopControl.stop",
  { reason: string }
>;

export type DesktopControlStatusMessage = BridgeEnvelopeBase<
  "response" | "event",
  "desktopControl.status",
  DesktopControlStatusPayload
>;

export type VoiceMode = "push_to_talk" | "continuous";
export type VoicePersonality = "natural" | "professional" | "friendly" | "calm" | "energetic";
export type VoiceTurnState = "idle" | "listening" | "thinking" | "speaking" | "interrupted" | "muted" | "error";

export interface VoiceStatusPayload {
  capturing: boolean;
  speaking: boolean;
  asrAvailable: boolean;
  ttsAvailable: boolean;
  workerRunning?: boolean | undefined;
  cudaAvailable?: boolean | undefined;
  muted?: boolean | undefined;
  turnState?: VoiceTurnState | undefined;
  mode?: VoiceMode | undefined;
  activeModel?: string | undefined;
  activeVoice?: string | undefined;
  detectedLanguage?: string | undefined;
  inputLevel: number;
  outputLevel?: number | undefined;
  waveformBars?: number[] | undefined;
  firstAudioMs?: number | undefined;
  asrLatencyMs?: number | undefined;
  ttsRtf?: number | undefined;
  underrunCount?: number | undefined;
  detail: string;
}

export interface VoiceTranscriptPayload {
  ok: boolean;
  text: string;
  language?: string | undefined;
  latencyMs?: number | undefined;
  error: string;
}

export interface VoiceConfigPayload {
  mode: VoiceMode;
  personality: VoicePersonality;
  ttsModel: string;
  asrModel: string;
  voiceId: string;
  language: string;
  speed: number;
  volume: number;
  expressiveness: number;
  micSensitivity: number;
  bargeInSensitivity: number;
  inputDeviceId: string;
  outputDeviceId: string;
  muted: boolean;
  autoSpeakResponses: boolean;
  aecEnabled: boolean;
  noiseSuppressionEnabled: boolean;
}

export interface VoiceDeviceInfo {
  id: string;
  name: string;
  isDefault: boolean;
  isCapture: boolean;
}

export interface VoiceIdentityInfo {
  id: string;
  name: string;
  lang: string;
  gender: string;
}

export interface VoiceModelInfo {
  id: string;
  name: string;
  kind: "tts" | "asr" | "vad" | string;
  license: string;
  sizeMb: number;
  installed: boolean;
  packageAvailable: boolean;
  supportsSpeed: boolean;
  supportsExpressiveness: boolean;
  languages: string[];
  voices: VoiceIdentityInfo[];
}

export interface VoiceHardwareCapabilities {
  workerRunning: boolean;
  cudaAvailable: boolean;
  gpuName: string;
  vramTotalMb: number;
  vramFreeMb: number;
  cpuThreads: number;
}

export interface VoiceModelProgressPayload {
  modelId: string;
  percent: number;
  stage: string;
}

export type VoiceStatusMessage = BridgeEnvelopeBase<
  "response" | "event",
  "voice.status",
  VoiceStatusPayload & Record<string, unknown>
>;
export type VoiceTranscriptResponse = BridgeEnvelopeBase<
  "response" | "event",
  "voice.transcript",
  VoiceTranscriptPayload & Record<string, unknown>
>;
export type VoiceConfigResponse = BridgeEnvelopeBase<
  "response",
  "voice.config",
  VoiceConfigPayload & Record<string, unknown>
>;
export type VoiceDevicesResponse = BridgeEnvelopeBase<
  "response",
  "voice.devices",
  { inputs: VoiceDeviceInfo[]; outputs: VoiceDeviceInfo[] }
>;
export type VoiceModelsResponse = BridgeEnvelopeBase<
  "response",
  "voice.models",
  { hardware: VoiceHardwareCapabilities; models: VoiceModelInfo[] }
>;
export type VoiceModelProgressEvent = BridgeEnvelopeBase<
  "event",
  "voice.modelProgress",
  VoiceModelProgressPayload & Record<string, unknown>
>;

export type NotchStateChangedMessage = BridgeEnvelopeBase<
  "response" | "event",
  "notch.stateChanged",
  {
    state: NotchState;
    anchorMode?: AnchorMode;
    dpi: number;
    workAreaWidthDip: number;
    workAreaHeightDip: number;
  }
>;

export type HotkeySetRequest = BridgeEnvelopeBase<
  "request",
  "hotkey.set",
  { modifiers: HotkeyModifier[]; key: string }
>;

export type HotkeyStatusMessage = BridgeEnvelopeBase<
  "response" | "event",
  "hotkey.status",
  {
    shortcut: string;
    registered: boolean;
    collisionDetected: boolean;
    message: string;
  }
>;

export type ModelsRefreshRequest = BridgeEnvelopeBase<"request", "models.refresh", Record<string, never>>;

export type ModelsListMessage = BridgeEnvelopeBase<
  "response" | "event",
  "models.list",
  {
    status: ModelRuntimeStatus;
    endpoint: string;
    engineVersion: string;
    message: string;
    models: InstalledModelInfo[];
  }
>;

export type ChatSendRequest = BridgeEnvelopeBase<
  "request",
  "chat.send",
  {
    chatId: string;
    model: string;
    effort: ReasoningEffort;
    messages: ChatTurnMessage[];
  }
>;

export type ChatStartedResponse = BridgeEnvelopeBase<
  "response",
  "chat.started",
  { chatId: string; model: string }
>;

export type ChatDeltaEvent = BridgeEnvelopeBase<
  "event",
  "chat.delta",
  { chatId: string; model: string; delta: string }
>;

export type ChatCompletedEvent = BridgeEnvelopeBase<
  "event",
  "chat.completed",
  { chatId: string; model: string; evalCount: number; durationMs: number }
>;

export type ChatCancelRequest = BridgeEnvelopeBase<"request", "chat.cancel", { chatId: string }>;

export type ChatCancelledMessage = BridgeEnvelopeBase<
  "response" | "event",
  "chat.cancelled",
  { chatId: string; reason: string }
>;

export type ChatErrorEvent = BridgeEnvelopeBase<
  "event",
  "chat.error",
  { chatId: string; code: string; message: string }
>;

export type TaskSubmitRequest = BridgeEnvelopeBase<
  "request",
  "task.submit",
  { prompt: string; includeSensitiveStep: boolean }
>;

export type TaskApproveRequest = BridgeEnvelopeBase<
  "request",
  "task.approve",
  { taskId: string; actionId: string; previewDigest: string; decision: ApprovalDecision }
>;

export type TaskCancelRequest = BridgeEnvelopeBase<
  "request",
  "task.cancel",
  { taskId: string; reason: string }
>;

export type TaskEmergencyStopRequest = BridgeEnvelopeBase<
  "request",
  "task.emergencyStop",
  { reason: string }
>;

export type TaskListRequest = BridgeEnvelopeBase<"request", "task.list", Record<string, never>>;

export type TaskSnapshotMessage = BridgeEnvelopeBase<
  "response" | "event",
  "task.snapshot",
  {
    activeTaskId: string;
    leaseEpoch: number;
    emergencyStopCount: number;
    tasks: TaskRecordInfo[];
  }
>;

export type ObsWindowsResponse = BridgeEnvelopeBase<
  "response",
  "obs.windows",
  { windows: DesktopWindowInfo[] }
>;

export type ObsTreeResponse = BridgeEnvelopeBase<
  "response",
  "obs.tree",
  UiaTreeSnapshot & Record<string, unknown>
>;

export type ObsHighlightedResponse = BridgeEnvelopeBase<
  "response",
  "obs.highlighted",
  { shown: boolean }
>;

export type ObsCapturedResponse = BridgeEnvelopeBase<
  "response",
  "obs.captured",
  WindowCaptureSnapshot & Record<string, unknown>
>;

export type ObsOcrResultResponse = BridgeEnvelopeBase<
  "response",
  "obs.ocrResult",
  OcrWindowSnapshot & Record<string, unknown>
>;

export type ScheduleSnapshotResponse = BridgeEnvelopeBase<
  "response" | "event",
  "schedule.snapshot",
  { jobs: ScheduleJobInfo[] } & Record<string, unknown>
>;

export type SetupStatusMessage = BridgeEnvelopeBase<
  "response" | "event",
  "setup.status",
  SetupStatusPayload & Record<string, unknown>
>;

export type ModelsPullProgressEvent = BridgeEnvelopeBase<
  "event",
  "models.pullProgress",
  ModelPullProgressPayload & Record<string, unknown>
>;

export type ModelsActionResultResponse = BridgeEnvelopeBase<
  "response",
  "models.actionResult",
  ModelsActionResultPayload & Record<string, unknown>
>;

export type MemorySnapshotResponse = BridgeEnvelopeBase<
  "response",
  "memory.snapshot",
  MemorySnapshotPayload & Record<string, unknown>
>;

export type MemoryExportedResponse = BridgeEnvelopeBase<
  "response",
  "memory.exported",
  MemoryExportedPayload & Record<string, unknown>
>;

export type DiagnosticsExportedResponse = BridgeEnvelopeBase<
  "response",
  "diagnostics.exported",
  DiagnosticsExportedPayload & Record<string, unknown>
>;

export type BridgeErrorResponse = BridgeEnvelopeBase<
  "response",
  "bridge.error",
  { code: BridgeErrorCode; message: string }
>;

export type HostReadyEvent = BridgeEnvelopeBase<
  "event",
  "host.ready",
  { appVersion: string; selfTestMode: boolean; offlineVirtualHost: string }
>;

export type SelfTestReportEvent = BridgeEnvelopeBase<
  "event",
  "bridge.selfTestReport",
  { passed: boolean; nonceMatched: boolean; detail: string }
>;

export type IncomingBridgeMessage =
  | BridgePongResponse
  | BridgeErrorResponse
  | HostReadyEvent
  | AppStateResponse
  | NotchStateChangedMessage
  | HotkeyStatusMessage
  | ModelsListMessage
  | ChatStartedResponse
  | ChatDeltaEvent
  | ChatCompletedEvent
  | ChatCancelledMessage
  | ChatErrorEvent
  | TaskSnapshotMessage
  | ObsWindowsResponse
  | ObsTreeResponse
  | ObsHighlightedResponse
  | ObsCapturedResponse
  | ObsOcrResultResponse
  | ScheduleSnapshotResponse
  | SetupStatusMessage
  | DesktopControlStatusMessage
  | ModelsPullProgressEvent
  | ModelsActionResultResponse
  | MemorySnapshotResponse
  | MemoryExportedResponse
  | DiagnosticsExportedResponse
  | VoiceStatusMessage
  | VoiceTranscriptResponse
  | VoiceConfigResponse
  | VoiceDevicesResponse
  | VoiceModelsResponse
  | VoiceModelProgressEvent
  | DesktopControlStatusMessage;

export interface WebViewTransport {
  postMessage(message: unknown): void;
  addMessageListener(handler: (data: unknown) => void): () => void;
}

const VALID_ERROR_CODES = new Set<string>([
  "INVALID_JSON",
  "UNSUPPORTED_SCHEMA_VERSION",
  "UNKNOWN_MESSAGE_TYPE",
  "INVALID_PAYLOAD",
  "PAYLOAD_TOO_LARGE",
  "ORIGIN_DENIED",
]);

const VALID_NOTCH_STATES = new Set<string>(["hidden", "collapsed", "expanded"]);
const VALID_MODEL_STATUSES = new Set<string>(["ready", "no_models", "service_stopped", "error"]);

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

function isBoundedNonEmptyString(value: unknown, maxLen: number): value is string {
  return typeof value === "string" && value.length >= 1 && value.length <= maxLen;
}

function isBoundedString(value: unknown, maxLen: number): value is string {
  return typeof value === "string" && value.length <= maxLen;
}

function parseInstalledModel(raw: unknown): InstalledModelInfo | null {
  if (!isRecord(raw)) return null;
  if (
    !isBoundedNonEmptyString(raw.name, 128) ||
    typeof raw.digest !== "string" ||
    typeof raw.sizeBytes !== "number" ||
    typeof raw.family !== "string" ||
    typeof raw.parameterSize !== "string" ||
    typeof raw.quantizationLevel !== "string"
  ) {
    return null;
  }
  const info: InstalledModelInfo = {
    name: raw.name,
    digest: raw.digest,
    sizeBytes: raw.sizeBytes,
    family: raw.family,
    parameterSize: raw.parameterSize,
    quantizationLevel: raw.quantizationLevel,
  };
  if (Array.isArray(raw.capabilities)) {
    info.capabilities = raw.capabilities.filter((c): c is string => typeof c === "string");
  }
  if (typeof raw.supportsVision === "boolean") info.supportsVision = raw.supportsVision;
  if (typeof raw.supportsTools === "boolean") info.supportsTools = raw.supportsTools;
  if (typeof raw.supportsThinking === "boolean") info.supportsThinking = raw.supportsThinking;
  if (typeof raw.isCloudTag === "boolean") info.isCloudTag = raw.isCloudTag;
  if (typeof raw.contextLength === "number") info.contextLength = raw.contextLength;
  return info;
}

function parseModelsArray(raw: unknown): InstalledModelInfo[] | null {
  if (!Array.isArray(raw)) return null;
  const out: InstalledModelInfo[] = [];
  for (const item of raw) {
    const parsed = parseInstalledModel(item);
    if (!parsed) return null;
    out.push(parsed);
  }
  return out;
}

export function isAllowedOrigin(sourceUrl: string): boolean {
  try {
    const parsed = new URL(sourceUrl);
    return parsed.origin === ALLOWED_VIRTUAL_HOST_ORIGIN && parsed.protocol === "https:";
  } catch {
    return false;
  }
}

export function generateOpaqueId(prefix: string): string {
  if (typeof crypto !== "undefined" && typeof crypto.randomUUID === "function") {
    return `${prefix}_${crypto.randomUUID().replace(/-/g, "")}`;
  }
  const randomPart = Math.random().toString(36).slice(2, 14);
  return `${prefix}_${Date.now().toString(36)}_${randomPart}`;
}

export function createPingRequest(nonce: string, requestId = generateOpaqueId("req")): BridgePingRequest {
  if (!isBoundedNonEmptyString(nonce, 128)) {
    throw new Error("Ping nonce must be a non-empty string up to 128 chars.");
  }
  return {
    schemaVersion: PROTOCOL_SCHEMA_VERSION,
    kind: "request",
    type: "bridge.ping",
    requestId,
    correlationId: requestId,
    timestampUtc: new Date().toISOString(),
    payload: { nonce, clientVersion: CLIENT_VERSION },
  };
}

export function createSelfTestReport(
  passed: boolean,
  nonceMatched: boolean,
  detail: string,
  correlationId: string,
): SelfTestReportEvent {
  return {
    schemaVersion: PROTOCOL_SCHEMA_VERSION,
    kind: "event",
    type: "bridge.selfTestReport",
    requestId: generateOpaqueId("evt"),
    correlationId: isBoundedNonEmptyString(correlationId, 64) ? correlationId : generateOpaqueId("corr"),
    timestampUtc: new Date().toISOString(),
    payload: {
      passed,
      nonceMatched,
      detail: detail.slice(0, 256) || "completed",
    },
  };
}

export function parseIncomingBridgeMessage(raw: unknown): IncomingBridgeMessage | null {
  let obj: unknown = raw;
  if (typeof raw === "string") {
    try {
      obj = JSON.parse(raw);
    } catch {
      return null;
    }
  }
  if (!isRecord(obj) || obj.schemaVersion !== PROTOCOL_SCHEMA_VERSION) {
    return null;
  }
  if (
    !isBoundedNonEmptyString(obj.requestId, 64) ||
    !isBoundedNonEmptyString(obj.correlationId, 64) ||
    !isBoundedNonEmptyString(obj.timestampUtc, 64) ||
    !isRecord(obj.payload)
  ) {
    return null;
  }

  const p = obj.payload;

  if (obj.kind === "response" && obj.type === "bridge.pong") {
    if (
      isBoundedNonEmptyString(p.nonce, 128) &&
      isBoundedNonEmptyString(p.appVersion, 32) &&
      isBoundedNonEmptyString(p.osBuild, 64) &&
      isBoundedNonEmptyString(p.arch, 32) &&
      isBoundedNonEmptyString(p.deploymentMode, 64) &&
      typeof p.nativeProcessId === "number" &&
      Number.isInteger(p.nativeProcessId) &&
      p.nativeProcessId >= 1 &&
      isBoundedNonEmptyString(p.receivedAtUtc, 64)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "bridge.pong",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          nonce: p.nonce,
          appVersion: p.appVersion,
          osBuild: p.osBuild,
          arch: p.arch,
          deploymentMode: p.deploymentMode,
          nativeProcessId: p.nativeProcessId,
          receivedAtUtc: p.receivedAtUtc,
        },
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "app.state") {
    const models = parseModelsArray(p.installedModels);
    if (
      models &&
      isBoundedNonEmptyString(p.appVersion, 32) &&
      isBoundedNonEmptyString(p.osBuild, 64) &&
      isBoundedNonEmptyString(p.arch, 32) &&
      isBoundedNonEmptyString(p.deploymentMode, 64) &&
      typeof p.nativeProcessId === "number" &&
      typeof p.notchState === "string" &&
      VALID_NOTCH_STATES.has(p.notchState) &&
      typeof p.dpi === "number" &&
      typeof p.workAreaWidthDip === "number" &&
      typeof p.workAreaHeightDip === "number" &&
      isBoundedNonEmptyString(p.hotkeyShortcut, 64) &&
      typeof p.hotkeyRegistered === "boolean" &&
      typeof p.hotkeyCollision === "boolean" &&
      isBoundedString(p.hotkeyMessage, 256) &&
      typeof p.modelRuntimeStatus === "string" &&
      VALID_MODEL_STATUSES.has(p.modelRuntimeStatus) &&
      isBoundedString(p.modelEndpoint, 128) &&
      isBoundedString(p.engineVersion, 64)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "app.state",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          appVersion: p.appVersion,
          osBuild: p.osBuild,
          arch: p.arch,
          deploymentMode: p.deploymentMode,
          nativeProcessId: p.nativeProcessId,
          notchState: p.notchState as NotchState,
          anchorMode: p.anchorMode === "cursor" ? ("cursor" as AnchorMode) : ("top_notch" as AnchorMode),
          autoScreenContext: typeof p.autoScreenContext === "boolean" ? p.autoScreenContext : true,
          desktopControlEnabled: typeof p.desktopControlEnabled === "boolean" ? p.desktopControlEnabled : false,
          desktopControl: (p.desktopControl && typeof p.desktopControl === "object")
            ? (p.desktopControl as DesktopControlStatusPayload)
            : undefined,
          dpi: p.dpi,
          workAreaWidthDip: p.workAreaWidthDip,
          workAreaHeightDip: p.workAreaHeightDip,
          hotkeyShortcut: p.hotkeyShortcut,
          hotkeyRegistered: p.hotkeyRegistered,
          hotkeyCollision: p.hotkeyCollision,
          hotkeyMessage: p.hotkeyMessage,
          modelRuntimeStatus: p.modelRuntimeStatus as ModelRuntimeStatus,
          modelEndpoint: p.modelEndpoint,
          engineVersion: p.engineVersion,
          installedModels: models,
        },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "desktopControl.status") {
    if (typeof p.enabled === "boolean" && typeof p.active === "boolean") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "desktopControl.status",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as DesktopControlStatusPayload,
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "notch.stateChanged") {
    if (
      typeof p.state === "string" &&
      VALID_NOTCH_STATES.has(p.state) &&
      typeof p.dpi === "number" &&
      typeof p.workAreaWidthDip === "number" &&
      typeof p.workAreaHeightDip === "number"
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "notch.stateChanged",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          state: p.state as NotchState,
          dpi: p.dpi,
          workAreaWidthDip: p.workAreaWidthDip,
          workAreaHeightDip: p.workAreaHeightDip,
        },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "hotkey.status") {
    if (
      isBoundedNonEmptyString(p.shortcut, 64) &&
      typeof p.registered === "boolean" &&
      typeof p.collisionDetected === "boolean" &&
      isBoundedString(p.message, 256)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "hotkey.status",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          shortcut: p.shortcut,
          registered: p.registered,
          collisionDetected: p.collisionDetected,
          message: p.message,
        },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "models.list") {
    const models = parseModelsArray(p.models);
    if (
      models &&
      typeof p.status === "string" &&
      VALID_MODEL_STATUSES.has(p.status) &&
      isBoundedString(p.endpoint, 128) &&
      isBoundedString(p.engineVersion, 64) &&
      isBoundedString(p.message, 512)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "models.list",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          status: p.status as ModelRuntimeStatus,
          endpoint: p.endpoint,
          engineVersion: p.engineVersion,
          message: p.message,
          models,
        },
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "chat.started") {
    if (isBoundedNonEmptyString(p.chatId, 64) && isBoundedNonEmptyString(p.model, 128)) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "chat.started",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { chatId: p.chatId, model: p.model },
      };
    }
    return null;
  }

  if (obj.kind === "event" && obj.type === "chat.delta") {
    if (
      isBoundedNonEmptyString(p.chatId, 64) &&
      isBoundedNonEmptyString(p.model, 128) &&
      typeof p.delta === "string"
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "event",
        type: "chat.delta",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { chatId: p.chatId, model: p.model, delta: p.delta },
      };
    }
    return null;
  }

  if (obj.kind === "event" && obj.type === "chat.completed") {
    if (
      isBoundedNonEmptyString(p.chatId, 64) &&
      isBoundedNonEmptyString(p.model, 128) &&
      typeof p.evalCount === "number" &&
      typeof p.durationMs === "number"
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "event",
        type: "chat.completed",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          chatId: p.chatId,
          model: p.model,
          evalCount: p.evalCount,
          durationMs: p.durationMs,
        },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "chat.cancelled") {
    if (isBoundedNonEmptyString(p.chatId, 64) && isBoundedString(p.reason, 256)) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "chat.cancelled",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { chatId: p.chatId, reason: p.reason },
      };
    }
    return null;
  }

  if (obj.kind === "event" && obj.type === "chat.error") {
    if (
      isBoundedNonEmptyString(p.chatId, 64) &&
      isBoundedNonEmptyString(p.code, 64) &&
      isBoundedString(p.message, 512)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "event",
        type: "chat.error",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { chatId: p.chatId, code: p.code, message: p.message },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "task.snapshot") {
    if (
      typeof p.activeTaskId === "string" &&
      typeof p.leaseEpoch === "number" &&
      typeof p.emergencyStopCount === "number" &&
      Array.isArray(p.tasks)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "task.snapshot",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          activeTaskId: p.activeTaskId,
          leaseEpoch: p.leaseEpoch,
          emergencyStopCount: p.emergencyStopCount,
          tasks: p.tasks as TaskRecordInfo[],
        },
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "obs.windows") {
    if (Array.isArray(p.windows)) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "obs.windows",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { windows: p.windows as DesktopWindowInfo[] },
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "obs.tree") {
    if (typeof p.ok === "boolean" && typeof p.hwnd === "string" && Array.isArray(p.nodes)) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "obs.tree",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as UiaTreeSnapshot & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "obs.highlighted") {
    if (typeof p.shown === "boolean") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "obs.highlighted",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { shown: p.shown },
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "obs.captured") {
    if (typeof p.ok === "boolean" && typeof p.hwnd === "string" && typeof p.pngBase64 === "string") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "obs.captured",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as WindowCaptureSnapshot & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "obs.ocrResult") {
    if (typeof p.ok === "boolean" && typeof p.hwnd === "string" && typeof p.fullText === "string" && Array.isArray(p.lines)) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "obs.ocrResult",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as OcrWindowSnapshot & Record<string, unknown>,
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "schedule.snapshot") {
    if (Array.isArray(p.jobs)) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "schedule.snapshot",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as { jobs: ScheduleJobInfo[] } & Record<string, unknown>,
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "setup.status") {
    if (isRecord(p.hardware) && Array.isArray(p.recommendations) && typeof p.firstRunCompleted === "boolean") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "setup.status",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as SetupStatusPayload & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "event" && obj.type === "models.pullProgress") {
    if (typeof p.model === "string" && typeof p.status === "string" && typeof p.done === "boolean") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "event",
        type: "models.pullProgress",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as ModelPullProgressPayload & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "models.actionResult") {
    if (typeof p.action === "string" && typeof p.ok === "boolean" && typeof p.message === "string") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "models.actionResult",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as ModelsActionResultPayload & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "memory.snapshot") {
    if (Array.isArray(p.items) && typeof p.totalCount === "number") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "memory.snapshot",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as MemorySnapshotPayload & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "memory.exported") {
    if (typeof p.json === "string" && typeof p.itemCount === "number") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "memory.exported",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as MemoryExportedPayload & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "diagnostics.exported") {
    if (typeof p.json === "string" && typeof p.scrubbed === "boolean") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "diagnostics.exported",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: p as unknown as DiagnosticsExportedPayload & Record<string, unknown>,
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "bridge.error") {
    if (
      typeof p.code === "string" &&
      VALID_ERROR_CODES.has(p.code) &&
      isBoundedNonEmptyString(p.message, 256)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "response",
        type: "bridge.error",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { code: p.code as BridgeErrorCode, message: p.message },
      };
    }
    return null;
  }

  if (obj.kind === "event" && obj.type === "host.ready") {
    if (
      isBoundedNonEmptyString(p.appVersion, 32) &&
      typeof p.selfTestMode === "boolean" &&
      isBoundedNonEmptyString(p.offlineVirtualHost, 64)
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "event",
        type: "host.ready",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          appVersion: p.appVersion,
          selfTestMode: p.selfTestMode,
          offlineVirtualHost: p.offlineVirtualHost,
        },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "voice.status") {
    if (
      typeof p.capturing === "boolean" &&
      typeof p.speaking === "boolean" &&
      typeof p.asrAvailable === "boolean" &&
      typeof p.ttsAvailable === "boolean" &&
      typeof p.inputLevel === "number" &&
      typeof p.detail === "string"
    ) {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "voice.status",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          capturing: p.capturing,
          speaking: p.speaking,
          asrAvailable: p.asrAvailable,
          ttsAvailable: p.ttsAvailable,
          workerRunning: typeof p.workerRunning === "boolean" ? p.workerRunning : undefined,
          cudaAvailable: typeof p.cudaAvailable === "boolean" ? p.cudaAvailable : undefined,
          muted: typeof p.muted === "boolean" ? p.muted : undefined,
          turnState: typeof p.turnState === "string" ? (p.turnState as VoiceTurnState) : undefined,
          mode: typeof p.mode === "string" ? (p.mode as VoiceMode) : undefined,
          activeModel: typeof p.activeModel === "string" ? p.activeModel : undefined,
          activeVoice: typeof p.activeVoice === "string" ? p.activeVoice : undefined,
          detectedLanguage: typeof p.detectedLanguage === "string" ? p.detectedLanguage : undefined,
          inputLevel: p.inputLevel,
          outputLevel: typeof p.outputLevel === "number" ? p.outputLevel : undefined,
          waveformBars: Array.isArray(p.waveformBars) ? (p.waveformBars as number[]) : undefined,
          firstAudioMs: typeof p.firstAudioMs === "number" ? p.firstAudioMs : undefined,
          asrLatencyMs: typeof p.asrLatencyMs === "number" ? p.asrLatencyMs : undefined,
          ttsRtf: typeof p.ttsRtf === "number" ? p.ttsRtf : undefined,
          underrunCount: typeof p.underrunCount === "number" ? p.underrunCount : undefined,
          detail: p.detail,
        },
      };
    }
    return null;
  }

  if ((obj.kind === "response" || obj.kind === "event") && obj.type === "voice.transcript") {
    if (typeof p.ok === "boolean" && typeof p.text === "string" && typeof p.error === "string") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: obj.kind,
        type: "voice.transcript",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: {
          ok: p.ok,
          text: p.text,
          language: typeof p.language === "string" ? p.language : undefined,
          latencyMs: typeof p.latencyMs === "number" ? p.latencyMs : undefined,
          error: p.error,
        },
      };
    }
    return null;
  }

  if (obj.kind === "response" && obj.type === "voice.config") {
    return {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "response",
      type: "voice.config",
      requestId: obj.requestId,
      correlationId: obj.correlationId,
      timestampUtc: obj.timestampUtc,
      payload: p as unknown as VoiceConfigPayload & Record<string, unknown>,
    };
  }

  if (obj.kind === "response" && obj.type === "voice.devices") {
    return {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "response",
      type: "voice.devices",
      requestId: obj.requestId,
      correlationId: obj.correlationId,
      timestampUtc: obj.timestampUtc,
      payload: p as unknown as { inputs: VoiceDeviceInfo[]; outputs: VoiceDeviceInfo[] },
    };
  }

  if (obj.kind === "response" && obj.type === "voice.models") {
    return {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "response",
      type: "voice.models",
      requestId: obj.requestId,
      correlationId: obj.correlationId,
      timestampUtc: obj.timestampUtc,
      payload: p as unknown as { hardware: VoiceHardwareCapabilities; models: VoiceModelInfo[] },
    };
  }

  if (obj.kind === "event" && obj.type === "voice.modelProgress") {
    if (typeof p.modelId === "string" && typeof p.percent === "number" && typeof p.stage === "string") {
      return {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "event",
        type: "voice.modelProgress",
        requestId: obj.requestId,
        correlationId: obj.correlationId,
        timestampUtc: obj.timestampUtc,
        payload: { modelId: p.modelId, percent: p.percent, stage: p.stage },
      };
    }
    return null;
  }

  return null;
}

interface ChromeWebViewApi {
  postMessage(message: unknown): void;
  addEventListener(type: "message", listener: (event: { data: unknown }) => void): void;
  removeEventListener(type: "message", listener: (event: { data: unknown }) => void): void;
}

declare global {
  interface Window {
    chrome?: {
      webview?: ChromeWebViewApi;
    };
  }
}

export function createBrowserWebViewTransport(): WebViewTransport | null {
  if (typeof window === "undefined" || !window.chrome?.webview) {
    return null;
  }
  const webview = window.chrome.webview;
  return {
    postMessage(message: unknown) {
      webview.postMessage(message);
    },
    addMessageListener(handler: (data: unknown) => void) {
      const wrapped = (event: { data: unknown }) => handler(event.data);
      webview.addEventListener("message", wrapped);
      return () => webview.removeEventListener("message", wrapped);
    },
  };
}

type ResponseMessage =
  | BridgePongResponse
  | AppStateResponse
  | NotchStateChangedMessage
  | HotkeyStatusMessage
  | ModelsListMessage
  | ChatStartedResponse
  | ChatCancelledMessage
  | TaskSnapshotMessage
  | ObsWindowsResponse
  | ObsTreeResponse
  | ObsHighlightedResponse
  | ObsCapturedResponse
  | ObsOcrResultResponse
  | ScheduleSnapshotResponse
  | SetupStatusMessage
  | DesktopControlStatusMessage
  | ModelsActionResultResponse
  | MemorySnapshotResponse
  | MemoryExportedResponse
  | DiagnosticsExportedResponse
  | VoiceStatusMessage
  | VoiceTranscriptResponse
  | VoiceConfigResponse
  | VoiceDevicesResponse
  | VoiceModelsResponse
  | BridgeErrorResponse;

interface PendingRequest {
  resolve: (msg: ResponseMessage) => void;
  reject: (err: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

export class KlyroBridgeClient {
  private readonly transport: WebViewTransport;
  private readonly pending = new Map<string, PendingRequest>();
  private readonly hostReadyListeners = new Set<(evt: HostReadyEvent) => void>();
  private readonly notchStateListeners = new Set<(evt: NotchStateChangedMessage) => void>();
  private readonly hotkeyStatusListeners = new Set<(evt: HotkeyStatusMessage) => void>();
  private readonly modelsListListeners = new Set<(evt: ModelsListMessage) => void>();
  private readonly chatDeltaListeners = new Set<(evt: ChatDeltaEvent) => void>();
  private readonly chatCompletedListeners = new Set<(evt: ChatCompletedEvent) => void>();
  private readonly chatCancelledListeners = new Set<(evt: ChatCancelledMessage) => void>();
  private readonly chatErrorListeners = new Set<(evt: ChatErrorEvent) => void>();
  private readonly taskSnapshotListeners = new Set<(evt: TaskSnapshotMessage) => void>();
  private readonly pullProgressListeners = new Set<(evt: ModelsPullProgressEvent) => void>();
  private readonly voiceStatusListeners = new Set<(evt: VoiceStatusMessage) => void>();
  private readonly voiceTranscriptListeners = new Set<(evt: VoiceTranscriptResponse) => void>();
  private readonly voiceModelProgressListeners = new Set<(evt: VoiceModelProgressEvent) => void>();
  private readonly desktopControlStatusListeners = new Set<(evt: DesktopControlStatusMessage) => void>();
  private readonly unsubscribe: () => void;

  constructor(transport: WebViewTransport) {
    this.transport = transport;
    this.unsubscribe = this.transport.addMessageListener((raw) => {
      const parsed = parseIncomingBridgeMessage(raw);
      if (!parsed) return;

      if (parsed.kind === "event") {
        if (parsed.type === "host.ready") {
          for (const l of this.hostReadyListeners) l(parsed);
        } else if (parsed.type === "notch.stateChanged") {
          for (const l of this.notchStateListeners) l(parsed);
        } else if (parsed.type === "hotkey.status") {
          for (const l of this.hotkeyStatusListeners) l(parsed);
        } else if (parsed.type === "models.list") {
          for (const l of this.modelsListListeners) l(parsed);
        } else if (parsed.type === "chat.delta") {
          for (const l of this.chatDeltaListeners) l(parsed);
        } else if (parsed.type === "chat.completed") {
          for (const l of this.chatCompletedListeners) l(parsed);
        } else if (parsed.type === "chat.cancelled") {
          for (const l of this.chatCancelledListeners) l(parsed);
        } else if (parsed.type === "models.pullProgress") {
          for (const l of this.pullProgressListeners) l(parsed);
        } else if (parsed.type === "chat.error") {
          for (const l of this.chatErrorListeners) l(parsed);
        } else if (parsed.type === "task.snapshot") {
          for (const l of this.taskSnapshotListeners) l(parsed);
        } else if (parsed.type === "voice.status") {
          for (const l of this.voiceStatusListeners) l(parsed);
        } else if (parsed.type === "voice.transcript") {
          for (const l of this.voiceTranscriptListeners) l(parsed);
        } else if (parsed.type === "voice.modelProgress") {
          for (const l of this.voiceModelProgressListeners) l(parsed);
        } else if (parsed.type === "desktopControl.status") {
          for (const l of this.desktopControlStatusListeners) l(parsed);
        }
        return;
      }

      if (parsed.kind === "response") {
        const entry = this.pending.get(parsed.requestId);
        if (entry) {
          clearTimeout(entry.timer);
          this.pending.delete(parsed.requestId);
          entry.resolve(parsed);
        }
      }
    });
  }

  public onHostReady(l: (evt: HostReadyEvent) => void): () => void {
    this.hostReadyListeners.add(l);
    return () => this.hostReadyListeners.delete(l);
  }

  public onNotchStateChanged(l: (evt: NotchStateChangedMessage) => void): () => void {
    this.notchStateListeners.add(l);
    return () => this.notchStateListeners.delete(l);
  }

  public onHotkeyStatus(l: (evt: HotkeyStatusMessage) => void): () => void {
    this.hotkeyStatusListeners.add(l);
    return () => this.hotkeyStatusListeners.delete(l);
  }

  public onModelsList(l: (evt: ModelsListMessage) => void): () => void {
    this.modelsListListeners.add(l);
    return () => this.modelsListListeners.delete(l);
  }

  public onChatDelta(l: (evt: ChatDeltaEvent) => void): () => void {
    this.chatDeltaListeners.add(l);
    return () => this.chatDeltaListeners.delete(l);
  }

  public onChatCompleted(l: (evt: ChatCompletedEvent) => void): () => void {
    this.chatCompletedListeners.add(l);
    return () => this.chatCompletedListeners.delete(l);
  }

  public onChatCancelled(l: (evt: ChatCancelledMessage) => void): () => void {
    this.chatCancelledListeners.add(l);
    return () => this.chatCancelledListeners.delete(l);
  }

  public onChatError(l: (evt: ChatErrorEvent) => void): () => void {
    this.chatErrorListeners.add(l);
    return () => this.chatErrorListeners.delete(l);
  }

  public onTaskSnapshot(l: (evt: TaskSnapshotMessage) => void): () => void {
    this.taskSnapshotListeners.add(l);
    return () => this.taskSnapshotListeners.delete(l);
  }

  public onVoiceStatus(l: (evt: VoiceStatusMessage) => void): () => void {
    this.voiceStatusListeners.add(l);
    return () => this.voiceStatusListeners.delete(l);
  }

  public onDesktopControlStatus(l: (evt: DesktopControlStatusMessage) => void): () => void {
    this.desktopControlStatusListeners.add(l);
    return () => this.desktopControlStatusListeners.delete(l);
  }

  public onVoiceTranscript(l: (evt: VoiceTranscriptResponse) => void): () => void {
    this.voiceTranscriptListeners.add(l);
    return () => this.voiceTranscriptListeners.delete(l);
  }

  public onVoiceModelProgress(l: (evt: VoiceModelProgressEvent) => void): () => void {
    this.voiceModelProgressListeners.add(l);
    return () => this.voiceModelProgressListeners.delete(l);
  }

  public async ping(nonce = generateOpaqueId("nonce"), timeoutMs = 5000): Promise<{
    response: BridgePongResponse;
    latencyMs: number;
    nonceMatched: boolean;
  }> {
    const req = createPingRequest(nonce);
    const started = performance.now();
    const reply = await this.sendRawAndAwait(req.requestId, req, timeoutMs);
    const latencyMs = Math.max(0, Math.round(performance.now() - started));
    if (reply.type === "bridge.error") {
      throw new Error(`Native bridge rejected ping (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "bridge.pong") {
      throw new Error(`Unexpected response type for ping: ${reply.type}`);
    }
    return { response: reply, latencyMs, nonceMatched: reply.payload.nonce === nonce };
  }

  public async getAppState(timeoutMs = 5000): Promise<AppStateResponse> {
    const requestId = generateOpaqueId("req");
    const req: AppGetStateRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "app.getState",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`app.getState failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "app.state") {
      throw new Error(`Unexpected response type for app.getState: ${reply.type}`);
    }
    return reply;
  }

  public async setNotchState(
    state: NotchState,
    expandedHeightDip?: number,
    timeoutMs = 5000,
  ): Promise<NotchStateChangedMessage> {
    const requestId = generateOpaqueId("req");
    const payload: { state: NotchState; expandedHeightDip?: number } =
      expandedHeightDip !== undefined ? { state, expandedHeightDip } : { state };
    const req: NotchSetStateRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "notch.setState",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload,
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`notch.setState failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "notch.stateChanged") {
      throw new Error(`Unexpected response type for notch.setState: ${reply.type}`);
    }
    return reply;
  }

  public async setAnchorMode(anchorMode: AnchorMode, timeoutMs = 5000): Promise<NotchStateChangedMessage> {
    const requestId = generateOpaqueId("req");
    const req: NotchSetAnchorModeRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "notch.setAnchorMode",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { anchorMode },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`notch.setAnchorMode failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "notch.stateChanged") {
      throw new Error(`Unexpected response type for notch.setAnchorMode: ${reply.type}`);
    }
    return reply;
  }

  public async setScreenContext(enabled: boolean, timeoutMs = 5000): Promise<AppStateResponse> {
    const requestId = generateOpaqueId("req");
    const req: ChatSetScreenContextRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "chat.setScreenContext",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { enabled },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`chat.setScreenContext failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "app.state") {
      throw new Error(`Unexpected response type for chat.setScreenContext: ${reply.type}`);
    }
    return reply;
  }

  public async setDesktopControl(enabled: boolean, timeoutMs = 5000): Promise<DesktopControlStatusMessage> {
    const requestId = generateOpaqueId("req");
    const req: ChatSetDesktopControlRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "chat.setDesktopControl",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { enabled },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`chat.setDesktopControl failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "desktopControl.status") {
      throw new Error(`Unexpected response type for chat.setDesktopControl: ${reply.type}`);
    }
    return reply;
  }

  public async stopDesktopControl(reason = "Stopped by user.", timeoutMs = 5000): Promise<DesktopControlStatusMessage> {
    const requestId = generateOpaqueId("req");
    const req: DesktopControlStopRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "desktopControl.stop",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { reason },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`desktopControl.stop failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "desktopControl.status") {
      throw new Error(`Unexpected response type for desktopControl.stop: ${reply.type}`);
    }
    return reply;
  }

  public async startVoiceCapture(timeoutMs = 5000): Promise<VoiceStatusMessage> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.startCapture",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") {
      throw new Error(`voice.startCapture failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "voice.status") {
      throw new Error(`Unexpected response type for voice.startCapture: ${reply.type}`);
    }
    return reply;
  }

  public async stopVoiceCapture(timeoutMs = 25000): Promise<VoiceTranscriptResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.stopCapture",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") {
      throw new Error(`voice.stopCapture failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "voice.transcript") {
      throw new Error(`Unexpected response type for voice.stopCapture: ${reply.type}`);
    }
    return reply;
  }

  public async speakText(text: string, timeoutMs = 5000): Promise<VoiceStatusMessage> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.speak",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: { text: text.slice(0, 8000) },
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") {
      throw new Error(`voice.speak failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "voice.status") {
      throw new Error(`Unexpected response type for voice.speak: ${reply.type}`);
    }
    return reply;
  }

  public async stopSpeaking(timeoutMs = 5000): Promise<VoiceStatusMessage> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.stopSpeak",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") {
      throw new Error(`voice.stopSpeak failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "voice.status") {
      throw new Error(`Unexpected response type for voice.stopSpeak: ${reply.type}`);
    }
    return reply;
  }

  public async getVoiceConfig(timeoutMs = 5000): Promise<VoiceConfigResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.getConfig",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.config") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async configureVoice(config: Partial<VoiceConfigPayload>, timeoutMs = 5000): Promise<VoiceConfigResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.configure",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: config,
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.config") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async listVoiceDevices(timeoutMs = 5000): Promise<VoiceDevicesResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.listDevices",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.devices") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async listVoiceModels(timeoutMs = 10000): Promise<VoiceModelsResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.listModels",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.models") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async downloadVoiceModel(modelId: string, timeoutMs = 300000): Promise<VoiceModelsResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.downloadModel",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: { modelId },
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.models") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async deleteVoiceModel(modelId: string, timeoutMs = 10000): Promise<VoiceModelsResponse> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.deleteModel",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: { modelId },
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.models") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async previewVoice(sampleText = "", timeoutMs = 5000): Promise<VoiceStatusMessage> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.preview",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: sampleText ? { sampleText } : {},
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.status") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async setVoiceMuted(muted: boolean, timeoutMs = 5000): Promise<VoiceStatusMessage> {
    const requestId = generateOpaqueId("req");
    const reply = await this.sendRawAndAwait(
      requestId,
      {
        schemaVersion: PROTOCOL_SCHEMA_VERSION,
        kind: "request",
        type: "voice.setMuted",
        requestId,
        correlationId: requestId,
        timestampUtc: new Date().toISOString(),
        payload: { muted },
      },
      timeoutMs,
    );
    if (reply.type === "bridge.error") throw new Error(reply.payload.message);
    if (reply.type !== "voice.status") throw new Error(`Unexpected response: ${reply.type}`);
    return reply;
  }

  public async setHotkey(
    modifiers: HotkeyModifier[],
    key: string,
    timeoutMs = 5000,
  ): Promise<HotkeyStatusMessage> {
    const requestId = generateOpaqueId("req");
    const req: HotkeySetRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "hotkey.set",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { modifiers, key },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`hotkey.set failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "hotkey.status") {
      throw new Error(`Unexpected response type for hotkey.set: ${reply.type}`);
    }
    return reply;
  }

  public async refreshModels(timeoutMs = 10000): Promise<ModelsListMessage> {
    const requestId = generateOpaqueId("req");
    const req: ModelsRefreshRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "models.refresh",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`models.refresh failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "models.list") {
      throw new Error(`Unexpected response type for models.refresh: ${reply.type}`);
    }
    return reply;
  }

  public async sendChat(
    chatId: string,
    model: string,
    effort: ReasoningEffort,
    messages: ChatTurnMessage[],
    timeoutMs = 5000,
  ): Promise<ChatStartedResponse> {
    const requestId = generateOpaqueId("req");
    const req: ChatSendRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "chat.send",
      requestId,
      correlationId: chatId,
      timestampUtc: new Date().toISOString(),
      payload: { chatId, model, effort, messages },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`chat.send failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "chat.started") {
      throw new Error(`Unexpected response type for chat.send: ${reply.type}`);
    }
    return reply;
  }

  public async cancelChat(chatId: string, timeoutMs = 5000): Promise<ChatCancelledMessage> {
    const requestId = generateOpaqueId("req");
    const req: ChatCancelRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "chat.cancel",
      requestId,
      correlationId: chatId,
      timestampUtc: new Date().toISOString(),
      payload: { chatId },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`chat.cancel failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "chat.cancelled") {
      throw new Error(`Unexpected response type for chat.cancel: ${reply.type}`);
    }
    return reply;
  }

  public async listTasks(timeoutMs = 5000): Promise<TaskSnapshotMessage> {
    const requestId = generateOpaqueId("req");
    const req: TaskListRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "task.list",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`task.list failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "task.snapshot") {
      throw new Error(`Unexpected response type for task.list: ${reply.type}`);
    }
    return reply;
  }

  public async submitTask(
    prompt: string,
    includeSensitiveStep: boolean,
    timeoutMs = 5000,
  ): Promise<TaskSnapshotMessage> {
    const requestId = generateOpaqueId("req");
    const req: TaskSubmitRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "task.submit",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { prompt, includeSensitiveStep },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`task.submit failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "task.snapshot") {
      throw new Error(`Unexpected response type for task.submit: ${reply.type}`);
    }
    return reply;
  }

  public async approveTaskAction(
    taskId: string,
    actionId: string,
    previewDigest: string,
    decision: ApprovalDecision,
    timeoutMs = 5000,
  ): Promise<TaskSnapshotMessage> {
    const requestId = generateOpaqueId("req");
    const req: TaskApproveRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "task.approve",
      requestId,
      correlationId: taskId,
      timestampUtc: new Date().toISOString(),
      payload: { taskId, actionId, previewDigest, decision },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`task.approve failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "task.snapshot") {
      throw new Error(`Unexpected response type for task.approve: ${reply.type}`);
    }
    return reply;
  }

  public async cancelTask(taskId: string, reason: string, timeoutMs = 5000): Promise<TaskSnapshotMessage> {
    const requestId = generateOpaqueId("req");
    const req: TaskCancelRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "task.cancel",
      requestId,
      correlationId: taskId,
      timestampUtc: new Date().toISOString(),
      payload: { taskId, reason },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`task.cancel failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "task.snapshot") {
      throw new Error(`Unexpected response type for task.cancel: ${reply.type}`);
    }
    return reply;
  }

  public async emergencyStop(reason: string, timeoutMs = 5000): Promise<TaskSnapshotMessage> {
    const requestId = generateOpaqueId("req");
    const req: TaskEmergencyStopRequest = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "task.emergencyStop",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { reason },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`task.emergencyStop failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "task.snapshot") {
      throw new Error(`Unexpected response type for task.emergencyStop: ${reply.type}`);
    }
    return reply;
  }

  public async listWindows(timeoutMs = 5000): Promise<ObsWindowsResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "obs.listWindows" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`obs.listWindows failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "obs.windows") {
      throw new Error(`Unexpected response type for obs.listWindows: ${reply.type}`);
    }
    return reply;
  }

  public async inspectWindow(hwnd: string, timeoutMs = 6000): Promise<ObsTreeResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "obs.inspectWindow" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { hwnd },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`obs.inspectWindow failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "obs.tree") {
      throw new Error(`Unexpected response type for obs.inspectWindow: ${reply.type}`);
    }
    return reply;
  }

  public async highlightRect(
    x: number,
    y: number,
    width: number,
    height: number,
    label: string,
    timeoutMs = 3000,
  ): Promise<ObsHighlightedResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "obs.highlightRect" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { x, y, width, height, label: label.slice(0, 96) },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`obs.highlightRect failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "obs.highlighted") {
      throw new Error(`Unexpected response type for obs.highlightRect: ${reply.type}`);
    }
    return reply;
  }

  public async captureWindow(hwnd: string, timeoutMs = 8000): Promise<ObsCapturedResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "obs.captureWindow" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { hwnd },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`obs.captureWindow failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "obs.captured") {
      throw new Error(`Unexpected response type for obs.captureWindow: ${reply.type}`);
    }
    return reply;
  }

  public onModelPullProgress(listener: (evt: ModelsPullProgressEvent) => void): () => void {
    this.pullProgressListeners.add(listener);
    return () => this.pullProgressListeners.delete(listener);
  }

  public async getSetupStatus(timeoutMs = 8000): Promise<SetupStatusMessage> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "setup.getStatus" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`setup.getStatus failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "setup.status") {
      throw new Error(`Unexpected response type for setup.getStatus: ${reply.type}`);
    }
    return reply;
  }

  public async completeSetup(timeoutMs = 6000): Promise<SetupStatusMessage> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "setup.complete" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`setup.complete failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "setup.status") {
      throw new Error(`Unexpected response type for setup.complete: ${reply.type}`);
    }
    return reply;
  }

  public async pullModel(model: string, consentConfirmed: boolean, timeoutMs = 8000): Promise<ModelsActionResultResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "models.pull" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { model, consentConfirmed },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`models.pull failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "models.actionResult") {
      throw new Error(`Unexpected response type for models.pull: ${reply.type}`);
    }
    return reply;
  }

  public async cancelModelPull(model: string, timeoutMs = 4000): Promise<ModelsActionResultResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "models.pullCancel" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { model },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`models.pullCancel failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "models.actionResult") {
      throw new Error(`Unexpected response type for models.pullCancel: ${reply.type}`);
    }
    return reply;
  }

  public async deleteModel(model: string, consentConfirmed: boolean, timeoutMs = 10000): Promise<ModelsActionResultResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "models.delete" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { model, consentConfirmed },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`models.delete failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "models.actionResult") {
      throw new Error(`Unexpected response type for models.delete: ${reply.type}`);
    }
    return reply;
  }

  public async startOllamaService(consentConfirmed: boolean, timeoutMs = 8000): Promise<ModelsActionResultResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "models.startService" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { consentConfirmed },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`models.startService failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "models.actionResult") {
      throw new Error(`Unexpected response type for models.startService: ${reply.type}`);
    }
    return reply;
  }

  public async listMemories(query = "", timeoutMs = 5000): Promise<MemorySnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "memory.list" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: query ? { query } : {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`memory.list failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "memory.snapshot") {
      throw new Error(`Unexpected response type for memory.list: ${reply.type}`);
    }
    return reply;
  }

  public async upsertMemory(
    item: { id?: string; category: string; title: string; content: string },
    timeoutMs = 5000,
  ): Promise<MemorySnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "memory.upsert" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: item.id
        ? { id: item.id, category: item.category, title: item.title, content: item.content }
        : { category: item.category, title: item.title, content: item.content },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`memory.upsert failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "memory.snapshot") {
      throw new Error(`Unexpected response type for memory.upsert: ${reply.type}`);
    }
    return reply;
  }

  public async deleteMemory(id: string, timeoutMs = 5000): Promise<MemorySnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "memory.delete" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { id },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`memory.delete failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "memory.snapshot") {
      throw new Error(`Unexpected response type for memory.delete: ${reply.type}`);
    }
    return reply;
  }

  public async wipeMemories(confirmWipe: boolean, timeoutMs = 5000): Promise<MemorySnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "memory.wipe" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { confirmWipe },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`memory.wipe failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "memory.snapshot") {
      throw new Error(`Unexpected response type for memory.wipe: ${reply.type}`);
    }
    return reply;
  }

  public async exportMemories(timeoutMs = 5000): Promise<MemoryExportedResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "memory.export" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`memory.export failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "memory.exported") {
      throw new Error(`Unexpected response type for memory.export: ${reply.type}`);
    }
    return reply;
  }

  public async exportScrubbedDiagnostics(timeoutMs = 5000): Promise<DiagnosticsExportedResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "diagnostics.export" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`diagnostics.export failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "diagnostics.exported") {
      throw new Error(`Unexpected response type for diagnostics.export: ${reply.type}`);
    }
    return reply;
  }

  public async ocrWindow(hwnd: string, timeoutMs = 8000): Promise<ObsOcrResultResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "obs.ocrWindow" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { hwnd },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`obs.ocrWindow failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "obs.ocrResult") {
      throw new Error(`Unexpected response type for obs.ocrWindow: ${reply.type}`);
    }
    return reply;
  }

  public async listSchedules(timeoutMs = 5000): Promise<ScheduleSnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "schedule.list" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`schedule.list failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "schedule.snapshot") {
      throw new Error(`Unexpected response type for schedule.list: ${reply.type}`);
    }
    return reply;
  }

  public async upsertSchedule(
    job: {
      id?: string;
      title: string;
      prompt: string;
      intervalMinutes: number;
      enabled?: boolean;
      requireApprovalOnSensitive?: boolean;
    },
    timeoutMs = 5000,
  ): Promise<ScheduleSnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "schedule.upsert" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: job,
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`schedule.upsert failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "schedule.snapshot") {
      throw new Error(`Unexpected response type for schedule.upsert: ${reply.type}`);
    }
    return reply;
  }

  public async toggleSchedule(id: string, enabled: boolean, timeoutMs = 5000): Promise<ScheduleSnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "schedule.toggle" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { id, enabled },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`schedule.toggle failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "schedule.snapshot") {
      throw new Error(`Unexpected response type for schedule.toggle: ${reply.type}`);
    }
    return reply;
  }

  public async deleteSchedule(id: string, timeoutMs = 5000): Promise<ScheduleSnapshotResponse> {
    const requestId = generateOpaqueId("req");
    const req = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request" as const,
      type: "schedule.delete" as const,
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: { id },
    };
    const reply = await this.sendRawAndAwait(requestId, req, timeoutMs);
    if (reply.type === "bridge.error") {
      throw new Error(`schedule.delete failed (${reply.payload.code}): ${reply.payload.message}`);
    }
    if (reply.type !== "schedule.snapshot") {
      throw new Error(`Unexpected response type for schedule.delete: ${reply.type}`);
    }
    return reply;
  }

  public async probeDisallowedMessage(timeoutMs = 5000): Promise<BridgeErrorResponse> {
    const requestId = generateOpaqueId("probe");
    const disallowedEnvelope = {
      schemaVersion: PROTOCOL_SCHEMA_VERSION,
      kind: "request",
      type: "unauthorized.probe",
      requestId,
      correlationId: requestId,
      timestampUtc: new Date().toISOString(),
      payload: {},
    };
    const reply = await this.sendRawAndAwait(requestId, disallowedEnvelope, timeoutMs);
    if (reply.type !== "bridge.error") {
      throw new Error("Expected native bridge to reject unknown message type with bridge.error.");
    }
    return reply;
  }

  public reportSelfTest(passed: boolean, nonceMatched: boolean, detail: string, correlationId: string): void {
    const evt = createSelfTestReport(passed, nonceMatched, detail, correlationId);
    this.transport.postMessage(evt);
  }

  public dispose(): void {
    this.unsubscribe();
    for (const [, entry] of this.pending) {
      clearTimeout(entry.timer);
      entry.reject(new Error("Bridge client disposed."));
    }
    this.pending.clear();
    this.hostReadyListeners.clear();
    this.notchStateListeners.clear();
    this.hotkeyStatusListeners.clear();
    this.modelsListListeners.clear();
    this.chatDeltaListeners.clear();
    this.chatCompletedListeners.clear();
    this.chatCancelledListeners.clear();
    this.chatErrorListeners.clear();
    this.taskSnapshotListeners.clear();
    this.pullProgressListeners.clear();
  }

  private sendRawAndAwait(
    requestId: string,
    frame: unknown,
    timeoutMs: number,
  ): Promise<ResponseMessage> {
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.pending.delete(requestId);
        reject(new Error(`Bridge request ${requestId} timed out after ${timeoutMs}ms.`));
      }, timeoutMs);

      this.pending.set(requestId, { resolve, reject, timer });
      this.transport.postMessage(frame);
    });
  }
}
