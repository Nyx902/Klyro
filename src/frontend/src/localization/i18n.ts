export type Locale = "en-US" | "he-IL";

export interface TranslationCatalog {
  common: {
    appName: string;
    close: string;
    cancel: string;
    stop: string;
    hide: string;
    expand: string;
    collapse: string;
    settings: string;
    offlineLocal: string;
    previewMode: string;
    languageLabel: string;
    english: string;
    hebrew: string;
  };
  notch: {
    readyLabel: string;
    workingLabel: string;
    expandAria: string;
    collapseAria: string;
    hideAria: string;
    standaloneHint: string;
    states: {
      idle: string;
      hover: string;
      compose: string;
      thinking: string;
      planning: string;
      executing: string;
      waiting_for_approval: string;
      success: string;
      error: string;
    };
  };
  input: {
    placeholder: string;
    send: string;
    attachImage: string;
    removeAttachment: string;
    voiceUnavailableTitle: string;
    voiceUnavailableShort: string;
    modelPickerLabel: string;
    noModelsInstalled: string;
    noModelsHint: string;
    effortLabel: string;
    effortLow: string;
    effortBalanced: string;
    effortHigh: string;
    effortPendingHint: string;
    dropImagesHint: string;
    enterHint: string;
  };
  thinking: {
    thinkingLabel: string;
    planLabel: string;
    expandSummaryAria: string;
    collapseSummaryAria: string;
  };
  timeline: {
    heading: string;
    fixtureBadge: string;
    emptyState: string;
    targetApp: string;
    attempted: string;
    verified: string;
    pending: string;
    cancelled: string;
    technicalDetails: string;
    stages: {
      queued: string;
      preparing: string;
      observing: string;
      planning: string;
      executing: string;
      verifying: string;
      completed: string;
      cancelled: string;
    };
  };
  attachments: {
    previewTitle: string;
    openPreviewAria: string;
    closePreviewAria: string;
  };
  settings: {
    title: string;
    hotkeySection: string;
    applyHotkey: string;
    hotkeyActive: string;
    hotkeyCollision: string;
    displaySection: string;
    dpiLabel: string;
    workAreaLabel: string;
    motionLabel: string;
    motionReduced: string;
    motionStandard: string;
    privacySection: string;
    privacySummary: string;
    autostartNote: string;
  };
  errors: {
    bridgeDisconnected: string;
    invalidImageType: string;
  };
  chat: {
    tabChat: string;
    tabFixture: string;
    sendLabel: string;
    clearChat: string;
    refreshModels: string;
    checkingModels: string;
    statusReady: string;
    statusNoModels: string;
    statusStopped: string;
    statusError: string;
    ollamaStoppedHint: string;
    noModelsPulledHint: string;
    emptyChatHint: string;
    userRole: string;
    assistantRole: string;
    streamingLabel: string;
    cancelledLabel: string;
    tokensUnit: string;
    nonVisionWarning: string;
  };
  tasks: {
    tabTasks: string;
    submitTask: string;
    includeSensitiveToggle: string;
    emergencyStop: string;
    emergencyStopHint: string;
    emptyQueue: string;
    activeLease: string;
    queuedListTitle: string;
    recentTasksTitle: string;
    verifiedCount: string;
    approvalTitle: string;
    approvalTarget: string;
    approvalEffects: string;
    approvalPreview: string;
    approvalDigest: string;
    approveOnce: string;
    denyAction: string;
    cancelTask: string;
    schedulesTitle: string;
    addSchedule: string;
    scheduleTitlePlaceholder: string;
    schedulePromptPlaceholder: string;
    scheduleMinutesUnit: string;
    scheduleEmpty: string;
    statuses: {
      queued: string;
      running: string;
      awaiting_approval: string;
      completed: string;
      partially_completed: string;
      failed: string;
      cancelled: string;
    };
  };
  observe: {
    tabObserve: string;
    refreshWindows: string;
    inspectUia: string;
    captureWindow: string;
    ocrWindow: string;
    ocrResultTitle: string;
    ocrNoText: string;
    highlightHint: string;
    noWindows: string;
    controlsFound: string;
    captureActiveNotice: string;
    clearCapture: string;
  };
  setup: {
    tabSetup: string;
    hardwareHeading: string;
    ollamaStatusLabel: string;
    ollamaInstalled: string;
    ollamaNotInstalled: string;
    startOllamaBtn: string;
    recommendationsHeading: string;
    manualPullHeading: string;
    manualTagPlaceholder: string;
    pullBtn: string;
    cancelPullBtn: string;
    deleteBtn: string;
    confirmConsentPrefix: string;
    confirmActionBtn: string;
    completeSetupBtn: string;
    setupCompletedBadge: string;
    visionBadge: string;
    hebrewBadge: string;
    recommendedBadge: string;
    lowDiskWarning: string;
    installedHeading: string;
    noInstalledModels: string;
  };
  memory: {
    tabMemory: string;
    heading: string;
    searchPlaceholder: string;
    titlePlaceholder: string;
    contentPlaceholder: string;
    saveBtn: string;
    updateBtn: string;
    editBtn: string;
    deleteBtn: string;
    exportBtn: string;
    diagnosticsBtn: string;
    wipeBtn: string;
    confirmWipePrompt: string;
    emptyState: string;
    recoveredBanner: string;
  };
}

export const TRANSLATIONS: Record<Locale, TranslationCatalog> = {
  "en-US": {
    common: {
      appName: "Klyro",
      close: "Close",
      cancel: "Cancel",
      stop: "Stop",
      hide: "Hide to tray",
      expand: "Expand",
      collapse: "Collapse",
      settings: "Settings",
      offlineLocal: "Offline Local",
      previewMode: "Browser Preview",
      languageLabel: "Language",
      english: "English",
      hebrew: "עברית",
    },
    notch: {
      readyLabel: "Ask Klyro",
      workingLabel: "Fixture running",
      expandAria: "Expand Klyro notch",
      collapseAria: "Collapse Klyro to notch",
      hideAria: "Hide Klyro notch to system tray",
      standaloneHint: "Running outside WinUI 3 host; native window & hotkey controls are inactive.",
      states: {
        idle: "Idle",
        hover: "Open",
        compose: "Composing",
        thinking: "Thinking",
        planning: "Planning",
        executing: "Executing",
        waiting_for_approval: "Approval Required",
        success: "Verified",
        error: "Error",
      },
    },
    input: {
      placeholder: "Ask Klyro anything... (Milestone 1 fixture timeline preview)",
      send: "Run Fixture",
      attachImage: "Attach image",
      removeAttachment: "Remove attachment",
      voiceUnavailableTitle: "Voice input is disabled until local ASR is verified in a later milestone.",
      voiceUnavailableShort: "Voice (M2+)",
      modelPickerLabel: "Model",
      noModelsInstalled: "No local model runtime",
      noModelsHint: "Local Ollama detection and model downloads arrive in Milestone 2. No fake models are listed.",
      effortLabel: "Effort",
      effortLow: "Fast",
      effortBalanced: "Balanced",
      effortHigh: "Thorough",
      effortPendingHint: "Will map to local Ollama runtime options once connected in Milestone 2.",
      dropImagesHint: "Drop image files to attach",
      enterHint: "Enter to run · Shift+Enter for newline · Esc to collapse",
    },
    thinking: {
      thinkingLabel: "Thinking",
      planLabel: "Plan",
      expandSummaryAria: "Expand plan summary",
      collapseSummaryAria: "Collapse plan summary",
    },
    timeline: {
      heading: "Task Timeline",
      fixtureBadge: "Deterministic Fixture · M1",
      emptyState: "Submit a prompt to preview the real-time plan, thinking shimmer, and verified step timeline.",
      targetApp: "Target",
      attempted: "Attempted",
      verified: "Verified",
      pending: "Pending",
      cancelled: "Cancelled",
      technicalDetails: "Technical details",
      stages: {
        queued: "Queued",
        preparing: "Preparing",
        observing: "Observing",
        planning: "Planning",
        executing: "Executing",
        verifying: "Verifying",
        completed: "Completed",
        cancelled: "Cancelled",
      },
    },
    attachments: {
      previewTitle: "Attachment preview",
      openPreviewAria: "Preview attached image",
      closePreviewAria: "Close attachment preview",
    },
    settings: {
      title: "Notch & Environment",
      hotkeySection: "Global shortcut",
      applyHotkey: "Apply",
      hotkeyActive: "Active",
      hotkeyCollision: "Collision",
      displaySection: "Display & Motion",
      dpiLabel: "Monitor DPI",
      workAreaLabel: "Work area (DIP)",
      motionLabel: "Motion",
      motionReduced: "Reduced (OS preference)",
      motionStandard: "Spring transitions",
      privacySection: "Local Privacy",
      privacySummary: "Offline local bundle, zero telemetry, no passive capture, and no account or billing systems.",
      autostartNote: "Launch on Windows login is disabled by default.",
    },
    errors: {
      bridgeDisconnected: "Native bridge unavailable.",
      invalidImageType: "Only image files can be attached in Milestone 1.",
    },
    chat: {
      tabChat: "Chat",
      tabFixture: "M1 Fixture",
      sendLabel: "Send",
      clearChat: "Clear",
      refreshModels: "Refresh",
      checkingModels: "Checking Ollama…",
      statusReady: "Ollama Ready",
      statusNoModels: "No Models Installed",
      statusStopped: "Ollama Stopped",
      statusError: "Ollama Error",
      ollamaStoppedHint: "Start local Ollama on 127.0.0.1:11434 and click Refresh to list installed models and chat locally.",
      noModelsPulledHint: "Ollama is running with 0 models. Run e.g. `ollama pull qwen2.5:7b` locally, then click Refresh.",
      emptyChatHint: "Select an installed local Ollama model and type a message to stream a real local response.",
      userRole: "You",
      assistantRole: "Klyro",
      streamingLabel: "Streaming…",
      cancelledLabel: "Generation stopped by user.",
      tokensUnit: "tokens",
      nonVisionWarning: "Selected model may not support images; switch to a Vision-capable model (e.g. qwen2.5vl:7b).",
    },
    tasks: {
      tabTasks: "Tasks",
      submitTask: "Queue Task",
      includeSensitiveToggle: "Include R3 sensitive step (approval gate)",
      emergencyStop: "Emergency Stop",
      emergencyStopHint: "Alt+Shift+X stops all tasks & streams immediately",
      emptyQueue: "Queue a bounded fixture tool task to test single-lease execution, R3 SHA-256 approval, and Emergency Stop.",
      activeLease: "Active Lease",
      queuedListTitle: "Queue & History",
      recentTasksTitle: "Recent Tasks",
      verifiedCount: "verified",
      approvalTitle: "Approval Required",
      approvalTarget: "Target",
      approvalEffects: "Impact",
      approvalPreview: "Action preview",
      approvalDigest: "SHA-256 digest",
      approveOnce: "Approve this action",
      denyAction: "Deny",
      cancelTask: "Cancel task",
      schedulesTitle: "Scheduled Routines (min 5m)",
      addSchedule: "Add Routine",
      scheduleTitlePlaceholder: "Routine name (e.g. Workspace check)",
      schedulePromptPlaceholder: "Task prompt to queue when unlocked",
      scheduleMinutesUnit: "min",
      scheduleEmpty: "No scheduled routines configured yet.",
      statuses: {
        queued: "Queued",
        running: "Running",
        awaiting_approval: "Awaiting Approval",
        completed: "Completed",
        partially_completed: "Partially Completed",
        failed: "Failed",
        cancelled: "Cancelled",
      },
    },
    observe: {
      tabObserve: "Observe",
      refreshWindows: "List Windows",
      inspectUia: "Inspect UIA",
      captureWindow: "Capture Frame",
      ocrWindow: "Read Text (OCR)",
      ocrResultTitle: "Windows.Media.Ocr Extracted Text",
      ocrNoText: "No readable text detected in target window.",
      highlightHint: "Click any UIA control to draw a click-through highlight on screen.",
      noWindows: "Click List Windows to inspect visible Windows 11 desktop windows via UI Automation.",
      controlsFound: "controls",
      captureActiveNotice: "On-demand in-memory window capture only (never saved to disk).",
      clearCapture: "Clear Frame",
    },
    setup: {
      tabSetup: "Models",
      hardwareHeading: "Detected Hardware",
      ollamaStatusLabel: "Local Ollama",
      ollamaInstalled: "Installed",
      ollamaNotInstalled: "Not found",
      startOllamaBtn: "Start Ollama",
      recommendationsHeading: "Recommended for This PC",
      manualPullHeading: "Manual Model Pull",
      manualTagPlaceholder: "e.g. qwen2.5:7b or llama3.2:3b",
      pullBtn: "Download",
      cancelPullBtn: "Cancel Download",
      deleteBtn: "Remove",
      confirmConsentPrefix: "Confirm local action:",
      confirmActionBtn: "Confirm",
      completeSetupBtn: "Mark First-Run Complete",
      setupCompletedBadge: "Setup Complete",
      visionBadge: "Vision",
      hebrewBadge: "Hebrew",
      recommendedBadge: "Recommended",
      lowDiskWarning: "Low free disk space",
      installedHeading: "Installed Local Models",
      noInstalledModels: "No local models installed yet.",
    },
    memory: {
      tabMemory: "Memory",
      heading: "Local Persistent Memory",
      searchPlaceholder: "Search memories...",
      titlePlaceholder: "Title (e.g. Preferred language or folder)",
      contentPlaceholder: "Details stored strictly on this PC...",
      saveBtn: "Add Memory",
      updateBtn: "Save Changes",
      editBtn: "Edit",
      deleteBtn: "Delete",
      exportBtn: "Export JSON",
      diagnosticsBtn: "Scrubbed Diagnostics",
      wipeBtn: "Erase All",
      confirmWipePrompt: "Permanently erase all stored local memories?",
      emptyState: "No local memories stored yet. Everything stays strictly on this PC.",
      recoveredBanner: "Recovered cleanly from a corrupted store file (backup quarantined locally).",
    },
  },
  "he-IL": {
    common: {
      appName: "Klyro",
      close: "סגירה",
      cancel: "ביטול",
      stop: "עצור",
      hide: "הסתר למגש",
      expand: "הרחב",
      collapse: "כווץ",
      settings: "הגדרות",
      offlineLocal: "מקומי ללא רשת",
      previewMode: "תצוגת דפדפן",
      languageLabel: "שפה",
      english: "English",
      hebrew: "עברית",
    },
    notch: {
      readyLabel: "שאל את Klyro",
      workingLabel: "סימולציה פעילה",
      expandAria: "הרחב את חלונית Klyro",
      collapseAria: "כווץ את Klyro לחלונית עליונה",
      hideAria: "הסתר את Klyro למגש המערכת",
      standaloneHint: "פועל מחוץ למארח WinUI 3; בקרת חלון וקיצור מקשים גלובלי אינם פעילים.",
      states: {
        idle: "מוכן",
        hover: "פתח חלונית",
        compose: "עריכה",
        thinking: "חושב",
        planning: "מתכנן",
        executing: "מבצע",
        waiting_for_approval: "ממתין לאישור",
        success: "אומת",
        error: "שגיאה",
      },
    },
    input: {
      placeholder: "כתוב בקשה ל-Klyro... (תצוגת ציר זמן דטרמיניסטית לאבן דרך 1)",
      send: "הרץ תרחיש",
      attachImage: "צרף תמונה",
      removeAttachment: "הסר קובץ מצורף",
      voiceUnavailableTitle: "קלט קולי מושבת עד לשילוב ואימות מנוע דיבור מקומי באבן דרך מאוחרת יותר.",
      voiceUnavailableShort: "קול (בהמשך)",
      modelPickerLabel: "מודל",
      noModelsInstalled: "אין מנוע מודלים מחובר",
      noModelsHint: "זיהוי Ollama מקומי והורדת מודלים יתווספו באבן דרך 2. לא מוצגים מודלים מזויפים.",
      effortLabel: "מאמץ",
      effortLow: "מהיר",
      effortBalanced: "מאוזן",
      effortHigh: "מעמיק",
      effortPendingHint: "ימופה לפרמטרים אמיתיים של Ollama לאחר החיבור באבן דרך 2.",
      dropImagesHint: "שחרר קבצי תמונה לצירוף",
      enterHint: "Enter להרצה · Shift+Enter לשורה חדשה · Esc לכיווץ",
    },
    thinking: {
      thinkingLabel: "חושב",
      planLabel: "תוכנית",
      expandSummaryAria: "הרחב סיכום תוכנית",
      collapseSummaryAria: "כווץ סיכום תוכנית",
    },
    timeline: {
      heading: "ציר זמן משימה",
      fixtureBadge: "תרחיש בדיקה · אבן דרך 1",
      emptyState: "שלח בקשה כדי לבחון את שלבי התוכנית, חיווי החשיבה ואימות הצעדים בזמן אמת.",
      targetApp: "יעד",
      attempted: "בוצע ניסיון",
      verified: "אומת",
      pending: "ממתין",
      cancelled: "בוטל",
      technicalDetails: "פרטים טכניים",
      stages: {
        queued: "בתור",
        preparing: "מכין",
        observing: "בוחן מסך",
        planning: "מתכנן",
        executing: "מבצע",
        verifying: "מאמת",
        completed: "הושלם",
        cancelled: "בוטל",
      },
    },
    attachments: {
      previewTitle: "תצוגה מקדימה של קובץ מצורף",
      openPreviewAria: "פתח תצוגה מקדימה של התמונה",
      closePreviewAria: "סגור תצוגה מקדימה",
    },
    settings: {
      title: "חלונית וסביבה",
      hotkeySection: "קיצור מקשים גלובלי",
      applyHotkey: "החל",
      hotkeyActive: "פעיל",
      hotkeyCollision: "התנגשות",
      displaySection: "תצוגה ותנועה",
      dpiLabel: "צפיפות מסך (DPI)",
      workAreaLabel: "אזור עבודה (DIP)",
      motionLabel: "אנימציה",
      motionReduced: "מופחתת (העדפת מערכת)",
      motionStandard: "מעברי קפיץ",
      privacySection: "פרטיות מקומית",
      privacySummary: "חבילה מקומית ללא רשת, אפס טלמטריה, ללא צילום מסך פסיבי וללא חשבון או תשלום.",
      autostartNote: "הפעלה אוטומטית בכניסה ל-Windows כבויה כברירת מחדל.",
    },
    errors: {
      bridgeDisconnected: "הגשר המקומי אינו זמין.",
      invalidImageType: "באבן דרך 1 ניתן לצרף קבצי תמונה בלבד.",
    },
    chat: {
      tabChat: "צ'אט",
      tabFixture: "תרחיש בדיקה",
      sendLabel: "שלח",
      clearChat: "נקה",
      refreshModels: "רענן",
      checkingModels: "בודק את Ollama…",
      statusReady: "Ollama מוכן",
      statusNoModels: "אין מודלים מותקנים",
      statusStopped: "Ollama כבוי",
      statusError: "שגיאת Ollama",
      ollamaStoppedHint: "הפעל את Ollama המקומי בכתובת 127.0.0.1:11434 ולחץ על רענן כדי לטעון מודלים ולשוחח מקומית.",
      noModelsPulledHint: "Ollama פועל אך אין מודלים מותקנים. הרץ לדוגמה `ollama pull qwen2.5:7b` ולאחר מכן לחץ על רענן.",
      emptyChatHint: "בחר מודל מקומי מותקן וכתוב הודעה כדי לקבל תשובה בזמן אמת ישירות מהמחשב.",
      userRole: "אתה",
      assistantRole: "Klyro",
      streamingLabel: "מזרים תשובה…",
      cancelledLabel: "הפקת התשובה הופסקה על ידי המשתמש.",
      tokensUnit: "טוקנים",
      nonVisionWarning: "המודל הנבחר אינו תומך בתמונות; מומלץ לבחור מודל ראייה (למשל qwen2.5vl:7b).",
    },
    tasks: {
      tabTasks: "משימות",
      submitTask: "הוסף לתור",
      includeSensitiveToggle: "כלול צעד רגיש R3 (שער אישור)",
      emergencyStop: "עצירת חירום",
      emergencyStopHint: "Alt+Shift+X עוצר מיידית את כל המשימות והמודלים",
      emptyQueue: "הוסף משימת בדיקה לתור כדי לבחון הרצה סדרתית, אישור SHA-256 לצעד R3 ועצירת חירום.",
      activeLease: "משימה פעילה",
      queuedListTitle: "תור והיסטוריה",
      recentTasksTitle: "משימות אחרונות",
      verifiedCount: "אומתו",
      approvalTitle: "נדרש אישור מפורש",
      approvalTarget: "יעד",
      approvalEffects: "השפעה",
      approvalPreview: "תצוגה מקדימה",
      approvalDigest: "חתימת SHA-256",
      approveOnce: "אשר פעולה זו",
      denyAction: "דחה",
      cancelTask: "בטל משימה",
      schedulesTitle: "משימות מתוזמנות (מינימום 5 דק')",
      addSchedule: "הוסף שגרה",
      scheduleTitlePlaceholder: "שם השגרה (למשל בדיקת סביבת עבודה)",
      schedulePromptPlaceholder: "פקודה לתור כשהמחשב פתוח",
      scheduleMinutesUnit: "דק'",
      scheduleEmpty: "אין משימות מתוזמנות עדיין.",
      statuses: {
        queued: "בתור",
        running: "פועל",
        awaiting_approval: "ממתין לאישור",
        completed: "הושלם",
        partially_completed: "הושלם חלקית",
        failed: "נכשל",
        cancelled: "בוטל",
      },
    },
    observe: {
      tabObserve: "תצפית",
      refreshWindows: "סרוק חלונות",
      inspectUia: "סרוק UIA",
      captureWindow: "לכוד תמונה",
      ocrWindow: "קרא טקסט (OCR)",
      ocrResultTitle: "טקסט שזוהה ב-Windows.Media.Ocr",
      ocrNoText: "לא זוהה טקסט קריא בחלון שנבחר.",
      highlightHint: "לחץ על כל רכיב UIA כדי להציג הדגשה שקופה על המסך ללא חסימת עכבר.",
      noWindows: "לחץ על סרוק חלונות כדי לבחון חלונות פתוחים ב-Windows 11 באמצעות UI Automation.",
      controlsFound: "רכיבים",
      captureActiveNotice: "לכידת חלון נקודתית בזיכרון בלבד (ללא שמירה לדיסק).",
      clearCapture: "נקה תמונה",
    },
    setup: {
      tabSetup: "מודלים",
      hardwareHeading: "חומרה שזוהתה",
      ollamaStatusLabel: "Ollama מקומי",
      ollamaInstalled: "מותקן",
      ollamaNotInstalled: "לא נמצא",
      startOllamaBtn: "הפעל את Ollama",
      recommendationsHeading: "מומלצים למחשב זה",
      manualPullHeading: "הורדה ידנית של מודל",
      manualTagPlaceholder: "לדוגמה qwen2.5:7b או llama3.2:3b",
      pullBtn: "הורד",
      cancelPullBtn: "בטל הורדה",
      deleteBtn: "הסר",
      confirmConsentPrefix: "אשר פעולה מקומית:",
      confirmActionBtn: "אשר",
      completeSetupBtn: "סמן הגדרה ראשונית כהושלמה",
      setupCompletedBadge: "הגדרה הושלמה",
      visionBadge: "ראייה",
      hebrewBadge: "עברית",
      recommendedBadge: "מומלץ",
      lowDiskWarning: "שטח דיסק נמוך",
      installedHeading: "מודלים מקומיים מותקנים",
      noInstalledModels: "אין מודלים מקומיים מותקנים עדיין.",
    },
    memory: {
      tabMemory: "זיכרון",
      heading: "זיכרון מקומי קבוע",
      searchPlaceholder: "חפש בזיכרון...",
      titlePlaceholder: "כותרת (לדוגמה שפה מועדפת או תיקייה)",
      contentPlaceholder: "פרטים הנשמרים מקומית במחשב זה בלבד...",
      saveBtn: "הוסף זיכרון",
      updateBtn: "שמור שינויים",
      editBtn: "ערוך",
      deleteBtn: "מחק",
      exportBtn: "ייצוא JSON",
      diagnosticsBtn: "אבחון מנוקה",
      wipeBtn: "מחק הכל",
      confirmWipePrompt: "למחוק לצמיתות את כל הזיכרון המקומי?",
      emptyState: "אין עדיין פריטי זיכרון מקומיים. כל המידע נשמר במחשב זה בלבד.",
      recoveredBanner: "שוחזר בצורה בטוחה מקובץ פגום (גיבוי הועבר להסגר מקומי).",
    },
  },
};

export function getDirection(locale: Locale): "ltr" | "rtl" {
  return locale === "he-IL" ? "rtl" : "ltr";
}
