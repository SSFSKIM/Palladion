// The threads that a video's sound is decoded, mixed and encoded on (C7). Beside the picture's encode it leaves the
// processors to what feeds the encoder: a film drawn whole was 0.7 s later with the sound on all of them.
#pragma once

#include <cstddef>
#include <functional>

namespace palladion::media {

// work(i) for each i under `count`, side by side on `most` threads or as many as the machine has, the caller's among them;
// back when all are done. Before each piece of work a thread waits until fewer than soundThreads() are at one.
void soundWork(size_t count, size_t most, const std::function<void(size_t)>& work);

// How many threads of this process may be at soundWork at once, from now on, for work under way too. 0: all.
void soundThreads(size_t most);

// How many to leave it while a picture is encoded: more gained nothing beside two encoders, and with two the sound ended
// after the picture (16 threads, an eleven-minute film).
size_t soundThreadsBesideAPicture();

}  // namespace palladion::media
