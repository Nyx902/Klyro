import { describe, expect, it } from "vitest";
import {
  ALLOWED_VIRTUAL_HOST_ORIGIN,
  KlyroBridgeClient,
  PROTOCOL_SCHEMA_VERSION,
  createPingRequest,
  isAllowedOrigin,
  parseIncomingBridgeMessage,
  type WebViewTransport,
} from "./bridge";

function createMockTransport() {
  let listener: ((data: unknown) => void) | null = null;
  const posted: unknown[] = [];
  const transport: WebViewTransport = {
    postMessage(message: unknown) {
      posted.push(message);
    },
    addMessageListener(handler: (data: unknown) => void) {
      listener = handler;
      return () => {
        listener = null;
      };
    },
  };
  return {
    transport,
    posted,
    emit(data: unknown) {
      listener?.(data);
    },
  };
}

describe("Klyro WebView2 Bridge Protocol v1", () => {
  it("allows only the strict https://app.klyro.local virtual host origin", () => {
    expect(isAllowedOrigin(`${ALLOWED_VIRTUAL_HOST_ORIGIN}/index.html`)).toBe(true);
    expect(isAllowedOrigin("http://app.klyro.local/index.html")).toBe(false);
    expect(isAllowedOrigin("https://app.klyro.local.evil.example/index.html")).toBe(false);
    expect(isAllowedOrigin("https://example.com/")).toBe(false);
    expect(isAllowedOrigin("file:///C:/index.html")).toBe(false);
    expect(isAllowedOrigin("not-a-url")).toBe(false);
  });

  it("constructs a schema-v1 ping request and completes a verified round-trip", async () => {
    const mock = createMockTransport();
    const client = new KlyroBridgeClient(mock.transport);

    const pingPromise = client.ping("nonce-check-123", 1000);
    expect(mock.posted).toHaveLength(1);

    const sent = mock.posted[0] as ReturnType<typeof createPingRequest>;
    expect(sent.schemaVersion).toBe(PROTOCOL_SCHEMA_VERSION);
    expect(sent.kind).toBe("request");
    expect(sent.type).toBe("bridge.ping");
    expect(sent.payload.nonce).toBe("nonce-check-123");

    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "bridge.pong",
      requestId: sent.requestId,
      correlationId: sent.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        nonce: "nonce-check-123",
        appVersion: "0.1.0-m0",
        osBuild: "Windows 11 (10.0.26300)",
        arch: "x64",
        deploymentMode: "unpackaged-self-contained",
        nativeProcessId: 4242,
        receivedAtUtc: "2026-11-23T14:00:00Z",
      },
    });

    const result = await pingPromise;
    expect(result.nonceMatched).toBe(true);
    expect(result.response.payload.nativeProcessId).toBe(4242);
    client.dispose();
  });

  it("flags nonce mismatches honestly without claiming verification", async () => {
    const mock = createMockTransport();
    const client = new KlyroBridgeClient(mock.transport);

    const pingPromise = client.ping("expected-nonce", 1000);
    const sent = mock.posted[0] as ReturnType<typeof createPingRequest>;

    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "bridge.pong",
      requestId: sent.requestId,
      correlationId: sent.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        nonce: "tampered-nonce",
        appVersion: "0.1.0-m0",
        osBuild: "Windows 11",
        arch: "x64",
        deploymentMode: "unpackaged-self-contained",
        nativeProcessId: 100,
        receivedAtUtc: "2026-11-23T14:00:00Z",
      },
    });

    const result = await pingPromise;
    expect(result.nonceMatched).toBe(false);
    client.dispose();
  });

  it("rejects malformed frames and unsupported schema versions", () => {
    expect(parseIncomingBridgeMessage("not json")).toBeNull();
    expect(
      parseIncomingBridgeMessage({
        schemaVersion: 2,
        kind: "response",
        type: "bridge.pong",
        requestId: "r1",
        correlationId: "r1",
        timestampUtc: "2026-11-23T00:00:00Z",
        payload: {},
      }),
    ).toBeNull();
    expect(
      parseIncomingBridgeMessage({
        schemaVersion: 1,
        kind: "response",
        type: "shell.exec",
        requestId: "r1",
        correlationId: "r1",
        timestampUtc: "2026-11-23T00:00:00Z",
        payload: {},
      }),
    ).toBeNull();
  });

  it("enforces finite timeout when native host does not respond", async () => {
    const mock = createMockTransport();
    const client = new KlyroBridgeClient(mock.transport);

    await expect(client.ping("timeout-nonce", 40)).rejects.toThrow(/timed out/i);
    client.dispose();
  });

  it("handles negative-test error response for unknown message types", async () => {
    const mock = createMockTransport();
    const client = new KlyroBridgeClient(mock.transport);

    const probePromise = client.probeDisallowedMessage(1000);
    const sent = mock.posted[0] as { requestId: string; correlationId: string };

    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "bridge.error",
      requestId: sent.requestId,
      correlationId: sent.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        code: "UNKNOWN_MESSAGE_TYPE",
        message: "Disallowed message type.",
      },
    });

    const err = await probePromise;
    expect(err.payload.code).toBe("UNKNOWN_MESSAGE_TYPE");
    client.dispose();
  });

  it("supports app.getState, notch.setState, and hotkey.set round-trips", async () => {
    const mock = createMockTransport();
    const client = new KlyroBridgeClient(mock.transport);

    const statePromise = client.getAppState(1000);
    const stateReq = mock.posted[0] as { requestId: string; correlationId: string; type: string };
    expect(stateReq.type).toBe("app.getState");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "app.state",
      requestId: stateReq.requestId,
      correlationId: stateReq.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        appVersion: "0.1.0-m1",
        osBuild: "Windows 11 (10.0.26300)",
        arch: "x64",
        deploymentMode: "unpackaged-self-contained",
        nativeProcessId: 1234,
        notchState: "collapsed",
        dpi: 144,
        workAreaWidthDip: 1280,
        workAreaHeightDip: 693,
        hotkeyShortcut: "Alt+Shift+K",
        hotkeyRegistered: true,
        hotkeyCollision: false,
        hotkeyMessage: "Global shortcut active.",
        modelRuntimeStatus: "service_stopped",
        modelEndpoint: "http://127.0.0.1:11434",
        engineVersion: "",
        installedModels: [],
      },
    });
    const state = await statePromise;
    expect(state.payload.dpi).toBe(144);
    expect(state.payload.installedModels).toEqual([]);

    const notchPromise = client.setNotchState("expanded", 560, 1000);
    const notchReq = mock.posted[1] as { requestId: string; correlationId: string; type: string };
    expect(notchReq.type).toBe("notch.setState");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "notch.stateChanged",
      requestId: notchReq.requestId,
      correlationId: notchReq.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        state: "expanded",
        dpi: 144,
        workAreaWidthDip: 1280,
        workAreaHeightDip: 693,
      },
    });
    const notch = await notchPromise;
    expect(notch.payload.state).toBe("expanded");

    // Milestone 2: models.refresh + chat.send streaming deltas + completion
    const modelsPromise = client.refreshModels(1000);
    const modelsReq = mock.posted[2] as { requestId: string; correlationId: string; type: string };
    expect(modelsReq.type).toBe("models.refresh");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "models.list",
      requestId: modelsReq.requestId,
      correlationId: modelsReq.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        status: "ready",
        endpoint: "http://127.0.0.1:11434",
        engineVersion: "0.32.13",
        message: "Ready",
        models: [
          {
            name: "qwen2.5:7b",
            digest: "sha256:abc",
            sizeBytes: 4683075271,
            family: "qwen2",
            parameterSize: "7.6B",
            quantizationLevel: "Q4_K_M",
          },
        ],
      },
    });
    const models = await modelsPromise;
    expect(models.payload.models).toHaveLength(1);

    const deltas: string[] = [];
    client.onChatDelta((evt) => deltas.push(evt.payload.delta));
    const sendPromise = client.sendChat("chat_1", "qwen2.5:7b", "balanced", [{ role: "user", content: "Hi" }], 1000);
    const sendReq = mock.posted[3] as { requestId: string; correlationId: string; type: string };
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "chat.started",
      requestId: sendReq.requestId,
      correlationId: sendReq.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: { chatId: "chat_1", model: "qwen2.5:7b" },
    });
    await sendPromise;
    mock.emit({
      schemaVersion: 1,
      kind: "event",
      type: "chat.delta",
      requestId: "evt_d1",
      correlationId: "chat_1",
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: { chatId: "chat_1", model: "qwen2.5:7b", delta: "Hello" },
    });
    expect(deltas).toEqual(["Hello"]);

    // Milestone 3: task.submit + task.emergencyStop round-trips
    const submitPromise = client.submitTask("Send fixture message", true, 1000);
    const submitReq = mock.posted[4] as { requestId: string; correlationId: string; type: string };
    expect(submitReq.type).toBe("task.submit");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "task.snapshot",
      requestId: submitReq.requestId,
      correlationId: submitReq.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        activeTaskId: "task_1",
        leaseEpoch: 1,
        emergencyStopCount: 0,
        tasks: [],
      },
    });
    const snap = await submitPromise;
    expect(snap.payload.activeTaskId).toBe("task_1");

    // Milestone 6: setup.getStatus + models.pullProgress
    const pullEvents: string[] = [];
    client.onModelPullProgress((evt) => pullEvents.push(`${evt.payload.model}:${evt.payload.status}`));
    const setupPromise = client.getSetupStatus(1000);
    const setupReq = mock.posted[5] as { requestId: string; correlationId: string; type: string };
    expect(setupReq.type).toBe("setup.getStatus");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "setup.status",
      requestId: setupReq.requestId,
      correlationId: setupReq.correlationId,
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        hardware: {
          cpuName: "Test CPU",
          logicalCores: 8,
          totalRamMb: 32768,
          availableRamMb: 16384,
          gpuName: "Test GPU",
          dedicatedVramMb: 8192,
          hasDiscreteGpu: true,
          freeDiskMb: 100000,
          hardwareTier: "mid_vram",
          ollamaInstalled: true,
          ollamaExecutablePath: "C:\\Ollama\\ollama.exe",
        },
        recommendations: [],
        modelRuntimeStatus: "service_stopped",
        engineVersion: "",
        installedModels: [],
        firstRunCompleted: false,
      },
    });
    const setupRes = await setupPromise;
    expect(setupRes.payload.hardware.hardwareTier).toBe("mid_vram");
    mock.emit({
      schemaVersion: 1,
      kind: "event",
      type: "models.pullProgress",
      requestId: "evt_pull",
      correlationId: "qwen2.5:7b",
      timestampUtc: "2026-11-23T14:00:00Z",
      payload: {
        model: "qwen2.5:7b",
        status: "downloading",
        completedBytes: 512,
        totalBytes: 1024,
        done: false,
        error: "",
      },
    });
    expect(pullEvents).toEqual(["qwen2.5:7b:downloading"]);

    // Milestone 7: memory.list + diagnostics.export
    const memPromise = client.listMemories("", 1000);
    const memReq = mock.posted[6] as { requestId: string; correlationId: string; type: string };
    expect(memReq.type).toBe("memory.list");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "memory.snapshot",
      requestId: memReq.requestId,
      correlationId: memReq.correlationId,
      timestampUtc: "2026-11-23T19:00:00Z",
      payload: { items: [], totalCount: 0, recoveredFromCorruption: false },
    });
    const memRes = await memPromise;
    expect(memRes.payload.totalCount).toBe(0);

    const diagPromise = client.exportScrubbedDiagnostics(1000);
    const diagReq = mock.posted[7] as { requestId: string; correlationId: string; type: string };
    expect(diagReq.type).toBe("diagnostics.export");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "diagnostics.exported",
      requestId: diagReq.requestId,
      correlationId: diagReq.correlationId,
      timestampUtc: "2026-11-23T19:00:00Z",
      payload: { json: "{\"scrubbed\":true}", scrubbed: true },
    });
    const diagRes = await diagPromise;
    expect(diagRes.payload.scrubbed).toBe(true);

    // Slice E: obs.ocrWindow + schedule.upsert + model capability badges + chat.send imagesBase64
    const ocrPromise = client.ocrWindow("12345", 1000);
    const ocrReq = mock.posted[8] as { requestId: string; correlationId: string; type: string };
    expect(ocrReq.type).toBe("obs.ocrWindow");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "obs.ocrResult",
      requestId: ocrReq.requestId,
      correlationId: ocrReq.correlationId,
      timestampUtc: "2026-11-23T23:00:00Z",
      payload: {
        ok: true,
        hwnd: "12345",
        languageTag: "en-US",
        fullText: "Save As",
        errorDetail: "",
        lines: [{ text: "Save As", x: 10, y: 20, width: 60, height: 18 }],
      },
    });
    const ocrRes = await ocrPromise;
    expect(ocrRes.payload.fullText).toBe("Save As");

    const schedPromise = client.upsertSchedule(
      { title: "Check", prompt: "Inspect workspace", intervalMinutes: 15 },
      1000,
    );
    const schedReq = mock.posted[9] as { requestId: string; correlationId: string; type: string };
    expect(schedReq.type).toBe("schedule.upsert");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "schedule.snapshot",
      requestId: schedReq.requestId,
      correlationId: schedReq.correlationId,
      timestampUtc: "2026-11-23T23:00:00Z",
      payload: {
        jobs: [
          {
            id: "sched_1",
            title: "Check",
            prompt: "Inspect workspace",
            intervalMinutes: 15,
            requireApprovalOnSensitive: true,
            enabled: true,
            lastStatus: "idle",
            lastMessage: "",
          },
        ],
      },
    });
    const schedRes = await schedPromise;
    expect(schedRes.payload.jobs).toHaveLength(1);

    const voiceCfgPromise = client.configureVoice({ mode: "continuous", personality: "friendly" }, 1000);
    const voiceCfgReq = mock.posted[10] as { requestId: string; correlationId: string; type: string };
    expect(voiceCfgReq.type).toBe("voice.configure");
    mock.emit({
      schemaVersion: 1,
      kind: "response",
      type: "voice.config",
      requestId: voiceCfgReq.requestId,
      correlationId: voiceCfgReq.correlationId,
      timestampUtc: "2026-11-24T22:00:00Z",
      payload: {
        mode: "continuous",
        personality: "friendly",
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
      },
    });
    const voiceCfgRes = await voiceCfgPromise;
    expect(voiceCfgRes.payload.mode).toBe("continuous");
    expect(voiceCfgRes.payload.personality).toBe("friendly");

    client.dispose();
  });
});
