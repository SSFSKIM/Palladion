// Frames whose motion blur was drawn as a whole picture for each step of the shutter, where most take two, and why. The daemon
// says it of each chunk in its record (store.h), so that a film says it whichever run drew it.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/ir/schema.h"
#include "palladion/media/store.h"
#include "palladion/media/video.h"

namespace palladion::media {

// Something in a scene that causes it. Its name and the line that made it are its package's to say (nameThings): a chunk is kept while
// its script is edited, and shown by other scripts that show the same.
struct BlurThing {
    std::string what;       // "the haze"; once named "the haze `fog` (scene.py:12)"
    uint64_t node = 0;      // NodeId; 0: there is no more to say of it
    bool operator==(const BlurThing&) const = default;
};

struct BlurSteps {
    std::string why;                  // to an author, what follows "because"; "of": of the things alone
    uint32_t pictures = 0;            // of each frame
    std::string cure;                 // what the author can do about it, a sentence or more; empty: nothing of its own
    std::vector<BlurThing> things;    // each once
    std::vector<std::pair<int64_t, int64_t>> frames;  // [first, end), ascending and apart
    int64_t count() const;
    bool operator==(const BlurSteps&) const = default;
};

// Puts `one`, its frames counted from `at`, among `all`, which has each reason once.
void addSteps(std::vector<BlurSteps>& all, const BlurSteps& one, int64_t at = 0);

// Says each thing by its author's name for it and the line that made it, as its package has them now; one that is not there by
// what it is alone, as one that two of the packages have: those of a passage's shots. Null: a package that isn't known.
void nameThings(BlurSteps&, std::span<const schema::ScenePackage* const> packages);

// As a record has them: a fact each.
void putSteps(Facts&, const std::vector<BlurSteps>&);
std::vector<BlurSteps> stepsOf(const Facts&);

// "480 frames, 0-479 (0-16 s),"; of many stretches the first few.
std::string framesTold(const BlurSteps&, Rate);
// What an author reads, without the cure. `frames`: as framesTold has them, or as whoever knows them by other names does; `many` of them or one.
std::string stepsTold(const BlurSteps&, const std::string& frames, bool many);

}  // namespace palladion::media
