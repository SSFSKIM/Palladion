// Test-only hooks into either backend (C1 K2.g). Nothing in the engine includes this header: only tests and the
// conformance battery do.
#pragma once

#include "palladion/rhi/rhi.h"

namespace palladion::rhi::testing {

// Makes submission `serial` fail as if the GPU had reported an error for it (on Metal through the commit-feedback
// path a real error takes, on Vulkan as the failure core Vulkan cannot report short of a lost device): wait throws
// SubmissionFailed, notifyCompleted's callbacks get SubmitOutcome::Failed, mapRead refuses what it wrote and
// readTimestamps its timestamps, and the error is counted. The serial may be in the future, in flight or completed (a
// completed one fails from now on). `device` is one createDevice returned, not a wrapper.
void failSubmission(Device& device, SubmitSerial serial);

}  // namespace palladion::rhi::testing
