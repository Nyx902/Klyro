#include "klyro/core/SpeechProcessor.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace klyro::core {
namespace {

std::string NumberToWordsEn(long long n) {
    if (n == 0) return "zero";
    if (n < 0) return "minus " + NumberToWordsEn(-n);

    static constexpr const char* kOnes[] = {
        "", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
        "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen",
        "seventeen", "eighteen", "nineteen"};
    static constexpr const char* kTens[] = {
        "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};

    auto under1000 = [](long long v) -> std::string {
        std::string res;
        if (v >= 100) {
            res += kOnes[v / 100];
            res += " hundred";
            v %= 100;
            if (v > 0) res += " ";
        }
        if (v >= 20) {
            res += kTens[v / 10];
            if (v % 10 > 0) {
                res += "-";
                res += kOnes[v % 10];
            }
        } else if (v > 0) {
            res += kOnes[v];
        }
        return res;
    };

    if (n >= 1000000) {
        return std::to_string(n);
    }
    if (n >= 1000) {
        std::string res = under1000(n / 1000) + " thousand";
        if (n % 1000 > 0) {
            res += " " + under1000(n % 1000);
        }
        return res;
    }
    return under1000(n);
}

bool IsAsciiDigit(char c) {
    return c >= '0' && c <= '9';
}

bool IsHebrewUtf8At(std::string_view s, std::size_t i) {
    if (i + 1 >= s.size()) return false;
    const unsigned char b0 = static_cast<unsigned char>(s[i]);
    const unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
    return (b0 == 0xD6 && b1 >= 0x90) || (b0 == 0xD7 && b1 <= 0xBF);
}

void ReplaceAll(std::string& s, std::string_view from, std::string_view to) {
    if (from.empty()) return;
    std::size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

std::string StripMarkdownAndUrls(std::string_view input) {
    std::string out;
    out.reserve(input.size());

    bool inFencedCode = false;
    std::size_t i = 0;
    while (i < input.size()) {
        // Fenced code blocks ```...```
        if (i + 2 < input.size() && input[i] == '`' && input[i + 1] == '`' && input[i + 2] == '`') {
            inFencedCode = !inFencedCode;
            i += 3;
            while (i < input.size() && input[i] != '\n') ++i;
            if (!inFencedCode) {
                out += " I've included that code snippet in the chat. ";
            }
            continue;
        }
        if (inFencedCode) {
            ++i;
            continue;
        }

        // Markdown links [label](url) -> label
        if (input[i] == '[') {
            const std::size_t closeBracket = input.find(']', i + 1);
            if (closeBracket != std::string_view::npos &&
                closeBracket + 1 < input.size() &&
                input[closeBracket + 1] == '(') {
                const std::size_t closeParen = input.find(')', closeBracket + 2);
                if (closeParen != std::string_view::npos) {
                    out.append(input.substr(i + 1, closeBracket - (i + 1)));
                    i = closeParen + 1;
                    continue;
                }
            }
        }

        // Raw URLs http:// or https://
        if (input.substr(i, 7) == "http://" || input.substr(i, 8) == "https://") {
            std::size_t end = i;
            while (end < input.size() && !std::isspace(static_cast<unsigned char>(input[end])) &&
                   input[end] != ')' && input[end] != ']') {
                ++end;
            }
            i = end;
            continue;
        }

        // Inline formatting chars
        const char c = input[i];
        if (c == '*' || c == '_' || c == '`' || c == '~') {
            ++i;
            continue;
        }
        if ((i == 0 || input[i - 1] == '\n') && (c == '#' || c == '>')) {
            while (i < input.size() && (input[i] == '#' || input[i] == '>' || input[i] == ' ')) {
                ++i;
            }
            continue;
        }
        if ((i == 0 || input[i - 1] == '\n') && c == '-' && i + 1 < input.size() && input[i + 1] == ' ') {
            i += 2;
            continue;
        }

        out.push_back(c);
        ++i;
    }
    return out;
}

std::string NormalizeTokensForSpeech(std::string text, bool isHebrew) {
    ReplaceAll(text, "e.g.", "for example");
    ReplaceAll(text, "i.e.", "that is");
    ReplaceAll(text, "etc.", "and so on");
    ReplaceAll(text, "vs.", "versus");

    if (isHebrew) {
        return text;
    }

    // Expand currencies, percentages, and standalone small numbers in English prose
    std::string out;
    out.reserve(text.size() + 32);
    std::size_t i = 0;
    while (i < text.size()) {
        // Currency $12.50 or $5
        if (text[i] == '$' && i + 1 < text.size() && IsAsciiDigit(text[i + 1])) {
            std::size_t j = i + 1;
            long long dollars = 0;
            while (j < text.size() && IsAsciiDigit(text[j])) {
                dollars = dollars * 10 + (text[j] - '0');
                ++j;
            }
            out += NumberToWordsEn(dollars);
            out += (dollars == 1) ? " dollar" : " dollars";
            if (j + 1 < text.size() && text[j] == '.' && IsAsciiDigit(text[j + 1])) {
                ++j;
                long long cents = 0;
                int digits = 0;
                while (j < text.size() && IsAsciiDigit(text[j]) && digits < 2) {
                    cents = cents * 10 + (text[j] - '0');
                    ++j;
                    ++digits;
                }
                if (digits == 1) cents *= 10;
                if (cents > 0) {
                    out += " and " + NumberToWordsEn(cents) + (cents == 1 ? " cent" : " cents");
                }
            }
            i = j;
            continue;
        }

        // Numbers at word boundaries
        if (IsAsciiDigit(text[i]) && (i == 0 || !std::isalnum(static_cast<unsigned char>(text[i - 1])))) {
            std::size_t j = i;
            long long val = 0;
            while (j < text.size() && IsAsciiDigit(text[j]) && (j - i) < 7) {
                val = val * 10 + (text[j] - '0');
                ++j;
            }
            // Percentage
            if (j < text.size() && text[j] == '%' && val <= 1000) {
                out += NumberToWordsEn(val) + " percent";
                i = j + 1;
                continue;
            }
            // Standalone integer <= 999
            if ((j == text.size() || text[j] == ' ' || text[j] == ',' || text[j] == '.') && val <= 999) {
                out += NumberToWordsEn(val);
                i = j;
                continue;
            }
        }

        out.push_back(text[i]);
        ++i;
    }

    // Collapse multiple spaces
    std::string collapsed;
    collapsed.reserve(out.size());
    bool lastSpace = false;
    for (char c : out) {
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!lastSpace && !collapsed.empty()) {
                collapsed.push_back(' ');
                lastSpace = true;
            }
        } else {
            collapsed.push_back(c);
            lastSpace = false;
        }
    }
    while (!collapsed.empty() && collapsed.back() == ' ') {
        collapsed.pop_back();
    }
    return collapsed;
}

}  // namespace

std::string SpeechProcessor::DetectLanguage(std::string_view utf8Text) {
    std::size_t hebrewCount = 0;
    std::size_t latinCount = 0;
    for (std::size_t i = 0; i < utf8Text.size();) {
        if (IsHebrewUtf8At(utf8Text, i)) {
            ++hebrewCount;
            i += 2;
        } else {
            const unsigned char c = static_cast<unsigned char>(utf8Text[i]);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
                ++latinCount;
            }
            ++i;
        }
    }
    if (hebrewCount == 0) return "en";
    if (latinCount == 0) return "he";
    if (hebrewCount >= 2 && latinCount >= 3) return "mixed";
    return (hebrewCount > latinCount) ? "he" : "en";
}

std::string SpeechProcessor::NormalizeForSpeech(std::string_view markdownText) {
    const std::string stripped = StripMarkdownAndUrls(markdownText);
    const std::string lang = DetectLanguage(stripped);
    return NormalizeTokensForSpeech(stripped, lang == "he");
}

std::uint32_t SpeechProcessor::ComputePauseMs(std::string_view rawSegment, VoicePersonality personality) {
    std::uint32_t base = 120;
    if (!rawSegment.empty()) {
        const char last = rawSegment.back();
        if (last == '.' || last == '!' || last == '?') {
            base = 220;
        } else if (last == ',' || last == ';' || last == ':') {
            base = 110;
        } else if (last == '\n') {
            base = 260;
        }
    }
    switch (personality) {
        case VoicePersonality::Calm:
            return static_cast<std::uint32_t>(base * 1.35);
        case VoicePersonality::Energetic:
            return static_cast<std::uint32_t>(base * 0.7);
        case VoicePersonality::Professional:
            return base;
        case VoicePersonality::Friendly:
            return static_cast<std::uint32_t>(base * 0.95);
        case VoicePersonality::Natural:
        default:
            return base;
    }
}

std::string SpeechProcessor::PersonalityToString(VoicePersonality p) {
    switch (p) {
        case VoicePersonality::Professional: return "professional";
        case VoicePersonality::Friendly: return "friendly";
        case VoicePersonality::Calm: return "calm";
        case VoicePersonality::Energetic: return "energetic";
        case VoicePersonality::Natural:
        default: return "natural";
    }
}

VoicePersonality SpeechProcessor::PersonalityFromString(std::string_view s) {
    if (s == "professional") return VoicePersonality::Professional;
    if (s == "friendly") return VoicePersonality::Friendly;
    if (s == "calm") return VoicePersonality::Calm;
    if (s == "energetic") return VoicePersonality::Energetic;
    return VoicePersonality::Natural;
}

StreamingSpeechSegmenter::StreamingSpeechSegmenter(VoicePersonality personality)
    : m_personality(personality) {}

void StreamingSpeechSegmenter::SetPersonality(VoicePersonality personality) {
    m_personality = personality;
}

void StreamingSpeechSegmenter::Reset() {
    m_buffer.clear();
    m_inCodeBlock = false;
    m_announcedCodeBlock = false;
}

std::vector<SpokenSegment> StreamingSpeechSegmenter::PushDelta(std::string_view deltaUtf8) {
    std::vector<SpokenSegment> out;
    m_buffer.append(deltaUtf8);

    // Handle code fences safely across streaming boundaries
    std::size_t fencePos = std::string::npos;
    while ((fencePos = m_buffer.find("```")) != std::string::npos) {
        if (!m_inCodeBlock) {
            std::string before = m_buffer.substr(0, fencePos);
            m_buffer.erase(0, fencePos + 3);
            m_inCodeBlock = true;
            const std::string clean = SpeechProcessor::NormalizeForSpeech(before);
            if (!clean.empty()) {
                SpokenSegment seg;
                seg.text = clean;
                seg.language = SpeechProcessor::DetectLanguage(clean);
                seg.pauseAfterMs = 180;
                seg.style = m_personality;
                out.push_back(std::move(seg));
            }
            if (!m_announcedCodeBlock) {
                m_announcedCodeBlock = true;
                SpokenSegment codeNote;
                codeNote.text = "I've written the code snippet in the chat.";
                codeNote.language = "en";
                codeNote.pauseAfterMs = 200;
                codeNote.style = m_personality;
                out.push_back(std::move(codeNote));
            }
        } else {
            m_buffer.erase(0, fencePos + 3);
            m_inCodeBlock = false;
        }
    }

    if (m_inCodeBlock) {
        if (m_buffer.size() > 256) {
            m_buffer.erase(0, m_buffer.size() - 8);
        }
        return out;
    }

    // Extract complete sentences or natural clause boundaries
    while (true) {
        std::size_t splitAt = std::string::npos;
        std::size_t wordCount = 0;
        bool inWord = false;
        for (std::size_t i = 0; i < m_buffer.size(); ++i) {
            const char c = m_buffer[i];
            if (std::isspace(static_cast<unsigned char>(c))) {
                inWord = false;
            } else if (!inWord) {
                inWord = true;
                ++wordCount;
            }

            if ((c == '.' || c == '!' || c == '?' || c == '\n') &&
                (i + 1 == m_buffer.size() || std::isspace(static_cast<unsigned char>(m_buffer[i + 1])))) {
                // Avoid splitting on "e.g." or "i.e." or decimal numbers like "3.5"
                if (c == '.' && i >= 1 && IsAsciiDigit(m_buffer[i - 1]) &&
                    i + 1 < m_buffer.size() && IsAsciiDigit(m_buffer[i + 1])) {
                    continue;
                }
                if (wordCount >= 2) {
                    splitAt = i + 1;
                    break;
                }
            } else if ((c == ',' || c == ';' || c == ':') && wordCount >= 7 &&
                       i + 1 < m_buffer.size() && std::isspace(static_cast<unsigned char>(m_buffer[i + 1]))) {
                splitAt = i + 1;
                break;
            }
        }

        if (splitAt == std::string::npos) {
            break;
        }

        const std::string raw = m_buffer.substr(0, splitAt);
        m_buffer.erase(0, splitAt);
        const std::string clean = SpeechProcessor::NormalizeForSpeech(raw);
        if (!clean.empty()) {
            SpokenSegment seg;
            seg.text = clean;
            seg.language = SpeechProcessor::DetectLanguage(clean);
            seg.pauseAfterMs = SpeechProcessor::ComputePauseMs(raw, m_personality);
            seg.style = m_personality;
            out.push_back(std::move(seg));
        }
    }

    return out;
}

std::vector<SpokenSegment> StreamingSpeechSegmenter::Flush() {
    std::vector<SpokenSegment> out;
    if (!m_inCodeBlock && !m_buffer.empty()) {
        const std::string clean = SpeechProcessor::NormalizeForSpeech(m_buffer);
        if (!clean.empty()) {
            SpokenSegment seg;
            seg.text = clean;
            seg.language = SpeechProcessor::DetectLanguage(clean);
            seg.pauseAfterMs = 0;
            seg.style = m_personality;
            seg.isFinal = true;
            out.push_back(std::move(seg));
        }
    }
    Reset();
    return out;
}

}  // namespace klyro::core
