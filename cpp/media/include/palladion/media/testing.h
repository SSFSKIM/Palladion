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
#endif

}  // namespace palladion::media::testing
