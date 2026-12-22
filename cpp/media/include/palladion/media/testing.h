// Test-only hooks into the media library's sinks. Nothing in the engine includes this header: only tests do.
#pragma once

#include "palladion/media/sink.h"

#include <map>
#include <string>

namespace palladion::media::testing {

#ifdef __APPLE__
// VideoToolbox: each compression property the hardware sink set on its encoder session, as the session reports it back
// now (VTSessionCopyProperty), by key without the `kVTCompressionPropertyKey_` prefix: "true" or "false" for a
// boolean, the number or the string, else the value's description, or "unreadable (<status>)". Read from the live
// session, so before finish(). Empty for a sink that is not VideoToolbox's.
std::map<std::string, std::string> encoderSessionProperties(const FrameSink&);

// VideoToolbox, the frame loop's encoder: its next opening off the caller's thread fails by name, once, after 300 ms, so
// that the stream's first commit waits for it. No size or setting is known that Apple's encoder refuses there.
enum class LoopOpening {
    None,
    FirstPicture,  // the encoder's own, which shows the parameter sets
    Stream,        // a sink's session
};
void failNextLoopOpening(LoopOpening);
#endif

}  // namespace palladion::media::testing
