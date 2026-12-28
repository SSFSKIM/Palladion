// Frames whose motion blur was drawn as a whole picture for each step of the shutter, where most take two, and why. The daemon
// says it of each chunk in its record (store.h), so that a film says it whichever run drew it.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "palladion/media/store.h"
#include "palladion/media/video.h"

namespace palladion::media {

struct BlurSteps {
    std::string why;                  // to an author, what follows "because"; "of": of the things alone
    uint32_t pictures = 0;            // of each frame
    std::string cure;                 // what the author can do about it, a sentence or more; empty: nothing of its own
    std::vector<std::string> things;  // what in the scene causes it, each once: the haze (scene.py:12)
    std::vector<std::pair<int64_t, int64_t>> frames;  // [first, end), ascending and apart
    int64_t count() const;
    bool operator==(const BlurSteps&) const = default;
};

// Puts `one`, its frames counted from `at`, among `all`, which has each reason once.
void addSteps(std::vector<BlurSteps>& all, const BlurSteps& one, int64_t at = 0);

// As a record has them: a fact each.
void putSteps(Facts&, const std::vector<BlurSteps>&);
std::vector<BlurSteps> stepsOf(const Facts&);

// "480 frames, 0-479 (0-16 s),"; of many stretches the first few.
std::string framesTold(const BlurSteps&, Rate);
// What an author reads, without the cure. `frames`: as framesTold has them, or as whoever knows them by other names does; `many` of them or one.
std::string stepsTold(const BlurSteps&, const std::string& frames, bool many);

}  // namespace palladion::media
