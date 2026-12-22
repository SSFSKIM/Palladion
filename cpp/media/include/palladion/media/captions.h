// Captions from a narration's words (C7): WebVTT cues of at most two lines, broken where the speech breaks.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

inline constexpr int64_t kFlicksPerSecond = 705'600'000;

// A word: its code points [c0, c1) in the spoken text, and its time in Flicks from the audio's first sample.
struct SpokenWord {
    uint32_t c0 = 0, c1 = 0;
    int64_t t0 = 0, t1 = 0;
};

// One narration on the timeline: the audio's first sample plays at `start` (Flicks from the video's first frame).
struct Utterance {
    std::string text;  // UTF-8
    std::vector<SpokenWord> words;
    int64_t start = 0;
};

struct CaptionOptions {
    // Columns a line holds; a wide character (CJK, kana, hangul, full-width forms) takes two.
    int columns = 42;
    int64_t longest = 7 * kFlicksPerSecond;
    int64_t shortest = kFlicksPerSecond;    // a caption stays this long where the next one leaves room
    int64_t linger = kFlicksPerSecond / 2;  // how long it stays after its last word, where there is room
};

struct Caption {
    int64_t start = 0, end = 0;  // Flicks from the video's first frame
    std::vector<std::string> lines;
};

// The captions of `utterances` in time order. Every word appears once, in order; a caption holds words of one utterance,
// starts with its first word, ends at or before the next one's start and at or before `videoEnd`. Between two breaks
// that both fit, the one at a sentence's end wins, then a clause's, then the wider pause. A word longer than a line
// (text written without spaces) is cut into pieces whose times share the word's by width.
std::vector<Caption> captionsOf(std::span<const Utterance> utterances, int64_t videoEnd, const CaptionOptions& = {});

// The WebVTT file.
std::string webVtt(std::span<const Caption>);

// Columns `text` (UTF-8) takes.
int columnsOf(std::string_view text);

}  // namespace palladion::media
