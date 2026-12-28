// A test-only seam in the present renderer's half of chunk_encode (chunks_present.cpp), exposed to its GPU tests: never
// set outside a test. It lets a test make the job's sink fail in ways no real sink does on demand.
#pragma once
#include <functional>
#include <memory>

#include "palladion/media/sink.h"

namespace palladion::daemon::jobs::detail {

/// When set, the job hands it the sink it made (never null) and uses what it returns: a
/// wrapper whose record() throws, or null as if no sink could be made.
using EncodeSinkWrapper = std::function<std::unique_ptr<media::FrameSink>(std::unique_ptr<media::FrameSink>)>;
EncodeSinkWrapper& encode_sink_wrapper();

}  // namespace palladion::daemon::jobs::detail
