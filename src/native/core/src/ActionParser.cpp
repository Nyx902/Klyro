#include "klyro/core/ActionParser.h"

// Adapted cleanly from bytedance/UI-TARS-desktop (commit 3ac2cb8d946d78d5ff92ad17b318eaafa18c178c, Apache-2.0):
// - multimodal/gui-agent/shared/src/utils/coordinateNormalizer.ts
// - multimodal/gui-agent/action-parser/src/{actionParser,ActionParserHelper,FomatParsers}.ts

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/base.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>

namespace klyro::core {
namespace {

using winrt::Windows::Data::Json::IJsonValue;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

std::string TrimCopy(std::string_view sv) {
    std::size_t s = 0;
    std::size_t e = sv.size();
    while (s < e && std::isspace(static_cast<unsigned char>(sv[s]))) ++s;
    while (e > s && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(s, e - s));
}

std::string ToLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

std::string UnescapeStringLiteral(std::string_view raw) {
    std::string trimmed = TrimCopy(raw);
    if (trimmed.size() >= 2 &&
        ((trimmed.front() == '\'' && trimmed.back() == '\'') ||
         (trimmed.front() == '"' && trimmed.back() == '"'))) {
        trimmed = trimmed.substr(1, trimmed.size() - 2);
    }
    std::string out;
    out.reserve(trimmed.size());
    for (std::size_t i = 0; i < trimmed.size(); ++i) {
        if (trimmed[i] == '\\' && i + 1 < trimmed.size()) {
            const char next = trimmed[i + 1];
            if (next == 'n') { out.push_back('\n'); ++i; continue; }
            if (next == 'r') { out.push_back('\r'); ++i; continue; }
            if (next == 't') { out.push_back('\t'); ++i; continue; }
            if (next == '\'' || next == '"' || next == '\\') { out.push_back(next); ++i; continue; }
        }
        out.push_back(trimmed[i]);
    }
    return out;
}

std::optional<std::string> ExtractTagContent(std::string_view text, std::string_view openTag, std::string_view closeTag) {
    const std::string lower = ToLowerAscii(text);
    const std::string openLower = ToLowerAscii(openTag);
    const std::string closeLower = ToLowerAscii(closeTag);
    const std::size_t start = lower.find(openLower);
    if (start == std::string::npos) return std::nullopt;
    const std::size_t bodyStart = start + openTag.size();
    const std::size_t end = lower.find(closeLower, bodyStart);
    if (end == std::string::npos || end < bodyStart) return std::nullopt;
    return TrimCopy(text.substr(bodyStart, end - bodyStart));
}

std::string JsonStringField(const JsonObject& obj, std::wstring_view key) {
    if (!obj.HasKey(key)) return {};
    const IJsonValue val = obj.Lookup(key);
    if (val.ValueType() == JsonValueType::String) {
        return winrt::to_string(val.GetString());
    }
    if (val.ValueType() == JsonValueType::Number) {
        std::ostringstream oss;
        oss << val.GetNumber();
        return oss.str();
    }
    return {};
}

int JsonIntField(const JsonObject& obj, std::wstring_view key, int fallback) {
    if (!obj.HasKey(key)) return fallback;
    const IJsonValue val = obj.Lookup(key);
    if (val.ValueType() == JsonValueType::Number) {
        return static_cast<int>(std::lround(val.GetNumber()));
    }
    if (val.ValueType() == JsonValueType::String) {
        const std::string s = winrt::to_string(val.GetString());
        char* endp = nullptr;
        const long parsed = std::strtol(s.c_str(), &endp, 10);
        if (endp != s.c_str()) return static_cast<int>(parsed);
    }
    return fallback;
}

// Parses "key=value, key2='val2'" inside an Action invocation argument list.
std::map<std::string, std::string> ParseCallArguments(std::string_view argsText) {
    std::map<std::string, std::string> args;
    std::size_t i = 0;
    const std::size_t n = argsText.size();
    while (i < n) {
        while (i < n && (std::isspace(static_cast<unsigned char>(argsText[i])) || argsText[i] == ',')) ++i;
        if (i >= n) break;

        const std::size_t eq = argsText.find('=', i);
        if (eq == std::string::npos) {
            // Bare positional string/number if provided.
            args["value"] = UnescapeStringLiteral(argsText.substr(i));
            break;
        }
        const std::string key = ToLowerAscii(TrimCopy(argsText.substr(i, eq - i)));
        i = eq + 1;
        while (i < n && std::isspace(static_cast<unsigned char>(argsText[i]))) ++i;

        std::string val;
        if (i < n && (argsText[i] == '\'' || argsText[i] == '"')) {
            const char quote = argsText[i++];
            const std::size_t start = i;
            bool escaped = false;
            while (i < n) {
                if (escaped) {
                    escaped = false;
                } else if (argsText[i] == '\\') {
                    escaped = true;
                } else if (argsText[i] == quote) {
                    break;
                }
                ++i;
            }
            val = UnescapeStringLiteral(argsText.substr(start, i - start));
            if (i < n && argsText[i] == quote) ++i;
        } else {
            int depth = 0;
            const std::size_t start = i;
            while (i < n) {
                const char ch = argsText[i];
                if (ch == '(' || ch == '[' || ch == '{' || ch == '<') ++depth;
                else if ((ch == ')' || ch == ']' || ch == '}' || ch == '>') && depth > 0) --depth;
                else if (ch == ',' && depth == 0) break;
                ++i;
            }
            val = UnescapeStringLiteral(argsText.substr(start, i - start));
        }

        if (!key.empty()) {
            args[key] = std::move(val);
        }
    }
    return args;
}

void PopulateActionFieldsFromMap(
    ParsedToolAction& action,
    const std::map<std::string, std::string>& kv,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) {
    auto get = [&](std::initializer_list<const char*> keys) -> std::string {
        for (const char* k : keys) {
            auto it = kv.find(k);
            if (it != kv.end() && !it->second.empty()) return it->second;
        }
        return {};
    };

    const std::string startBox = get({"start_box", "point", "coordinate", "box", "start_point"});
    if (!startBox.empty()) {
        if (auto coord = ParsePointOrBoxString(startBox, geom, coordBasisX, coordBasisY)) {
            action.start = *coord;
        }
    } else if (kv.count("x") && kv.count("y")) {
        const std::string xy = kv.at("x") + " " + kv.at("y");
        if (auto coord = ParsePointOrBoxString(xy, geom, coordBasisX, coordBasisY)) {
            action.start = *coord;
        }
    }

    const std::string endBox = get({"end_box", "end_point", "to"});
    if (!endBox.empty()) {
        if (auto coord = ParsePointOrBoxString(endBox, geom, coordBasisX, coordBasisY)) {
            action.end = *coord;
        }
    }

    action.content = get({"content", "text", "value", "url"});
    action.key = get({"key", "hotkey", "keys", "comb"});
    action.direction = ToLowerAscii(get({"direction", "dir"}));
    action.target = get({"target", "app", "window", "name", "control", "path"});
    action.extra = get({"extra", "state", "args", "role"});

    const std::string somStr = get({"som_id", "element_id", "id"});
    if (!somStr.empty()) {
        char* endp = nullptr;
        const long v = std::strtol(somStr.c_str(), &endp, 10);
        if (endp != somStr.c_str()) action.somId = static_cast<int>(v);
    }

    const std::string amtStr = get({"amount", "delta", "seconds", "wait"});
    if (!amtStr.empty()) {
        char* endp = nullptr;
        const long v = std::strtol(amtStr.c_str(), &endp, 10);
        if (endp != amtStr.c_str()) action.amount = static_cast<int>(v);
    }
}

std::vector<std::string> ExtractActionCallLines(std::string_view actionSection) {
    std::vector<std::string> calls;
    std::string current;
    int parenDepth = 0;
    bool inSingle = false;
    bool inDouble = false;
    bool escaped = false;

    for (std::size_t i = 0; i < actionSection.size(); ++i) {
        const char ch = actionSection[i];
        current.push_back(ch);

        if (escaped) {
            escaped = false;
            continue;
        }
        if (ch == '\\' && (inSingle || inDouble)) {
            escaped = true;
            continue;
        }
        if (ch == '\'' && !inDouble) inSingle = !inSingle;
        else if (ch == '"' && !inSingle) inDouble = !inDouble;
        else if (!inSingle && !inDouble) {
            if (ch == '(') ++parenDepth;
            else if (ch == ')' && parenDepth > 0) {
                --parenDepth;
                if (parenDepth == 0) {
                    const std::string trimmed = TrimCopy(current);
                    if (!trimmed.empty()) calls.push_back(trimmed);
                    current.clear();
                }
            } else if ((ch == '\n' || ch == '\r') && parenDepth == 0) {
                const std::string trimmed = TrimCopy(current);
                if (!trimmed.empty() && trimmed.find('(') != std::string::npos) {
                    calls.push_back(trimmed);
                }
                current.clear();
            }
        }
    }
    const std::string rem = TrimCopy(current);
    if (!rem.empty() && rem.find('(') != std::string::npos) {
        calls.push_back(rem);
    }
    return calls;
}

std::optional<ParsedToolAction> ParseSingleActionCallString(
    std::string_view callStr,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) {
    const std::string trimmed = TrimCopy(callStr);
    const std::size_t openParen = trimmed.find('(');
    const std::size_t closeParen = trimmed.rfind(')');
    if (openParen == std::string::npos || closeParen == std::string::npos || closeParen < openParen) {
        return std::nullopt;
    }

    const std::string fnName = TrimCopy(trimmed.substr(0, openParen));
    if (fnName.empty()) return std::nullopt;

    ParsedToolAction act{};
    act.rawToolName = fnName;
    act.type = NormalizeActionTypeName(fnName);
    act.rawActionStr = trimmed;

    const std::string inner = trimmed.substr(openParen + 1, closeParen - openParen - 1);
    const auto kv = ParseCallArguments(inner);
    PopulateActionFieldsFromMap(act, kv, geom, coordBasisX, coordBasisY);
    return act;
}

std::vector<ParsedToolAction> ParseXmlSeedToolCalls(
    std::string_view replyUtf8,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) {
    std::vector<ParsedToolAction> out;
    const std::string lower = ToLowerAscii(replyUtf8);
    std::size_t pos = 0;

    while (pos < lower.size()) {
        std::size_t startTag = lower.find("<seed:tool_call>", pos);
        std::size_t openLen = 16;
        std::string closeTag = "</seed:tool_call>";
        if (startTag == std::string::npos) {
            startTag = lower.find("<tool_call>", pos);
            openLen = 11;
            closeTag = "</tool_call>";
        }
        if (startTag == std::string::npos) break;

        const std::size_t bodyStart = startTag + openLen;
        const std::size_t endTag = lower.find(closeTag, bodyStart);
        if (endTag == std::string::npos) break;

        const std::string body = TrimCopy(replyUtf8.substr(bodyStart, endTag - bodyStart));
        pos = endTag + closeTag.size();

        if (!body.empty() && body.front() == '{') {
            if (auto parsed = ParseFunctionCallJson(body, geom, coordBasisX, coordBasisY)) {
                parsed->fromXml = true;
                out.push_back(std::move(*parsed));
            }
            continue;
        }

        // Parse `<function=name> <parameter=k>v</parameter> ... </function>`
        const std::string bodyLower = ToLowerAscii(body);
        std::size_t fnIdx = 0;
        while ((fnIdx = bodyLower.find("<function=", fnIdx)) != std::string::npos) {
            const std::size_t nameStart = fnIdx + 10;
            const std::size_t gt = bodyLower.find('>', nameStart);
            if (gt == std::string::npos) break;
            const std::string fnName = TrimCopy(body.substr(nameStart, gt - nameStart));
            std::size_t fnEnd = bodyLower.find("</function>", gt + 1);
            if (fnEnd == std::string::npos) fnEnd = body.size();
            const std::string fnBody = body.substr(gt + 1, fnEnd - (gt + 1));
            const std::string fnBodyLower = ToLowerAscii(fnBody);

            std::map<std::string, std::string> kv;
            std::size_t pIdx = 0;
            while ((pIdx = fnBodyLower.find("<parameter=", pIdx)) != std::string::npos) {
                const std::size_t pNameStart = pIdx + 11;
                const std::size_t pGt = fnBodyLower.find('>', pNameStart);
                if (pGt == std::string::npos) break;
                const std::string pName = ToLowerAscii(TrimCopy(fnBody.substr(pNameStart, pGt - pNameStart)));
                const std::size_t pEnd = fnBodyLower.find("</parameter>", pGt + 1);
                if (pEnd == std::string::npos) break;
                kv[pName] = TrimCopy(fnBody.substr(pGt + 1, pEnd - (pGt + 1)));
                pIdx = pEnd + 12;
            }

            if (!fnName.empty()) {
                ParsedToolAction act{};
                act.rawToolName = fnName;
                act.type = NormalizeActionTypeName(fnName);
                act.rawActionStr = body;
                act.fromXml = true;
                PopulateActionFieldsFromMap(act, kv, geom, coordBasisX, coordBasisY);
                out.push_back(std::move(act));
            }
            fnIdx = fnEnd + 11;
        }
    }

    return out;
}

}  // namespace

std::pair<int, int> SmartResizeDimensions(
    int width,
    int height,
    int factor,
    int minPixels,
    int maxPixels) noexcept {
    if (width <= 0 || height <= 0 || factor <= 0) {
        return {std::max(1, width), std::max(1, height)};
    }
    auto roundByFactor = [factor](double v) -> int {
        return static_cast<int>(std::lround(v / static_cast<double>(factor))) * factor;
    };
    auto floorByFactor = [factor](double v) -> int {
        return static_cast<int>(std::floor(v / static_cast<double>(factor))) * factor;
    };
    auto ceilByFactor = [factor](double v) -> int {
        return static_cast<int>(std::ceil(v / static_cast<double>(factor))) * factor;
    };

    int hBar = std::max(factor, roundByFactor(static_cast<double>(height)));
    int wBar = std::max(factor, roundByFactor(static_cast<double>(width)));
    const double pixels = static_cast<double>(hBar) * static_cast<double>(wBar);
    if (pixels > static_cast<double>(maxPixels)) {
        const double beta = std::sqrt((static_cast<double>(height) * static_cast<double>(width)) /
                                      static_cast<double>(maxPixels));
        hBar = std::max(factor, floorByFactor(static_cast<double>(height) / beta));
        wBar = std::max(factor, floorByFactor(static_cast<double>(width) / beta));
    } else if (pixels < static_cast<double>(minPixels)) {
        const double beta = std::sqrt(static_cast<double>(minPixels) /
                                      (static_cast<double>(height) * static_cast<double>(width)));
        hBar = ceilByFactor(static_cast<double>(height) * beta);
        wBar = ceilByFactor(static_cast<double>(width) * beta);
    }
    return {wBar, hBar};
}

ScreenCoordinate MapRawPointToScreen(
    double rawX1,
    double rawY1,
    std::optional<double> rawX2,
    std::optional<double> rawY2,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) noexcept {
    ScreenCoordinate coord{};
    coord.hasCoords = true;
    coord.rawX1 = rawX1;
    coord.rawY1 = rawY1;
    coord.isBox = rawX2.has_value() && rawY2.has_value() &&
                  (*rawX2 != rawX1 || *rawY2 != rawY1);
    coord.rawX2 = rawX2.value_or(rawX1);
    coord.rawY2 = rawY2.value_or(rawY1);

    const double centerX = (coord.rawX1 + coord.rawX2) * 0.5;
    const double centerY = (coord.rawY1 + coord.rawY2) * 0.5;
    const double denomX = (coordBasisX > 0.0) ? coordBasisX : 1000.0;
    const double denomY = (coordBasisY > 0.0) ? coordBasisY : 1000.0;

    coord.normX = std::clamp(centerX / denomX, 0.0, 1.0);
    coord.normY = std::clamp(centerY / denomY, 0.0, 1.0);

    if (geom.physicalWidth > 0 && geom.physicalHeight > 0) {
        const int relX = static_cast<int>(std::lround(coord.normX * static_cast<double>(geom.physicalWidth)));
        const int relY = static_cast<int>(std::lround(coord.normY * static_cast<double>(geom.physicalHeight)));
        coord.pixelX = geom.originX + std::clamp(relX, 0, geom.physicalWidth - 1);
        coord.pixelY = geom.originY + std::clamp(relY, 0, geom.physicalHeight - 1);
    } else {
        coord.pixelX = static_cast<int>(std::lround(centerX));
        coord.pixelY = static_cast<int>(std::lround(centerY));
    }
    return coord;
}

std::optional<ScreenCoordinate> ParsePointOrBoxString(
    std::string_view text,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) noexcept {
    std::string body = TrimCopy(text);
    if (body.empty()) return std::nullopt;

    if (auto p = ExtractTagContent(body, "<point>", "</point>")) {
        body = *p;
    } else if (auto b = ExtractTagContent(body, "<bbox>", "</bbox>")) {
        body = *b;
    }

    // Extract floats in order from any delimiters (`()`, `[]`, `,`, whitespace).
    std::vector<double> nums;
    std::size_t i = 0;
    while (i < body.size()) {
        const char ch = body[i];
        if ((ch >= '0' && ch <= '9') || ch == '-' || ch == '+') {
            char* endp = nullptr;
            const double val = std::strtod(body.c_str() + i, &endp);
            if (endp != body.c_str() + i && std::isfinite(val)) {
                nums.push_back(val);
                i = static_cast<std::size_t>(endp - body.c_str());
                continue;
            }
        }
        ++i;
    }

    if (nums.size() < 2) {
        return std::nullopt;
    }
    if (nums.size() >= 4) {
        return MapRawPointToScreen(nums[0], nums[1], nums[2], nums[3], geom, coordBasisX, coordBasisY);
    }
    return MapRawPointToScreen(nums[0], nums[1], std::nullopt, std::nullopt, geom, coordBasisX, coordBasisY);
}

std::string NormalizeActionTypeName(std::string_view rawName) {
    const std::string lower = ToLowerAscii(TrimCopy(rawName));
    if (lower == "left_single" || lower == "left_click" || lower == "click" || lower == "click_at") {
        return "click";
    }
    if (lower == "left_double" || lower == "left_double_click" || lower == "double_click") {
        return "double_click";
    }
    if (lower == "right_single" || lower == "right_click") {
        return "right_click";
    }
    if (lower == "middle_click") return "middle_click";
    if (lower == "mouse_down" || lower == "left_down") return "left_down";
    if (lower == "mouse_up" || lower == "left_up") return "left_up";
    if (lower == "move" || lower == "move_to" || lower == "mouse_move") return "move";
    if (lower == "drag" || lower == "left_drag" || lower == "select") return "drag";
    if (lower == "type" || lower == "type_text") return "type";
    if (lower == "hotkey" || lower == "press_hotkey" || lower == "press_key" || lower == "key_press") {
        return "hotkey";
    }
    if (lower == "scroll" || lower == "scroll_window") return "scroll";
    if (lower == "wait" || lower == "sleep") return "wait";
    if (lower == "finished" || lower == "finish" || lower == "done") return "finished";
    return lower;
}

std::optional<ParsedToolAction> ParseFunctionCallJson(
    std::string_view jsonUtf8,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) {
    JsonObject root{nullptr};
    if (!JsonObject::TryParse(winrt::to_hstring(jsonUtf8), root)) {
        return std::nullopt;
    }
    std::string fnName = JsonStringField(root, L"name");
    if (fnName.empty() && root.HasKey(L"function") &&
        root.Lookup(L"function").ValueType() == JsonValueType::Object) {
        fnName = JsonStringField(root.GetNamedObject(L"function"), L"name");
    }
    if (fnName.empty()) {
        fnName = JsonStringField(root, L"tool");
    }
    if (fnName.empty()) return std::nullopt;

    JsonObject argsObj{nullptr};
    std::string rawArgsJson;
    auto inspectArgsValue = [&](IJsonValue argsVal) {
        if (argsVal.ValueType() == JsonValueType::Object) {
            argsObj = argsVal.GetObject();
            rawArgsJson = winrt::to_string(argsObj.Stringify());
        } else if (argsVal.ValueType() == JsonValueType::String) {
            rawArgsJson = winrt::to_string(argsVal.GetString());
            JsonObject::TryParse(winrt::to_hstring(rawArgsJson), argsObj);
        }
    };

    if (root.HasKey(L"arguments")) {
        inspectArgsValue(root.Lookup(L"arguments"));
    } else if (root.HasKey(L"function") && root.Lookup(L"function").ValueType() == JsonValueType::Object) {
        JsonObject fnObj = root.GetNamedObject(L"function");
        if (fnObj.HasKey(L"arguments")) {
            inspectArgsValue(fnObj.Lookup(L"arguments"));
        }
    } else {
        argsObj = root;
        rawArgsJson = std::string(jsonUtf8);
    }

    ParsedToolAction act{};
    act.rawToolName = fnName;
    act.type = NormalizeActionTypeName(fnName);
    act.argumentsJson = std::move(rawArgsJson);
    act.fromNativeToolCall = true;

    if (argsObj != nullptr) {
        std::map<std::string, std::string> kv;
        for (const auto& pair : argsObj) {
            const std::string k = ToLowerAscii(winrt::to_string(pair.Key()));
            const IJsonValue v = pair.Value();
            if (v.ValueType() == JsonValueType::String) {
                kv[k] = winrt::to_string(v.GetString());
            } else if (v.ValueType() == JsonValueType::Number) {
                std::ostringstream oss;
                oss << v.GetNumber();
                kv[k] = oss.str();
            } else if (v.ValueType() == JsonValueType::Boolean) {
                kv[k] = v.GetBoolean() ? "true" : "false";
            }
        }
        PopulateActionFieldsFromMap(act, kv, geom, coordBasisX, coordBasisY);
    }
    return act;
}

ParseActionResult ParseModelActions(
    std::string_view replyUtf8,
    const CaptureFrameGeometry& geom,
    double coordBasisX,
    double coordBasisY) {
    ParseActionResult result{};
    const std::string trimmed = TrimCopy(replyUtf8);
    if (trimmed.empty()) return result;

    if (auto t = ExtractTagContent(trimmed, "<think>", "</think>")) {
        result.thought = *t;
    } else if (auto t2 = ExtractTagContent(trimmed, "<thinkt>", "</thinkt>")) {
        result.thought = *t2;
    } else if (auto t3 = ExtractTagContent(trimmed, "<thought>", "</thought>")) {
        result.thought = *t3;
    }

    if (auto ans = ExtractTagContent(trimmed, "<answer>", "</answer>")) {
        result.hasTerminalAnswer = true;
        result.answerText = *ans;
        ParsedToolAction fin{};
        fin.type = "finished";
        fin.rawToolName = "finished";
        fin.content = *ans;
        fin.rawActionStr = "finished(content='" + *ans + "')";
        result.actions.push_back(std::move(fin));
        return result;
    }

    // 1. Check [[KLYRO_ACTION:{...}]] structured blocks (can appear anywhere in response).
    {
        constexpr std::string_view kPrefix = "[[KLYRO_ACTION:";
        std::size_t pos = 0;
        while ((pos = trimmed.find(kPrefix, pos)) != std::string::npos) {
            const std::size_t jsonStart = pos + kPrefix.size();
            const std::size_t close = trimmed.find("]]", jsonStart);
            if (close == std::string::npos) break;
            const std::string jsonStr = TrimCopy(trimmed.substr(jsonStart, close - jsonStart));
            if (auto act = ParseFunctionCallJson(jsonStr, geom, coordBasisX, coordBasisY)) {
                act->fromNativeToolCall = false;
                act->fromKlyroTag = true;
                act->rawActionStr = trimmed.substr(pos, (close + 2) - pos);
                if (!act->start.hasCoords && act->rawToolName == "click_at" && !act->target.empty()) {
                    if (auto coord = ParsePointOrBoxString(act->target, geom, coordBasisX, coordBasisY)) {
                        act->start = *coord;
                    }
                }
                result.actions.push_back(std::move(*act));
            }
            pos = close + 2;
        }
        if (!result.actions.empty()) {
            return result;
        }
    }

    // 2. Check XML <seed:tool_call> or <tool_call>.
    {
        auto xmlActions = ParseXmlSeedToolCalls(trimmed, geom, coordBasisX, coordBasisY);
        if (!xmlActions.empty()) {
            result.actions = std::move(xmlActions);
            return result;
        }
    }

    // 3. Extract Reflection / Thought / Action_Summary / Action: sections.
    std::string actionSection;
    if (auto env = ExtractTagContent(trimmed, "<computer_env>", "</computer_env>")) {
        actionSection = *env;
    } else {
        actionSection = trimmed;
    }

    const std::string lower = ToLowerAscii(actionSection);
    const std::size_t reflPos = lower.find("reflection:");
    const std::size_t thoughtPos = lower.find("thought:");
    const std::size_t sumPos = lower.find("action_summary:");
    const std::size_t actPos = lower.find("action:");

    if (reflPos != std::string::npos) {
        const std::size_t s = reflPos + 11;
        const std::size_t end = std::min({thoughtPos < s ? actionSection.size() : thoughtPos,
                                          sumPos < s ? actionSection.size() : sumPos,
                                          actPos < s ? actionSection.size() : actPos,
                                          actionSection.size()});
        result.reflection = TrimCopy(actionSection.substr(s, end - s));
    }
    if (thoughtPos != std::string::npos) {
        const std::size_t s = thoughtPos + 8;
        const std::size_t end = std::min({sumPos < s ? actionSection.size() : sumPos,
                                          actPos < s ? actionSection.size() : actPos,
                                          actionSection.size()});
        if (result.thought.empty()) {
            result.thought = TrimCopy(actionSection.substr(s, end - s));
        }
    } else if (sumPos != std::string::npos) {
        const std::size_t s = sumPos + 15;
        const std::size_t end = (actPos < s || actPos == std::string::npos) ? actionSection.size() : actPos;
        if (result.thought.empty()) {
            result.thought = TrimCopy(actionSection.substr(s, end - s));
        }
    }

    if (actPos != std::string::npos) {
        const std::string body = TrimCopy(actionSection.substr(actPos + 7));
        const auto calls = ExtractActionCallLines(body);
        for (const std::string& call : calls) {
            if (auto act = ParseSingleActionCallString(call, geom, coordBasisX, coordBasisY)) {
                result.actions.push_back(std::move(*act));
            }
        }
    } else if (!trimmed.empty() && trimmed.front() == '{') {
        if (auto act = ParseFunctionCallJson(trimmed, geom, coordBasisX, coordBasisY)) {
            result.actions.push_back(std::move(*act));
        }
    }

    return result;
}

}  // namespace klyro::core
