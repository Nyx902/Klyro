#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace klyro::core {

enum class VoicePersonality {
    Natural,
    Professional,
    Friendly,
    Calm,
    Energetic
};

struct SpokenSegment {
    std::string text;
    std::string language{"en"};  // "en", "he", or "mixed"
    std::uint32_t pauseAfterMs{140};
    VoicePersonality style{VoicePersonality::Natural};
    bool isFinal{false};
};

// Dedicated Speech Processing Layer between LLM token stream and TTS synthesis.
// Converts written Markdown/code/numbers/abbreviations into natural spoken prose
// and segments streaming tokens at natural phrase & sentence boundaries.
class SpeechProcessor {
public:
    // Strip Markdown syntax, code blocks, URLs, and normalize numbers/dates/abbreviations
    // into natural spoken text while preserving original meaning.
    static std::string NormalizeForSpeech(std::string_view markdownText);

    // Detect primary language of a UTF-8 text segment: "he", "en", or "mixed".
    static std::string DetectLanguage(std::string_view utf8Text);

    // Compute natural pause duration (ms) after a segment based on punctuation and personality.
    static std::uint32_t ComputePauseMs(std::string_view rawSegment, VoicePersonality personality);

    static std::string PersonalityToString(VoicePersonality p);
    static VoicePersonality PersonalityFromString(std::string_view s);
};

// Incremental streaming segmenter for LLM `chat.delta` tokens.
// Emits speakable phrases as soon as a complete sentence or natural clause is ready.
class StreamingSpeechSegmenter {
public:
    explicit StreamingSpeechSegmenter(VoicePersonality personality = VoicePersonality::Natural);

    void SetPersonality(VoicePersonality personality);
    void Reset();

    // Feed an incremental LLM token delta; returns 0 or more ready-to-speak segments.
    std::vector<SpokenSegment> PushDelta(std::string_view deltaUtf8);

    // Flush any remaining buffered text when the LLM stream completes.
    std::vector<SpokenSegment> Flush();

private:
    std::string m_buffer;
    bool m_inCodeBlock{false};
    bool m_announcedCodeBlock{false};
    VoicePersonality m_personality{VoicePersonality::Natural};
};

}  // namespace klyro::core
