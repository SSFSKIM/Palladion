// Test-only hooks into the frame loop's encoders (loop_encoder.h). Nothing in the engine includes this header but the
// encoders themselves.
#pragma once

namespace palladion::media::testing {

#ifdef __APPLE__
// VideoToolbox: the next opening off the caller's thread fails by name, once, after 300 ms, so that the stream's first
// commit waits for it. No size or setting is known that Apple's encoder refuses there.
enum class LoopOpening {
    None,
    FirstPicture,  // the encoder's own, which shows the parameter sets
    Stream,        // a sink's session
};
void failNextLoopOpening(LoopOpening);
#endif

}  // namespace palladion::media::testing
