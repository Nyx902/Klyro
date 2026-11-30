#include "klyro/core/DesktopActionRouter.h"
#include "klyro/core/InputDriver.h"
#include "klyro/core/ScreenCapture.h"
#include "klyro/core/UiaAdapter.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <shellapi.h>

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <vector>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return (c < 128) ? static_cast<char>(std::tolower(c)) : static_cast<char>(c);
    });
    return out;
}

std::string Trim(std::string_view s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    while (end > start && (s[end - 1] == '.' || s[end - 1] == '!' || s[end - 1] == '?' || s[end - 1] == '"')) --end;
    return std::string(s.substr(start, end - start));
}

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int needed = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string MapKnownAppAlias(std::string_view rawTarget) {
    const std::string t = ToLowerAscii(Trim(rawTarget));
    if (t == "discord" || t == "דיסקורד" || t == "לדיסקורד" || t == "הדיסקורד") return "discord";
    if (t == "chrome" || t == "google chrome" || t == "כרום") return "chrome";
    if (t == "edge" || t == "microsoft edge" || t == "אדג'") return "msedge";
    if (t == "notepad" || t == "פנקס רשימות" || t == "פנקס") return "notepad";
    if (t == "calc" || t == "calculator" || t == "מחשבון") return "calc";
    if (t == "paint" || t == "mspaint" || t == "צייר") return "mspaint";
    if (t == "spotify" || t == "ספוטיפיי") return "spotify";
    if (t == "terminal" || t == "windows terminal" || t == "טרמינל") return "wt";
    if (t == "explorer" || t == "files" || t == "סייר הקבצים" || t == "קבצים") return "explorer";
    if (t == "vscode" || t == "vs code" || t == "visual studio code") return "code";
    if (t == "settings" || t == "הגדרות") return "ms-settings:";
    if (t == "canva" || t == "קאנבה" || t == "קנבה") return "https://www.canva.com";
    if (t == "youtube" || t == "יוטיוב") return "https://www.youtube.com";
    if (t == "google" || t == "גוגל") return "https://www.google.com";
    if (t == "whatsapp" || t == "וואטסאפ" || t == "ווטסאפ") return "whatsapp";
    if (t == "telegram" || t == "טלגרם") return "telegram";
    return t;
}

std::filesystem::path FindStartMenuShortcut(const std::string& appLower) {
    std::vector<std::filesystem::path> roots;
    wchar_t* appData = nullptr;
    std::size_t len = 0;
    if (_wdupenv_s(&appData, &len, L"APPDATA") == 0 && appData != nullptr) {
        roots.push_back(std::filesystem::path(appData) / L"Microsoft" / L"Windows" / L"Start Menu" / L"Programs");
        std::free(appData);
    }
    roots.push_back(L"C:\\ProgramData\\Microsoft\\Windows\\Start Menu\\Programs");

    std::error_code ec;
    for (const auto& root : roots) {
        if (!std::filesystem::exists(root, ec)) continue;
        for (auto it = std::filesystem::recursive_directory_iterator(
                 root, std::filesystem::directory_options::skip_permission_denied, ec);
             !ec && it != std::filesystem::recursive_directory_iterator();
             it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            if (ToLowerAscii(winrt::to_string(it->path().extension().wstring())) != ".lnk") continue;
            const std::string stemLower = ToLowerAscii(winrt::to_string(it->path().stem().wstring()));
            if (stemLower == appLower || stemLower.find(appLower) != std::string::npos) {
                return it->path();
            }
        }
    }
    return {};
}

bool FocusExistingWindowForApp(
    const std::string& appLower,
    std::uint32_t selfPid,
    std::string& outTitle,
    std::uint64_t* outHwnd = nullptr,
    std::uint32_t* outPid = nullptr) {
    const auto windows = EnumerateEligibleWindows(selfPid, 60);
    for (const auto& w : windows) {
        const std::string procLower = ToLowerAscii(w.processName);
        const std::string titleLower = ToLowerAscii(w.title);
        if (procLower.find(appLower) != std::string::npos || titleLower.find(appLower) != std::string::npos) {
            HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(w.hwnd));
            if (::IsIconic(hwnd)) {
                ::ShowWindow(hwnd, SW_RESTORE);
            } else {
                ::ShowWindow(hwnd, SW_SHOW);
            }
            ::SetForegroundWindow(hwnd);
            outTitle = w.title;
            if (outHwnd) *outHwnd = w.hwnd;
            if (outPid) *outPid = w.pid;
            return true;
        }
    }
    return false;
}

bool SelectAllAndClearActiveField() {
    INPUT inputs[6]{};
    // Ctrl down
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_CONTROL;
    // A down
    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = 'A';
    // A up
    inputs[2].type = INPUT_KEYBOARD;
    inputs[2].ki.wVk = 'A';
    inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
    // Ctrl up
    inputs[3].type = INPUT_KEYBOARD;
    inputs[3].ki.wVk = VK_CONTROL;
    inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;
    // Backspace down/up
    inputs[4].type = INPUT_KEYBOARD;
    inputs[4].ki.wVk = VK_BACK;
    inputs[5].type = INPUT_KEYBOARD;
    inputs[5].ki.wVk = VK_BACK;
    inputs[5].ki.dwFlags = KEYEVENTF_KEYUP;
    return ::SendInput(6, inputs, sizeof(INPUT)) == 6;
}

bool ClickUiaNodeCenter(std::uint64_t hwnd, const UiaElementNode& node) {
    RECT r{};
    if (!::GetWindowRect(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(hwnd)), &r)) {
        return false;
    }
    const RectPx expectedWin{r.left, r.top, r.right - r.left, r.bottom - r.top};
    const std::int32_t cx = node.boundingRectPx.x + node.boundingRectPx.width / 2;
    const std::int32_t cy = node.boundingRectPx.y + node.boundingRectPx.height / 2;
    std::atomic<bool> noCancel{false};
    const InputActionReceipt click = ClickPointScoped(hwnd, expectedWin, cx, cy, noCancel);
    return click.ok;
}

std::string ExtractNamedTargetFromPrompt(std::string_view promptUtf8) {
    const std::string trimmed = Trim(promptUtf8);
    // 1. If there is a quoted name (e.g. בשם "משחקים" ותעשה...), extract the exact quoted text.
    const std::size_t q1 = trimmed.find('"');
    if (q1 != std::string::npos) {
        const std::size_t q2 = trimmed.find('"', q1 + 1);
        if (q2 != std::string::npos && q2 > q1 + 1) {
            return Trim(trimmed.substr(q1 + 1, q2 - q1 - 1));
        }
    }
    // 2. Otherwise match "בשם <name>" / "named <name>" and stop before trailing clauses.
    static const std::vector<std::string> kMarkers = {"בשם ", "שנקרא ", "לשם ", "named ", "called ", "name "};
    const std::string lower = ToLowerAscii(trimmed);
    for (const auto& m : kMarkers) {
        const std::size_t pos = lower.find(m);
        if (pos != std::string::npos) {
            std::string rest = Trim(trimmed.substr(pos + m.size()));
            for (const std::string_view stop :
                 {" ותעשה", " ותוסיף", " עם ", " בשרת", " בדיסקורד", " in discord", " in server", " and ", " with "}) {
                const std::size_t sp = ToLowerAscii(rest).find(stop);
                if (sp != std::string::npos && sp > 0) {
                    rest = Trim(rest.substr(0, sp));
                }
            }
            return rest;
        }
    }
    return {};
}

bool ContainsAnySubstring(std::string_view text, const std::vector<std::string_view>& needles) {
    for (const auto needle : needles) {
        if (text.find(needle) != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool EnsureDiscordFocused(
    std::uint32_t selfProcessId,
    bool preferHebrew,
    const std::function<void(std::string_view)>& report,
    const std::function<void(std::uint64_t)>& onTargetWindowActive,
    std::uint64_t& outHwnd,
    std::uint32_t& outPid,
    std::string& outError) {
    std::string title;
    outHwnd = 0;
    outPid = 0;
    if (!FocusExistingWindowForApp("discord", selfProcessId, title, &outHwnd, &outPid)) {
        wchar_t* localAppData = nullptr;
        std::size_t len = 0;
        if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 && localAppData != nullptr) {
            const std::filesystem::path updater = std::filesystem::path(localAppData) / L"Discord" / L"Update.exe";
            std::free(localAppData);
            std::error_code ec;
            if (std::filesystem::exists(updater, ec)) {
                report(preferHebrew ? "0. מעיר/מפעיל את Discord וממתין לחלון...\n"
                                    : "0. Waking/launching Discord and waiting for window...\n");
                ::ShellExecuteW(
                    nullptr, L"open", updater.c_str(), L"--processStart Discord.exe", nullptr, SW_SHOWNORMAL);
                for (int attempt = 0; attempt < 12; ++attempt) {
                    ::Sleep(450);
                    if (FocusExistingWindowForApp("discord", selfProcessId, title, &outHwnd, &outPid)) {
                        break;
                    }
                }
            }
        }
    }
    if (outHwnd == 0) {
        outError = preferHebrew
                       ? "לא הצלחתי למצוא את חלון Discord (אם הוא בדפדפן, פתח את אפליקציית Discord או עבור לטאב Observe)."
                       : "Could not find the Discord desktop window (if open in a browser, switch to the Discord app or inspect via Observe).";
        return false;
    }
    if (onTargetWindowActive) {
        onTargetWindowActive(outHwnd);
    }
    report(preferHebrew ? "1. מיקדתי את חלון Discord, סורק UI Automation...\n"
                        : "1. Focused Discord window, inspecting UI Automation...\n");
    ::Sleep(450);
    return true;
}

bool OpenDiscordServerMenu(std::uint64_t hwnd) {
    auto headerBtn = FindControlInWindowRegionUia(hwnd, 60, 22, 330, 96, 80, 22, 68, "Button");
    if (!headerBtn.has_value()) {
        headerBtn = FindControlInWindowRegionUia(hwnd, 60, 22, 330, 96, 80, 22, 68, "");
    }
    if (!headerBtn.has_value()) {
        return false;
    }
    return ClickUiaNodeCenter(hwnd, *headerBtn);
}

}  // namespace

bool IsScreenControlTool(std::string_view tool) noexcept {
    return tool == "create_discord_server" ||
           tool == "create_discord_channel" ||
           tool == "create_discord_role" ||
           tool == "create_discord_category" ||
           tool == "click_control" ||
           tool == "click_at" ||
           tool == "type_text" ||
           tool == "press_key" ||
           tool == "scroll_window" ||
           tool == "observe_screen";
}

bool PromptRequestsScreenControl(std::string_view promptUtf8) {
    const std::string lower = ToLowerAscii(promptUtf8);
    return ContainsAnySubstring(
               lower,
               {"mouse", "click", "screen", "screenshot", "presentation", "slide", "canva",
                "powerpoint", "take control", "help me with this", "what's on", "see my screen",
                "type ", "scroll"}) ||
           ContainsAnySubstring(
               promptUtf8,
               {"עכבר", "שליטה", "מצלמ", "תצלם", "צלם מסך", "מסך", "מצגת", "קנבה", "קאנבה",
                "תעזור לי עם זה", "מה יש על", "תלחץ", "לחץ", "תכתוב", "תקליד", "תגלול"});
}

bool IsVisionCapableModelName(std::string_view modelName) noexcept {
    const std::string lower = ToLowerAscii(modelName);
    return ContainsAnySubstring(
        lower, {"vl", "vision", "llava", "minicpm-v", "bakllava", "moondream", "gemma3", "pixtral"});
}

ScreenObservationContext CaptureActiveScreenContext(
    std::uint32_t selfProcessId,
    std::uint64_t preferredHwnd) {
    ScreenObservationContext ctx{};
    const auto windows = EnumerateEligibleWindows(selfProcessId, 20);
    std::optional<WindowInfo> target;
    for (const auto& w : windows) {
        if (preferredHwnd != 0 && w.hwnd == preferredHwnd) {
            target = w;
            break;
        }
        if (!target.has_value()) {
            target = w;
        }
    }
    if (!target.has_value()) {
        return ctx;
    }

    ctx.hwnd = target->hwnd;
    ctx.pid = target->pid;
    ctx.windowTitle = target->title;
    ctx.processName = target->processName;

    const auto shot = CaptureWindowPngBase64(target->hwnd, 960);
    if (shot.ok) {
        ctx.pngBase64 = shot.pngBase64;
    }

    const auto uia = InspectWindowUia(target->hwnd, /*maxDepth=*/6, /*maxNodes=*/140, /*timeoutMs=*/1800);
    std::string summary;
    summary += "Active Window: \"" + target->title + "\" (process: " + target->processName +
               ", bounds: x=" + std::to_string(target->rectPx.x) +
               " y=" + std::to_string(target->rectPx.y) +
               " w=" + std::to_string(target->rectPx.width) +
               " h=" + std::to_string(target->rectPx.height) + ")\n";
    if (uia.ok && !uia.nodes.empty()) {
        summary += "Interactive UIA Controls (name | type | center x,y):\n";
        int shown = 0;
        for (const auto& n : uia.nodes) {
            if (n.isOffscreen || !n.isEnabled || n.isPassword) continue;
            if (n.name.empty() && n.controlType != "Edit") continue;
            if (n.boundingRectPx.width <= 4 || n.boundingRectPx.height <= 4) continue;
            const int cx = n.boundingRectPx.x + n.boundingRectPx.width / 2;
            const int cy = n.boundingRectPx.y + n.boundingRectPx.height / 2;
            summary += "- \"" + n.name + "\" [" + n.controlType + "] @ (" +
                       std::to_string(cx) + "," + std::to_string(cy) + ")\n";
            if (++shown >= 75) break;
        }
    } else {
        summary += "UIA tree had no named controls (" + uia.errorDetail + ").\n";
    }
    ctx.uiaSummaryText = std::move(summary);
    ctx.ok = true;
    return ctx;
}

bool ContainsHebrewText(std::string_view utf8) {
    for (std::size_t i = 0; i + 1 < utf8.size(); ++i) {
        const unsigned char b0 = static_cast<unsigned char>(utf8[i]);
        const unsigned char b1 = static_cast<unsigned char>(utf8[i + 1]);
        // UTF-8 Hebrew block U+0590..U+05FF -> 0xD6 0x90 .. 0xD7 0xBF
        if ((b0 == 0xD6 && b1 >= 0x90) || (b0 == 0xD7 && b1 <= 0xBF)) {
            return true;
        }
    }
    return false;
}

std::optional<DesktopActionIntent> ParseDirectDesktopIntent(std::string_view promptUtf8) {
    const std::string trimmed = Trim(promptUtf8);
    if (trimmed.empty() || trimmed.size() > 160) {
        return std::nullopt;
    }

    const bool hebrew = ContainsHebrewText(trimmed);
    const std::string lower = ToLowerAscii(trimmed);

    // Multi-step UIA workflows for Discord (server, voice/text channel, role, category)
    const bool mentionsDiscord = (lower.find("discord") != std::string::npos || trimmed.find("דיסקורד") != std::string::npos);
    const bool mentionsServer = (lower.find("server") != std::string::npos || trimmed.find("שרת") != std::string::npos);
    const bool mentionsCreate =
        ContainsAnySubstring(lower, {"create", "make", "build", "add", "new"}) ||
        ContainsAnySubstring(trimmed, {"צור", "תיצור", "תצור", "תפתח", "תבנה", "תיבנה", "בנה", "הקם", "הוסף", "תוסיף"});

    if (mentionsDiscord && mentionsServer && mentionsCreate) {
        std::string serverName = ExtractNamedTargetFromPrompt(trimmed);
        if (serverName.empty()) serverName = "Klyro Server";
        return DesktopActionIntent{
            .tool = "create_discord_server",
            .target = std::move(serverName),
            .preferHebrew = hebrew,
        };
    }

    const bool mentionsVoice =
        ContainsAnySubstring(lower, {"voice chat", "voice channel", "voice-chat", "voice"}) ||
        ContainsAnySubstring(trimmed, {"ערוץ קול", "ערוץ קולי", "חדר קול", "חדר קולי", "שיחה קולית", "וייס"});
    const bool mentionsTextChannel =
        ContainsAnySubstring(lower, {"text channel"}) ||
        ContainsAnySubstring(trimmed, {"ערוץ טקסט", "חדר טקסט"});
    const bool mentionsGenericChannel =
        ContainsAnySubstring(lower, {"channel"}) ||
        ContainsAnySubstring(trimmed, {"ערוץ", "חדר"});

    if (mentionsCreate && (mentionsVoice || mentionsTextChannel || (mentionsDiscord && mentionsGenericChannel))) {
        const bool isVoice = mentionsVoice && !mentionsTextChannel;
        std::string chName = ExtractNamedTargetFromPrompt(trimmed);
        if (chName.empty()) {
            chName = isVoice ? "Voice Chat" : "general";
        }
        return DesktopActionIntent{
            .tool = "create_discord_channel",
            .target = std::string(isVoice ? "voice:" : "text:") + chName,
            .preferHebrew = hebrew,
        };
    }

    const bool mentionsRole =
        ContainsAnySubstring(lower, {"role", "roles"}) ||
        ContainsAnySubstring(trimmed, {"רול", "רולים", "תפקיד", "תפקידים"});
    if (mentionsCreate && mentionsRole) {
        std::string roleName = ExtractNamedTargetFromPrompt(trimmed);
        if (roleName.empty()) roleName = "Member";
        return DesktopActionIntent{
            .tool = "create_discord_role",
            .target = std::move(roleName),
            .preferHebrew = hebrew,
        };
    }

    const bool mentionsCategory =
        ContainsAnySubstring(lower, {"category"}) ||
        ContainsAnySubstring(trimmed, {"קטגוריה"});
    if (mentionsCreate && mentionsCategory) {
        std::string catName = ExtractNamedTargetFromPrompt(trimmed);
        if (catName.empty()) catName = "Channels";
        return DesktopActionIntent{
            .tool = "create_discord_category",
            .target = std::move(catName),
            .preferHebrew = hebrew,
        };
    }

    // Strip common open/launch prefixes in English and Hebrew (including common typos like "תיפתח").
    static const std::vector<std::string> kPrefixes = {
        "open ",
        "launch ",
        "start ",
        "run ",
        "focus ",
        "switch to ",
        "פתח את ",
        "תפתח את ",
        "תיפתח את ",
        "תפעיל את ",
        "הפעל את ",
        "פתח לי את ",
        "תפתח לי את ",
        "פתח לי ",
        "תפתח לי ",
        "פתח ",
        "תפתח ",
        "תיפתח ",
        "תפעיל ",
        "הפעל ",
    };

    std::string remainder;
    bool matchedPrefix = false;
    for (const auto& prefix : kPrefixes) {
        if (lower.rfind(prefix, 0) == 0) {
            remainder = Trim(trimmed.substr(prefix.size()));
            matchedPrefix = true;
            break;
        }
    }

    if (!matchedPrefix || remainder.empty()) {
        return std::nullopt;
    }

    // If the user explicitly passed an https:// URL
    if (ToLowerAscii(remainder).rfind("https://", 0) == 0) {
        return DesktopActionIntent{.tool = "open_url", .target = remainder, .preferHebrew = hebrew};
    }

    // Only fast-path short direct targets (1-3 words) so complex multi-step prompts go to the LLM.
    const std::size_t spaceCount = static_cast<std::size_t>(std::count(remainder.begin(), remainder.end(), ' '));
    if (spaceCount > 2) {
        return std::nullopt;
    }

    const std::string mapped = MapKnownAppAlias(remainder);
    if (mapped.rfind("https://", 0) == 0) {
        return DesktopActionIntent{.tool = "open_url", .target = mapped, .preferHebrew = hebrew};
    }
    return DesktopActionIntent{.tool = "open_app", .target = mapped, .preferHebrew = hebrew};
}

std::optional<DesktopActionIntent> ParseLlmActionTag(std::string_view assistantReplyUtf8) {
    const std::string_view marker = "[[KLYRO_ACTION:";
    const std::size_t start = assistantReplyUtf8.find(marker);
    if (start == std::string_view::npos) return std::nullopt;
    const std::size_t jsonStart = start + marker.size();
    const std::size_t end = assistantReplyUtf8.find("]]", jsonStart);
    if (end == std::string_view::npos) return std::nullopt;

    const std::string_view jsonStr = assistantReplyUtf8.substr(jsonStart, end - jsonStart);
    JsonObject obj;
    if (!JsonObject::TryParse(winrt::to_hstring(jsonStr), obj)) {
        return std::nullopt;
    }
    if (!obj.HasKey(L"tool") || !obj.HasKey(L"target")) return std::nullopt;
    IJsonValue toolVal = obj.Lookup(L"tool");
    IJsonValue targetVal = obj.Lookup(L"target");
    if (toolVal.ValueType() != JsonValueType::String || targetVal.ValueType() != JsonValueType::String) {
        return std::nullopt;
    }
    const std::string tool = winrt::to_string(toolVal.GetString());
    const std::string rawTarget = winrt::to_string(targetVal.GetString());
    if (tool != "open_app" && tool != "open_url" && !IsScreenControlTool(tool)) return std::nullopt;
    const std::string target = (tool == "open_app") ? MapKnownAppAlias(rawTarget) : Trim(rawTarget);
    return DesktopActionIntent{
        .tool = tool,
        .target = target,
        .preferHebrew = ContainsHebrewText(assistantReplyUtf8),
    };
}

DesktopActionResult ExecuteDesktopAction(
    const DesktopActionIntent& intent,
    std::uint32_t selfProcessId,
    const std::function<void(std::string_view progressLine)>& onProgress,
    const std::function<void(std::uint64_t targetHwnd)>& onTargetWindowActive) {
    DesktopActionResult res{};
    res.handled = true;
    auto report = [&](std::string_view line) {
        if (onProgress) onProgress(line);
    };

    if (intent.tool == "create_discord_server") {
        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        std::string focusErr;
        if (!EnsureDiscordFocused(selfProcessId, intent.preferHebrew, report, onTargetWindowActive, hwnd, pid, focusErr)) {
            res.ok = false;
            res.summary = std::move(focusErr);
            return res;
        }

        // Step 1: Deep UIA search for "Add a Server" (works inside deeply nested Electron/Chromium DOM)
        auto addBtn = FindDeepControlByNameUia(hwnd, {"add a server", "הוסף שרת", "create a server"});
        if (!addBtn.has_value()) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את כפתור 'Add a Server' בעץ ה-UIA של Discord (ודא שאתה מחובר לחשבון ב-Discord)."
                              : "Could not find the 'Add a Server' button in Discord's UIA tree (make sure Discord is signed in).";
            return res;
        }
        if (!ClickUiaNodeCenter(hwnd, *addBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לחיצה על 'Add a Server' נחסמה." : "Failed to click 'Add a Server'.";
            return res;
        }
        report(intent.preferHebrew ? "2. הזזתי עכבר ולחצתי על 'Add a Server'...\n" : "2. Glided mouse & clicked 'Add a Server'...\n");
        ::Sleep(700);

        // Step 2: Click "Create My Own"
        auto ownBtn = FindDeepControlByNameUia(hwnd, {"create my own", "צור משלי", "צור שרת משלי"});
        if (!ownBtn.has_value() || !ClickUiaNodeCenter(hwnd, *ownBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "פתחתי את חלון יצירת השרת, אך לא מצאתי את הכפתור 'Create My Own'."
                              : "Opened server modal, but could not find 'Create My Own'.";
            return res;
        }
        report(intent.preferHebrew ? "3. בחרתי 'Create My Own'...\n" : "3. Selected 'Create My Own'...\n");
        ::Sleep(700);

        // Step 3: Optional audience question ("For me and my friends" / "skip this question")
        auto friendsBtn = FindDeepControlByNameUia(
            hwnd, {"for me and my friends", "עבורי ועבור חבריי", "skip this question", "דלג על שאלה זו"});
        if (friendsBtn.has_value()) {
            ClickUiaNodeCenter(hwnd, *friendsBtn);
            report(intent.preferHebrew ? "4. בחרתי 'For me and my friends'...\n"
                                       : "4. Selected 'For me and my friends'...\n");
            ::Sleep(700);
        }

        // Step 4: Find Server Name input box, clear default text, type requested name
        auto nameBox = FindDeepControlByNameUia(hwnd, {"server name", "שם השרת", "שם שרת"}, "Edit");
        if (!nameBox.has_value()) {
            nameBox = FindDeepControlByNameUia(hwnd, {}, "Edit");
        }
        if (!nameBox.has_value() || !ClickUiaNodeCenter(hwnd, *nameBox)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "הגעתי למסך שם השרת, אך לא הצלחתי לאתר את שדה הטקסט ב-UIA."
                              : "Reached server naming step, but could not locate the Server Name input field.";
            return res;
        }
        ::Sleep(200);
        SelectAllAndClearActiveField();
        ::Sleep(150);
        std::atomic<bool> noCancel{false};
        const InputActionReceipt typed = TypeUnicodeTextScoped(hwnd, pid, intent.target, noCancel);
        if (!typed.ok) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "הקלדת שם השרת נכשלה." : "Failed to type server name.";
            return res;
        }
        report(intent.preferHebrew ? ("5. הקלדתי את השם \"" + intent.target + "\"...\n")
                                   : ("5. Typed server name \"" + intent.target + "\"...\n"));
        ::Sleep(300);

        // Step 5: Click the modal's exact "Create" button (search reverse so modal overlay at DOM end wins over background "Create DM")
        auto createBtn = FindDeepControlByNameUia(hwnd, {"create", "צור"}, "Button", /*exactMatch=*/true, /*searchReverse=*/true);
        if (!createBtn.has_value()) {
            createBtn = FindDeepControlByNameUia(hwnd, {"create", "צור"}, "", /*exactMatch=*/true, /*searchReverse=*/true);
        }
        if (!createBtn.has_value()) {
            createBtn = FindDeepControlByNameUia(hwnd, {"create", "צור"}, "Button", /*exactMatch=*/false, /*searchReverse=*/true);
        }
        if (!createBtn.has_value() || !ClickUiaNodeCenter(hwnd, *createBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? ("הקלדתי את השם \"" + intent.target + "\" אך לא מצאתי את כפתור 'Create' לסיום.")
                              : ("Typed \"" + intent.target + "\" but could not find the final 'Create' button.");
            return res;
        }

        res.ok = true;
        res.summary = intent.preferHebrew
                          ? ("✓ יצרתי שרת חדש בדיסקורד בשם \"" + intent.target + "\" דרך UI Automation.")
                          : ("✓ Created new Discord server \"" + intent.target + "\" via UI Automation.");
        return res;
    }

    if (intent.tool == "create_discord_channel") {
        bool isVoice = false;
        std::string channelName = intent.target;
        const std::string targetLower = ToLowerAscii(intent.target);
        if (targetLower.rfind("voice:", 0) == 0) {
            isVoice = true;
            channelName = Trim(intent.target.substr(6));
        } else if (targetLower.rfind("text:", 0) == 0) {
            isVoice = false;
            channelName = Trim(intent.target.substr(5));
        }
        if (channelName.empty()) {
            channelName = isVoice ? "Voice Chat" : "general";
        }

        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        std::string focusErr;
        if (!EnsureDiscordFocused(selfProcessId, intent.preferHebrew, report, onTargetWindowActive, hwnd, pid, focusErr)) {
            res.ok = false;
            res.summary = std::move(focusErr);
            return res;
        }

        // Step 1: Click "Create Channel" (+ button in sidebar, or via Server Menu fallback)
        auto createChBtn = FindDeepControlByNameUia(hwnd, {"create channel", "צור ערוץ"}, "Button", false, false);
        if (!createChBtn.has_value()) {
            if (OpenDiscordServerMenu(hwnd)) {
                ::Sleep(450);
                createChBtn = FindDeepControlByNameUia(hwnd, {"create channel", "צור ערוץ"}, "", false, true);
            }
        }
        if (!createChBtn.has_value() || !ClickUiaNodeCenter(hwnd, *createChBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את כפתור 'Create Channel' בדיסקורד (ודא שאתה בתוך שרת עם הרשאות ניהול ערוצים)."
                              : "Could not find 'Create Channel' in Discord (make sure a server with channel permissions is open).";
            return res;
        }
        report(intent.preferHebrew ? "2. פתחתי את חלון יצירת הערוץ...\n" : "2. Opened 'Create Channel' modal...\n");
        ::Sleep(650);

        // Step 2: Select Voice or Text channel type in the modal (searchReverse=true hits modal first)
        if (isVoice) {
            auto voiceOpt = FindDeepControlByNameUia(hwnd, {"voice", "קול", "ערוץ קול"}, "", /*exactMatch=*/true, /*searchReverse=*/true);
            if (!voiceOpt.has_value()) {
                voiceOpt = FindDeepControlByNameUia(hwnd, {"voice", "ערוץ קול", "קול", "קולי"}, "", /*exactMatch=*/false, /*searchReverse=*/true);
            }
            if (!voiceOpt.has_value() || !ClickUiaNodeCenter(hwnd, *voiceOpt)) {
                res.ok = false;
                res.summary = intent.preferHebrew
                                  ? "פתחתי את חלון הערוץ, אך לא מצאתי את אפשרות 'Voice' ב-UIA."
                                  : "Opened channel modal, but could not select the 'Voice' channel type.";
                return res;
            }
            report(intent.preferHebrew ? "3. בחרתי סוג ערוץ: Voice...\n" : "3. Selected channel type: Voice...\n");
        } else {
            auto textOpt = FindDeepControlByNameUia(hwnd, {"text", "טקסט", "ערוץ טקסט"}, "", /*exactMatch=*/true, /*searchReverse=*/true);
            if (!textOpt.has_value()) {
                textOpt = FindDeepControlByNameUia(hwnd, {"text", "ערוץ טקסט", "טקסט"}, "", /*exactMatch=*/false, /*searchReverse=*/true);
            }
            if (textOpt.has_value()) {
                ClickUiaNodeCenter(hwnd, *textOpt);
            }
            report(intent.preferHebrew ? "3. בחרתי סוג ערוץ: Text...\n" : "3. Selected channel type: Text...\n");
        }
        ::Sleep(250);

        // Step 3: Fill Channel Name
        auto nameBox = FindDeepControlByNameUia(hwnd, {"channel name", "שם הערוץ", "שם ערוץ", "new-channel"}, "Edit", false, true);
        if (!nameBox.has_value()) {
            nameBox = FindDeepControlByNameUia(hwnd, {}, "Edit", false, true);
        }
        if (!nameBox.has_value() || !ClickUiaNodeCenter(hwnd, *nameBox)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא הצלחתי לאתר את שדה שם הערוץ ב-UIA."
                              : "Could not locate the Channel Name input field.";
            return res;
        }
        ::Sleep(200);
        SelectAllAndClearActiveField();
        ::Sleep(150);
        std::atomic<bool> noCancel{false};
        const InputActionReceipt typed = TypeUnicodeTextScoped(hwnd, pid, channelName, noCancel);
        if (!typed.ok) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "הקלדת שם הערוץ נכשלה." : "Failed to type channel name.";
            return res;
        }
        report(intent.preferHebrew ? ("4. הקלדתי את שם הערוץ \"" + channelName + "\"...\n")
                                   : ("4. Typed channel name \"" + channelName + "\"...\n"));
        ::Sleep(300);

        // Step 4: Click Create Channel submit button
        auto submitBtn = FindDeepControlByNameUia(hwnd, {"create channel", "צור ערוץ", "create", "צור"}, "Button", true, true);
        if (!submitBtn.has_value()) {
            submitBtn = FindDeepControlByNameUia(hwnd, {"create channel", "צור ערוץ"}, "Button", false, true);
        }
        if (!submitBtn.has_value() || !ClickUiaNodeCenter(hwnd, *submitBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? ("הקלדתי \"" + channelName + "\" אך לא מצאתי את כפתור 'Create Channel' לסיום.")
                              : ("Typed \"" + channelName + "\" but could not find the final 'Create Channel' button.");
            return res;
        }

        res.ok = true;
        if (isVoice) {
            res.summary = intent.preferHebrew
                              ? ("✓ יצרתי ערוץ קול (Voice Chat) חדש בשם \"" + channelName + "\" בשרת הדיסקורד.")
                              : ("✓ Created new Discord Voice channel \"" + channelName + "\" via UI Automation.");
        } else {
            res.summary = intent.preferHebrew
                              ? ("✓ יצרתי ערוץ טקסט חדש בשם \"" + channelName + "\" בשרת הדיסקורד.")
                              : ("✓ Created new Discord Text channel \"" + channelName + "\" via UI Automation.");
        }
        return res;
    }

    if (intent.tool == "create_discord_role") {
        std::string roleName = Trim(intent.target);
        if (roleName.empty()) roleName = "Member";

        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        std::string focusErr;
        if (!EnsureDiscordFocused(selfProcessId, intent.preferHebrew, report, onTargetWindowActive, hwnd, pid, focusErr)) {
            res.ok = false;
            res.summary = std::move(focusErr);
            return res;
        }

        // Step 1: Navigate to Server Settings -> Roles (skip menu if already inside Server Settings)
        auto rolesTab = FindDeepControlByNameUia(hwnd, {"roles", "תפקידים"}, "", /*exactMatch=*/true, /*searchReverse=*/false);
        if (!rolesTab.has_value()) {
            auto settingsItem = FindDeepControlByNameUia(hwnd, {"server settings", "הגדרות שרת"}, "", false, true);
            if (!settingsItem.has_value()) {
                if (!OpenDiscordServerMenu(hwnd)) {
                    res.ok = false;
                    res.summary = intent.preferHebrew
                                      ? "לא הצלחתי לפתוח את תפריט השרת בדיסקורד (ודא שאתה בתוך שרת)."
                                      : "Could not open the Discord server menu (make sure a server is currently selected).";
                    return res;
                }
                ::Sleep(500);
                settingsItem = FindDeepControlByNameUia(hwnd, {"server settings", "הגדרות שרת"}, "", false, true);
            }
            if (!settingsItem.has_value() || !ClickUiaNodeCenter(hwnd, *settingsItem)) {
                res.ok = false;
                res.summary = intent.preferHebrew
                                  ? "פתחתי את תפריט השרת, אך לא מצאתי את 'Server Settings' (ודא שיש לך הרשאות ניהול שרת)."
                                  : "Opened server menu, but could not find 'Server Settings' (check server permissions).";
                return res;
            }
            report(intent.preferHebrew ? "2. נכנסתי להגדרות השרת (Server Settings)...\n"
                                       : "2. Opened Server Settings...\n");
            ::Sleep(700);
            rolesTab = FindDeepControlByNameUia(hwnd, {"roles", "תפקידים"}, "", /*exactMatch=*/true, /*searchReverse=*/false);
            if (!rolesTab.has_value()) {
                rolesTab = FindDeepControlByNameUia(hwnd, {"roles", "תפקידים"}, "", false, false);
            }
        }

        if (!rolesTab.has_value() || !ClickUiaNodeCenter(hwnd, *rolesTab)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את לשונית 'Roles' בהגדרות השרת."
                              : "Could not find the 'Roles' tab in Server Settings.";
            return res;
        }
        report(intent.preferHebrew ? "3. פתחתי את לשונית Roles...\n" : "3. Opened Roles tab...\n");
        ::Sleep(650);

        // Step 2: Click "Create Role"
        auto createRoleBtn = FindDeepControlByNameUia(hwnd, {"create role", "צור תפקיד"}, "Button", false, false);
        if (!createRoleBtn.has_value()) {
            createRoleBtn = FindDeepControlByNameUia(hwnd, {"create role", "צור תפקיד"}, "", false, true);
        }
        if (!createRoleBtn.has_value() || !ClickUiaNodeCenter(hwnd, *createRoleBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את כפתור 'Create Role'."
                              : "Could not find the 'Create Role' button.";
            return res;
        }
        report(intent.preferHebrew ? "4. לחצתי על 'Create Role'...\n" : "4. Clicked 'Create Role'...\n");
        ::Sleep(650);

        // Step 3: Fill Role Name
        auto roleNameBox = FindDeepControlByNameUia(hwnd, {"role name", "שם התפקיד", "new role"}, "Edit", false, true);
        if (!roleNameBox.has_value()) {
            roleNameBox = FindDeepControlByNameUia(hwnd, {}, "Edit", false, true);
        }
        if (!roleNameBox.has_value() || !ClickUiaNodeCenter(hwnd, *roleNameBox)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את שדה שם התפקיד (Role Name) ב-UIA."
                              : "Could not locate the Role Name input field.";
            return res;
        }
        ::Sleep(200);
        SelectAllAndClearActiveField();
        ::Sleep(150);
        std::atomic<bool> noCancel{false};
        const InputActionReceipt typed = TypeUnicodeTextScoped(hwnd, pid, roleName, noCancel);
        if (!typed.ok) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "הקלדת שם התפקיד נכשלה." : "Failed to type role name.";
            return res;
        }
        report(intent.preferHebrew ? ("5. הקלדתי את שם הרול \"" + roleName + "\"...\n")
                                   : ("5. Typed role name \"" + roleName + "\"...\n"));
        ::Sleep(350);

        // Step 4: Save Changes (if present) and close Server Settings
        auto saveBtn = FindDeepControlByNameUia(hwnd, {"save changes", "שמור שינויים"}, "Button", false, true);
        if (saveBtn.has_value()) {
            ClickUiaNodeCenter(hwnd, *saveBtn);
            ::Sleep(450);
        }
        auto closeBtn = FindDeepControlByNameUia(hwnd, {"close", "esc", "סגור"}, "Button", true, true);
        if (closeBtn.has_value()) {
            ClickUiaNodeCenter(hwnd, *closeBtn);
        }

        res.ok = true;
        res.summary = intent.preferHebrew
                          ? ("✓ יצרתי רול חדש בשם \"" + roleName + "\" בשרת הדיסקורד דרך UI Automation.")
                          : ("✓ Created new Discord role \"" + roleName + "\" via UI Automation.");
        return res;
    }

    if (intent.tool == "create_discord_category") {
        std::string catName = Trim(intent.target);
        if (catName.empty()) catName = "Channels";

        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        std::string focusErr;
        if (!EnsureDiscordFocused(selfProcessId, intent.preferHebrew, report, onTargetWindowActive, hwnd, pid, focusErr)) {
            res.ok = false;
            res.summary = std::move(focusErr);
            return res;
        }

        if (!OpenDiscordServerMenu(hwnd)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא הצלחתי לפתוח את תפריט השרת בדיסקורד."
                              : "Could not open the Discord server menu.";
            return res;
        }
        ::Sleep(500);

        auto createCatItem = FindDeepControlByNameUia(hwnd, {"create category", "צור קטגוריה"}, "", false, true);
        if (!createCatItem.has_value() || !ClickUiaNodeCenter(hwnd, *createCatItem)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את 'Create Category' בתפריט השרת."
                              : "Could not find 'Create Category' in the server menu.";
            return res;
        }
        report(intent.preferHebrew ? "2. פתחתי את חלון יצירת הקטגוריה...\n" : "2. Opened 'Create Category' modal...\n");
        ::Sleep(650);

        auto nameBox = FindDeepControlByNameUia(hwnd, {"category name", "שם הקטגוריה", "new category"}, "Edit", false, true);
        if (!nameBox.has_value()) {
            nameBox = FindDeepControlByNameUia(hwnd, {}, "Edit", false, true);
        }
        if (!nameBox.has_value() || !ClickUiaNodeCenter(hwnd, *nameBox)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? "לא מצאתי את שדה שם הקטגוריה."
                              : "Could not locate the Category Name input field.";
            return res;
        }
        ::Sleep(200);
        SelectAllAndClearActiveField();
        ::Sleep(150);
        std::atomic<bool> noCancel{false};
        const InputActionReceipt typed = TypeUnicodeTextScoped(hwnd, pid, catName, noCancel);
        if (!typed.ok) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "הקלדת שם הקטגוריה נכשלה." : "Failed to type category name.";
            return res;
        }
        ::Sleep(300);

        auto submitBtn = FindDeepControlByNameUia(hwnd, {"create category", "צור קטגוריה", "create", "צור"}, "Button", true, true);
        if (!submitBtn.has_value()) {
            submitBtn = FindDeepControlByNameUia(hwnd, {"create category", "צור קטגוריה"}, "Button", false, true);
        }
        if (!submitBtn.has_value() || !ClickUiaNodeCenter(hwnd, *submitBtn)) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? ("הקלדתי \"" + catName + "\" אך לא מצאתי את כפתור היצירה לסיום.")
                              : ("Typed \"" + catName + "\" but could not find the final 'Create Category' button.");
            return res;
        }

        res.ok = true;
        res.summary = intent.preferHebrew
                          ? ("✓ יצרתי קטגוריה חדשה בשם \"" + catName + "\" בשרת הדיסקורד.")
                          : ("✓ Created new Discord category \"" + catName + "\" via UI Automation.");
        return res;
    }

    auto resolveTargetWindow = [&](std::uint64_t& outHwnd, std::uint32_t& outPid, RectPx& outRect, std::string& outTitle) -> bool {
        const auto windows = EnumerateEligibleWindows(selfProcessId, 20);
        for (const auto& w : windows) {
            if (intent.targetHwnd != 0 && w.hwnd == intent.targetHwnd) {
                outHwnd = w.hwnd;
                outPid = w.pid;
                outRect = w.rectPx;
                outTitle = w.title;
                return true;
            }
        }
        if (!windows.empty()) {
            outHwnd = windows.front().hwnd;
            outPid = windows.front().pid;
            outRect = windows.front().rectPx;
            outTitle = windows.front().title;
            return true;
        }
        return false;
    };

    if (intent.tool == "observe_screen") {
        const auto ctx = CaptureActiveScreenContext(selfProcessId, intent.targetHwnd);
        if (!ctx.ok) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא מצאתי חלון פעיל לצפייה." : "No active window found to observe.";
            return res;
        }
        if (onTargetWindowActive) {
            onTargetWindowActive(ctx.hwnd);
        }
        res.ok = true;
        res.summary = ctx.uiaSummaryText;
        return res;
    }

    if (intent.tool == "click_control") {
        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        RectPx rect{};
        std::string title;
        if (!resolveTargetWindow(hwnd, pid, rect, title)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא נמצא חלון יעד פעיל ללחיצה." : "No active target window found.";
            return res;
        }
        if (onTargetWindowActive) {
            onTargetWindowActive(hwnd);
        }
        FocusWindowSafely(hwnd, pid);
        ::Sleep(180);
        auto node = FindDeepControlByNameUia(hwnd, {intent.target}, "", /*exactMatch=*/true, /*searchReverse=*/true);
        if (!node.has_value()) {
            node = FindDeepControlByNameUia(hwnd, {intent.target}, "", /*exactMatch=*/false, /*searchReverse=*/false);
        }
        if (!node.has_value()) {
            res.ok = false;
            res.summary = intent.preferHebrew
                              ? ("לא מצאתי את הרכיב \"" + intent.target + "\" בחלון \"" + title + "\".")
                              : ("Could not find control \"" + intent.target + "\" in \"" + title + "\".");
            return res;
        }
        if (!ClickUiaNodeCenter(hwnd, *node)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "הלחיצה על הרכיב נחסמה." : "Click on control was blocked.";
            return res;
        }
        res.ok = true;
        res.summary = intent.preferHebrew
                          ? ("✓ הזזתי עכבר ולחצתי על \"" + node->name + "\" ב-" + title + ".")
                          : ("✓ Glided mouse & clicked \"" + node->name + "\" in " + title + ".");
        return res;
    }

    if (intent.tool == "click_at") {
        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        RectPx rect{};
        std::string title;
        if (!resolveTargetWindow(hwnd, pid, rect, title)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא נמצא חלון יעד פעיל ללחיצה." : "No active target window found.";
            return res;
        }
        const std::size_t comma = intent.target.find(',');
        if (comma == std::string::npos) {
            res.ok = false;
            res.summary = "Invalid coordinates (expected x,y).";
            return res;
        }
        std::int32_t x = 0;
        std::int32_t y = 0;
        try {
            x = std::stoi(Trim(intent.target.substr(0, comma)));
            y = std::stoi(Trim(intent.target.substr(comma + 1)));
        } catch (...) {
            res.ok = false;
            res.summary = "Failed to parse click_at coordinates.";
            return res;
        }
        if (onTargetWindowActive) {
            onTargetWindowActive(hwnd);
        }
        FocusWindowSafely(hwnd, pid);
        ::Sleep(160);
        std::atomic<bool> noCancel{false};
        const auto click = ClickPointScoped(hwnd, rect, x, y, noCancel);
        res.ok = click.ok;
        res.summary = click.ok
                          ? (intent.preferHebrew ? ("✓ לחצתי עם העכבר ב-(" + std::to_string(x) + "," + std::to_string(y) + ").")
                                                 : ("✓ Clicked at (" + std::to_string(x) + "," + std::to_string(y) + ")."))
                          : ("Failed to click: " + click.errorDetail);
        return res;
    }

    if (intent.tool == "type_text") {
        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        RectPx rect{};
        std::string title;
        if (!resolveTargetWindow(hwnd, pid, rect, title)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא נמצא חלון יעד פעיל להקלדה." : "No active target window found.";
            return res;
        }
        if (onTargetWindowActive) {
            onTargetWindowActive(hwnd);
        }
        FocusWindowSafely(hwnd, pid);
        ::Sleep(160);
        std::atomic<bool> noCancel{false};
        const auto typed = TypeUnicodeTextScoped(hwnd, pid, intent.target, noCancel);
        res.ok = typed.ok;
        res.summary = typed.ok
                          ? (intent.preferHebrew ? ("✓ הקלדתי \"" + intent.target + "\" בחלון " + title + ".")
                                                 : ("✓ Typed \"" + intent.target + "\" in " + title + "."))
                          : ("Failed to type text: " + typed.errorDetail);
        return res;
    }

    if (intent.tool == "press_key") {
        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        RectPx rect{};
        std::string title;
        if (!resolveTargetWindow(hwnd, pid, rect, title)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא נמצא חלון יעד פעיל." : "No active target window found.";
            return res;
        }
        if (onTargetWindowActive) {
            onTargetWindowActive(hwnd);
        }
        FocusWindowSafely(hwnd, pid);
        ::Sleep(140);

        const std::string k = ToLowerAscii(Trim(intent.target));
        WORD vk = 0;
        bool withCtrl = false;
        if (k == "enter" || k == "return") vk = VK_RETURN;
        else if (k == "tab") vk = VK_TAB;
        else if (k == "escape" || k == "esc") vk = VK_ESCAPE;
        else if (k == "backspace") vk = VK_BACK;
        else if (k == "space") vk = VK_SPACE;
        else if (k == "up") vk = VK_UP;
        else if (k == "down") vk = VK_DOWN;
        else if (k == "left") vk = VK_LEFT;
        else if (k == "right") vk = VK_RIGHT;
        else if (k == "ctrl+a") { withCtrl = true; vk = 'A'; }
        else if (k == "ctrl+c") { withCtrl = true; vk = 'C'; }
        else if (k == "ctrl+v") { withCtrl = true; vk = 'V'; }
        else if (k == "ctrl+z") { withCtrl = true; vk = 'Z'; }

        if (vk == 0) {
            res.ok = false;
            res.summary = "Unsupported key: " + intent.target;
            return res;
        }
        std::vector<INPUT> seq;
        if (withCtrl) {
            INPUT d{}; d.type = INPUT_KEYBOARD; d.ki.wVk = VK_CONTROL; seq.push_back(d);
        }
        { INPUT d{}; d.type = INPUT_KEYBOARD; d.ki.wVk = vk; seq.push_back(d); }
        { INPUT u{}; u.type = INPUT_KEYBOARD; u.ki.wVk = vk; u.ki.dwFlags = KEYEVENTF_KEYUP; seq.push_back(u); }
        if (withCtrl) {
            INPUT u{}; u.type = INPUT_KEYBOARD; u.ki.wVk = VK_CONTROL; u.ki.dwFlags = KEYEVENTF_KEYUP; seq.push_back(u);
        }
        const UINT sent = ::SendInput(static_cast<UINT>(seq.size()), seq.data(), sizeof(INPUT));
        res.ok = (sent == seq.size());
        res.summary = res.ok
                          ? (intent.preferHebrew ? ("✓ לחצתי על " + intent.target + ".") : ("✓ Pressed " + intent.target + "."))
                          : "SendInput failed.";
        return res;
    }

    if (intent.tool == "scroll_window") {
        std::uint64_t hwnd = 0;
        std::uint32_t pid = 0;
        RectPx rect{};
        std::string title;
        if (!resolveTargetWindow(hwnd, pid, rect, title)) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא נמצא חלון יעד פעיל לגלילה." : "No active target window found.";
            return res;
        }
        if (onTargetWindowActive) {
            onTargetWindowActive(hwnd);
        }
        FocusWindowSafely(hwnd, pid);
        ::Sleep(140);
        const std::string dir = ToLowerAscii(Trim(intent.target));
        const std::int32_t delta = (dir.find("up") != std::string::npos) ? 360 : -360;
        std::atomic<bool> noCancel{false};
        const auto scrolled = ScrollWindowScoped(hwnd, rect, delta, noCancel);
        res.ok = scrolled.ok;
        res.summary = scrolled.ok
                          ? (intent.preferHebrew ? "✓ גללתי את החלון." : "✓ Scrolled active window.")
                          : ("Failed to scroll: " + scrolled.errorDetail);
        return res;
    }

    if (intent.tool == "open_url") {
        if (intent.target.rfind("https://", 0) != 0) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "נחסמה פתיחת כתובת שאינה HTTPS." : "Refused non-HTTPS URL.";
            return res;
        }
        const std::wstring urlW = Utf8ToWide(intent.target);
        const auto h = reinterpret_cast<std::intptr_t>(
            ::ShellExecuteW(nullptr, L"open", urlW.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        res.ok = (h > 32);
        res.summary = res.ok
                          ? (intent.preferHebrew ? ("✓ פתחתי בדפדפן את " + intent.target)
                                                 : ("✓ Opened " + intent.target + " in your default browser."))
                          : (intent.preferHebrew ? ("לא הצלחתי לפתוח את " + intent.target)
                                                 : ("Failed to open " + intent.target));
        return res;
    }

    if (intent.tool == "open_app") {
        const std::string app = ToLowerAscii(intent.target);
        if (app.empty()) {
            res.ok = false;
            res.summary = intent.preferHebrew ? "לא צוין שם אפליקציה." : "No application name specified.";
            return res;
        }

        auto pollAndNotifyLaunchedHwnd = [&](const std::string& appKey) {
            std::uint64_t launchedHwnd = 0;
            std::string launchedTitle;
            for (int attempt = 0; attempt < 15 && launchedHwnd == 0; ++attempt) {
                ::Sleep(140);
                FocusExistingWindowForApp(appKey, selfProcessId, launchedTitle, &launchedHwnd, nullptr);
            }
            if (launchedHwnd != 0 && onTargetWindowActive) {
                onTargetWindowActive(launchedHwnd);
            }
        };

        // 1. If already running, bring existing window straight to the front.
        std::string existingTitle;
        std::uint64_t existingHwnd = 0;
        if (FocusExistingWindowForApp(app, selfProcessId, existingTitle, &existingHwnd, nullptr)) {
            if (existingHwnd != 0 && onTargetWindowActive) {
                onTargetWindowActive(existingHwnd);
            }
            res.ok = true;
            res.summary = intent.preferHebrew
                              ? ("✓ העברתי את " + existingTitle + " לקדמת המסך.")
                              : ("✓ Focused running window: " + existingTitle + ".");
            return res;
        }

        // 2. Discord standard Windows launcher (%LOCALAPPDATA%\Discord\Update.exe --processStart Discord.exe)
        if (app == "discord") {
            wchar_t* localAppData = nullptr;
            std::size_t len = 0;
            if (_wdupenv_s(&localAppData, &len, L"LOCALAPPDATA") == 0 && localAppData != nullptr) {
                const std::filesystem::path updater = std::filesystem::path(localAppData) / L"Discord" / L"Update.exe";
                std::free(localAppData);
                std::error_code ec;
                if (std::filesystem::exists(updater, ec)) {
                    const auto h = reinterpret_cast<std::intptr_t>(::ShellExecuteW(
                        nullptr, L"open", updater.c_str(), L"--processStart Discord.exe", nullptr, SW_SHOWNORMAL));
                    if (h > 32) {
                        pollAndNotifyLaunchedHwnd(app);
                        res.ok = true;
                        res.summary = intent.preferHebrew
                                          ? "✓ הפעלתי את Discord (אומת דרך התקנת Windows המקומית)."
                                          : "✓ Launched Discord from local Windows installation.";
                        return res;
                    }
                }
            }
        }

        // 3. Search Windows Start Menu shortcuts (.lnk)
        const auto lnkPath = FindStartMenuShortcut(app);
        if (!lnkPath.empty()) {
            const auto h = reinterpret_cast<std::intptr_t>(
                ::ShellExecuteW(nullptr, L"open", lnkPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
            if (h > 32) {
                pollAndNotifyLaunchedHwnd(app);
                const std::string display = winrt::to_string(lnkPath.stem().wstring());
                res.ok = true;
                res.summary = intent.preferHebrew
                                  ? ("✓ פתחתי את " + display + " מתפריט ההתחל.")
                                  : ("✓ Launched " + display + " from Windows Start Menu.");
                return res;
            }
        }

        // 4. Built-in Windows URI / executable allowlist
        if (app == "ms-settings:" || app == "notepad" || app == "calc" || app == "mspaint" ||
            app == "explorer" || app == "wt" || app == "msedge" || app == "chrome" || app == "code") {
            const std::wstring targetW = Utf8ToWide(app);
            const auto h = reinterpret_cast<std::intptr_t>(
                ::ShellExecuteW(nullptr, L"open", targetW.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
            if (h > 32) {
                pollAndNotifyLaunchedHwnd(app);
                res.ok = true;
                res.summary = intent.preferHebrew
                                  ? ("✓ פתחתי את " + app + ".")
                                  : ("✓ Launched " + app + ".");
                return res;
            }
        }

        res.ok = false;
        res.summary = intent.preferHebrew
                          ? ("לא מצאתי התקנה מקומית של \"" + intent.target + "\" ב-Windows.")
                          : ("Could not find a local Windows installation for \"" + intent.target + "\".");
        return res;
    }

    res.handled = false;
    return res;
}

}  // namespace klyro::core
